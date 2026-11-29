/*
 * toml_cli.c - the `pypi_toml` command: validate, query and convert TOML files.
 *
 * Uses only toml.h and the C standard library, so it builds without the
 * rest of the repository:
 *
 *     cc -o pypi_toml toml_cli.c toml.c
 *
 * `pypi_toml decode` is a decoder for the toml-test compliance suite
 * (https://github.com/toml-lang/toml-test):
 *
 *     toml-test test -toml=1.1 -decoder='bin/pypi_toml decode'
 */
#include <errno.h>
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "toml.h"

#define CLI_NAME "pypi_toml"

#define CLI_EXIT_OK 0
#define CLI_EXIT_INVALID 1   /* invalid TOML, nothing at PATH, wrong type */
#define CLI_EXIT_USAGE 2     /* bad command line, unreadable file, write error */

#define CLI_FALSE 0
#define CLI_TRUE 1

/* ---- small growable buffer, for paths ---------------------------------- */

typedef struct{
	char *data;
	size_t length;
	size_t capacity;
}CliBuf;

static void cli_buf_init(CliBuf *buf)
{
	buf->data = NULL;
	buf->length = 0;
	buf->capacity = 0;
}

static void cli_buf_append(CliBuf *buf, const char *data, size_t length)
{
	size_t capacity;
	char *grown;

	if(buf->capacity - buf->length <= length)
	{
		capacity = buf->capacity == 0 ? 64 : buf->capacity;
		while(capacity - buf->length <= length)
		{
			if(capacity > ((size_t)-1) / 2)
				capacity = (size_t)-1;
			else
				capacity *= 2;
		}
		grown = (char *)realloc(buf->data, capacity);
		if(grown == NULL)
		{
			fputs(CLI_NAME ": out of memory\n", stderr);
			exit(CLI_EXIT_USAGE);
		}
		buf->data = grown;
		buf->capacity = capacity;
	}
	if(length > 0)
		memcpy(buf->data + buf->length, data, length);
	buf->length += length;
	buf->data[buf->length] = '\0';
}

static void cli_buf_free(CliBuf *buf)
{
	free(buf->data);
	cli_buf_init(buf);
}

/* ---- loading ----------------------------------------------------------- */

/* Parses FILE ("-" is standard input). On failure prints the error as
 * FILE:LINE:COLUMN: message and sets *exit_code. */
static TomlValue *cli_load(const char *path, int *exit_code)
{
	TomlError error;
	TomlValue *root;
	const char *name;
	FILE *file;

	if(strcmp(path, "-") == 0)
	{
		name = "<stdin>";
		root = toml_parse_stream(stdin, &error);
	}
	else
	{
		name = path;
		errno = 0;
		file = fopen(path, "rb");
		if(file == NULL)
		{
			fprintf(stderr, "%s: %s\n", path, errno != 0 ? strerror(errno) : "cannot open the file");
			*exit_code = CLI_EXIT_USAGE;
			return NULL;
		}
		root = toml_parse_stream(file, &error);
		fclose(file);
	}
	if(root != NULL)
		return root;
	if(error.line > 0)
		fprintf(stderr, "%s:%lu:%lu: %s\n", name, error.line, error.column, error.message);
	else
		fprintf(stderr, "%s: %s\n", name, error.message);
	*exit_code = (error.status == TOML_ERROR_IO || error.status == TOML_ERROR_NOMEM) ? CLI_EXIT_USAGE : CLI_EXIT_INVALID;
	return NULL;
}

/* The value at PATH, or NULL after printing an error. */
static const TomlValue *cli_find(const TomlValue *root, const char *file, const char *path)
{
	const TomlValue *value;

	value = toml_lookup(root, path);
	if(value == NULL)
		fprintf(stderr, "%s: nothing at %s\n", strcmp(file, "-") == 0 ? "<stdin>" : file, path);
	return value;
}

/* ---- TOML output ------------------------------------------------------- */

static int cli_is_bare_key(const char *key, size_t length)
{
	size_t i;
	char c;

	if(length == 0)
		return CLI_FALSE;
	for(i = 0; i < length; i++)
	{
		c = key[i];
		if(!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
			return CLI_FALSE;
	}
	return CLI_TRUE;
}

static const char cli_hex[] = "0123456789ABCDEF";

/* A TOML basic string. \e and \x are TOML 1.1 only, so control characters
 * are written as \uXXXX, which every TOML version reads. */
static void cli_toml_string(CliBuf *out, const char *text, size_t length)
{
	char escape[7];
	unsigned char c;
	size_t i;

	cli_buf_append(out, "\"", 1);
	for(i = 0; i < length; i++)
	{
		c = (unsigned char)text[i];
		if(c == '"')
			cli_buf_append(out, "\\\"", 2);
		else if(c == '\\')
			cli_buf_append(out, "\\\\", 2);
		else if(c == '\n')
			cli_buf_append(out, "\\n", 2);
		else if(c == '\t')
			cli_buf_append(out, "\\t", 2);
		else if(c == '\r')
			cli_buf_append(out, "\\r", 2);
		else if(c < 0x20 || c == 0x7F)
		{
			escape[0] = '\\';
			escape[1] = 'u';
			escape[2] = '0';
			escape[3] = '0';
			escape[4] = cli_hex[c >> 4];
			escape[5] = cli_hex[c & 15];
			cli_buf_append(out, escape, 6);
		}
		else
			cli_buf_append(out, text + i, 1);
	}
	cli_buf_append(out, "\"", 1);
}

static void cli_toml_key(CliBuf *out, const char *key, size_t length)
{
	if(cli_is_bare_key(key, length))
		cli_buf_append(out, key, length);
	else
		cli_toml_string(out, key, length);
}

/* Integer, float, boolean or date/time as text. */
static void cli_scalar_text(const TomlValue *value, char *out)
{
	toml_int64 integer;
	double number;
	int boolean;

	out[0] = '\0';
	if(toml_get_integer(value, &integer))
		toml_format_integer(integer, out);
	else if(toml_get_float(value, &number))
		toml_format_float(number, out);
	else if(toml_get_boolean(value, &boolean))
		strcpy(out, boolean ? "true" : "false");
	else
		toml_format_datetime(value, out);
}

/* Any value in inline form: "text", 42, [1, 2], { a = 1 }. Recursion is
 * bounded by TOML_MAX_DEPTH. */
static void cli_toml_inline(CliBuf *out, const TomlValue *value)
{
	char text[TOML_FORMAT_SIZE];
	const char *string, *key;
	size_t i, count, length;

	switch(toml_type(value))
	{
		case TOML_TYPE_STRING :
			toml_get_string(value, &string, &length);
			cli_toml_string(out, string, length);
			break;
		case TOML_TYPE_ARRAY :
			count = toml_array_count(value);
			cli_buf_append(out, "[", 1);
			for(i = 0; i < count; i++)
			{
				if(i > 0)
					cli_buf_append(out, ", ", 2);
				cli_toml_inline(out, toml_array_get(value, i));
			}
			cli_buf_append(out, "]", 1);
			break;
		case TOML_TYPE_TABLE :
			count = toml_table_count(value);
			if(count == 0)
			{
				cli_buf_append(out, "{}", 2);
				break;
			}
			cli_buf_append(out, "{ ", 2);
			for(i = 0; i < count; i++)
			{
				if(i > 0)
					cli_buf_append(out, ", ", 2);
				key = toml_table_key(value, i, &length);
				cli_toml_key(out, key, length);
				cli_buf_append(out, " = ", 3);
				cli_toml_inline(out, toml_table_value(value, i));
			}
			cli_buf_append(out, " }", 2);
			break;
		default :
			cli_scalar_text(value, text);
			cli_buf_append(out, text, strlen(text));
			break;
	}
}

static void cli_put(const CliBuf *buf)
{
	if(buf->length > 0)
		fwrite(buf->data, 1, buf->length, stdout);
}

/* A non-empty array whose elements are all tables: written as [[path]]. */
static int cli_is_table_array(const TomlValue *value)
{
	size_t i, count;

	count = toml_array_count(value);
	if(count == 0)
		return CLI_FALSE;
	for(i = 0; i < count; i++)
		if(toml_type(toml_array_get(value, i)) != TOML_TYPE_TABLE)
			return CLI_FALSE;
	return CLI_TRUE;
}

static int cli_is_section(const TomlValue *value)
{
	return toml_type(value) == TOML_TYPE_TABLE || cli_is_table_array(value);
}

static void cli_header(const char *open, const CliBuf *path, const char *close, int *wrote)
{
	if(*wrote)
		putchar('\n');
	fputs(open, stdout);
	cli_put(path);
	fputs(close, stdout);
	*wrote = CLI_TRUE;
}

/* The key/value pairs of `table`, then its sub-tables as [path.key] and
 * arrays of tables as [[path.key]]. Recursion is bounded by TOML_MAX_DEPTH. */
static void cli_toml_section(const TomlValue *table, CliBuf *path, int *wrote)
{
	const TomlValue *value, *element;
	size_t i, j, count, length, mark, sections;
	const char *key;
	CliBuf line;

	count = toml_table_count(table);
	cli_buf_init(&line);
	for(i = 0; i < count; i++)
	{
		value = toml_table_value(table, i);
		if(cli_is_section(value))
			continue;
		key = toml_table_key(table, i, &length);
		line.length = 0;
		cli_toml_key(&line, key, length);
		cli_buf_append(&line, " = ", 3);
		cli_toml_inline(&line, value);
		cli_buf_append(&line, "\n", 1);
		cli_put(&line);
		*wrote = CLI_TRUE;
	}
	cli_buf_free(&line);
	for(i = 0; i < count; i++)
	{
		value = toml_table_value(table, i);
		if(!cli_is_section(value))
			continue;
		key = toml_table_key(table, i, &length);
		mark = path->length;
		if(path->length > 0)
			cli_buf_append(path, ".", 1);
		cli_toml_key(path, key, length);
		if(toml_type(value) == TOML_TYPE_TABLE)
		{
			/* a table holding only sub-tables needs no header of its own */
			sections = 0;
			for(j = 0; j < toml_table_count(value); j++)
				if(cli_is_section(toml_table_value(value, j)))
					sections++;
			if(sections == 0 || sections < toml_table_count(value))
				cli_header("[", path, "]\n", wrote);
			cli_toml_section(value, path, wrote);
		}
		else
		{
			for(j = 0; j < toml_array_count(value); j++)
			{
				element = toml_array_get(value, j);
				cli_header("[[", path, "]]\n", wrote);
				cli_toml_section(element, path, wrote);
			}
		}
		path->length = mark;
		path->data[mark] = '\0';
	}
}

/* ---- JSON output ------------------------------------------------------- */

static void cli_json_string(const char *text, size_t length)
{
	unsigned char c;
	size_t i;

	putchar('"');
	for(i = 0; i < length; i++)
	{
		c = (unsigned char)text[i];
		if(c == '"')
			fputs("\\\"", stdout);
		else if(c == '\\')
			fputs("\\\\", stdout);
		else if(c == '\n')
			fputs("\\n", stdout);
		else if(c == '\r')
			fputs("\\r", stdout);
		else if(c == '\t')
			fputs("\\t", stdout);
		else if(c < 0x20 || c == 0x7F)
		{
			fputs("\\u00", stdout);
			putchar(cli_hex[c >> 4]);
			putchar(cli_hex[c & 15]);
		}
		else
			putchar(c);
	}
	putchar('"');
}

static void cli_json_newline(int indent, int depth)
{
	int i;

	if(indent <= 0)
		return;
	putchar('\n');
	for(i = 0; i < indent * depth; i++)
		putchar(' ');
}

/* Plain JSON, or with `tagged`, toml-test's {"type": ..., "value": ...}
 * form for every scalar. indent 0 writes everything on one line. Recursion
 * is bounded by TOML_MAX_DEPTH. */
static void cli_json(const TomlValue *value, int tagged, int indent, int depth)
{
	char text[TOML_FORMAT_SIZE];
	const char *string;
	size_t i, count, length;
	TomlType type;
	double number;

	type = toml_type(value);
	if(type == TOML_TYPE_TABLE || type == TOML_TYPE_ARRAY)
	{
		count = type == TOML_TYPE_TABLE ? toml_table_count(value) : toml_array_count(value);
		putchar(type == TOML_TYPE_TABLE ? '{' : '[');
		for(i = 0; i < count; i++)
		{
			if(i > 0)
				putchar(',');
			cli_json_newline(indent, depth + 1);
			if(type == TOML_TYPE_TABLE)
			{
				string = toml_table_key(value, i, &length);
				cli_json_string(string, length);
				fputs(indent > 0 ? ": " : ":", stdout);
				cli_json(toml_table_value(value, i), tagged, indent, depth + 1);
			}
			else
				cli_json(toml_array_get(value, i), tagged, indent, depth + 1);
		}
		if(count > 0)
			cli_json_newline(indent, depth);
		putchar(type == TOML_TYPE_TABLE ? '}' : ']');
		return;
	}
	if(type == TOML_TYPE_STRING)
	{
		toml_get_string(value, &string, &length);
		if(tagged)
			fputs(indent > 0 ? "{\"type\": \"string\", \"value\": " : "{\"type\":\"string\",\"value\":", stdout);
		cli_json_string(string, length);
		if(tagged)
			putchar('}');
		return;
	}
	cli_scalar_text(value, text);
	if(tagged)
	{
		fputs(indent > 0 ? "{\"type\": \"" : "{\"type\":\"", stdout);
		fputs(toml_type_name(type), stdout);
		fputs(indent > 0 ? "\", \"value\": \"" : "\",\"value\":\"", stdout);
		fputs(text, stdout);
		fputs("\"}", stdout);
	}
	else if(type == TOML_TYPE_INTEGER || type == TOML_TYPE_BOOLEAN)
		fputs(text, stdout);
	else if(type == TOML_TYPE_FLOAT && toml_get_float(value, &number) && number == number &&
		number <= DBL_MAX && number >= -DBL_MAX)
		fputs(text, stdout);
	else
	{
		/* dates, times, nan and inf have no JSON form: write them as strings */
		putchar('"');
		fputs(text, stdout);
		putchar('"');
	}
}

/* ---- flat output ------------------------------------------------------- */

/* Every scalar (and every empty table or array) as `path = value`.
 * Recursion is bounded by TOML_MAX_DEPTH. */
static void cli_flat(const TomlValue *value, CliBuf *path)
{
	char index[32];
	const char *key;
	size_t i, count, length, mark;
	CliBuf line;

	count = toml_type(value) == TOML_TYPE_TABLE ? toml_table_count(value) : toml_array_count(value);
	if((toml_type(value) != TOML_TYPE_TABLE && toml_type(value) != TOML_TYPE_ARRAY) || count == 0)
	{
		if(path->length == 0 && toml_type(value) == TOML_TYPE_TABLE)
			return;
		cli_buf_init(&line);
		cli_buf_append(&line, path->data != NULL ? path->data : "", path->length);
		cli_buf_append(&line, " = ", 3);
		cli_toml_inline(&line, value);
		cli_buf_append(&line, "\n", 1);
		cli_put(&line);
		cli_buf_free(&line);
		return;
	}
	for(i = 0; i < count; i++)
	{
		mark = path->length;
		if(toml_type(value) == TOML_TYPE_TABLE)
		{
			if(path->length > 0)
				cli_buf_append(path, ".", 1);
			key = toml_table_key(value, i, &length);
			cli_toml_key(path, key, length);
			cli_flat(toml_table_value(value, i), path);
		}
		else
		{
			index[0] = '[';
			toml_format_integer((toml_int64)i, index + 1);
			length = strlen(index);
			index[length] = ']';
			cli_buf_append(path, index, length + 1);
			cli_flat(toml_array_get(value, i), path);
		}
		path->length = mark;
		path->data[mark] = '\0';
	}
}

/* ---- commands ---------------------------------------------------------- */

static void cli_usage(FILE *out)
{
	fputs("usage: " CLI_NAME " <command> [options] [arguments]\n"
		"\n"
		"Reads TOML v" TOML_SPEC_VERSION " files. FILE may be \"-\" for standard input.\n"
		"\n"
		"commands:\n"
		"  check [-v] FILE...      validate; errors print as FILE:LINE:COLUMN: message\n"
		"                          (-v also prints FILE: ok)\n"
		"  get FILE PATH           print one value; strings print without quotes,\n"
		"                          arrays and tables in inline TOML form\n"
		"  type FILE [PATH]        print the type of a value\n", out);
	fputs("  keys FILE [PATH]        print the keys of a table (as TOML keys), or the\n"
		"                          indices of an array ([0], [1], ...)\n"
		"  json [-t] FILE [PATH]   print as JSON; -t: toml-test's tagged JSON\n"
		"  flat FILE [PATH]        print every value as one \"PATH = value\" line\n"
		"  fmt FILE [PATH]         print as normalized TOML\n"
		"  decode                  toml-test decoder: TOML on stdin, tagged JSON out\n"
		"  version                 print the version\n"
		"  help                    print this text\n"
		"\n", out);
	fputs("PATH is a dotted key, with [N] for array elements:\n"
		"  server.port   \"key.with.dots\".x   'literal'.y   users[0].name\n"
		"\n"
		"exit status: 0 success; 1 invalid TOML, nothing at PATH or not a table;\n"
		"2 usage error, unreadable file or write error\n", out);
}

static int cli_usage_error(const char *message)
{
	fprintf(stderr, CLI_NAME ": %s\n", message);
	fputs("run '" CLI_NAME " help' for usage\n", stderr);
	return CLI_EXIT_USAGE;
}

static int cli_check(int argc, char **argv)
{
	TomlValue *root;
	int i, verbose, result, code;

	verbose = CLI_FALSE;
	i = 0;
	if(i < argc && strcmp(argv[i], "-v") == 0)
	{
		verbose = CLI_TRUE;
		i++;
	}
	if(i >= argc)
		return cli_usage_error("check: no FILE given");
	result = CLI_EXIT_OK;
	for(; i < argc; i++)
	{
		code = CLI_EXIT_OK;
		root = cli_load(argv[i], &code);
		if(root == NULL)
		{
			/* the more serious failure wins */
			if(code > result)
				result = code;
			continue;
		}
		if(verbose)
			printf("%s: ok\n", strcmp(argv[i], "-") == 0 ? "<stdin>" : argv[i]);
		toml_free(root);
	}
	return result;
}

/* get, type, keys, json, flat, fmt: FILE [PATH] */
static int cli_query(const char *command, int argc, char **argv)
{
	const TomlValue *value;
	const char *text, *path, *key;
	TomlValue *root;
	size_t i, length;
	int code, tagged, wrote;
	char index[32];
	CliBuf buf;

	tagged = CLI_FALSE;
	if(strcmp(command, "json") == 0 && argc > 0 && strcmp(argv[0], "-t") == 0)
	{
		tagged = CLI_TRUE;
		argc--;
		argv++;
	}
	if(argc < 1)
		return cli_usage_error("no FILE given");
	if(strcmp(command, "get") == 0 && argc < 2)
		return cli_usage_error("get: no PATH given");
	if(argc > 2)
		return cli_usage_error("too many arguments");
	path = argc > 1 ? argv[1] : "";
	code = CLI_EXIT_OK;
	root = cli_load(argv[0], &code);
	if(root == NULL)
		return code;
	value = cli_find(root, argv[0], path);
	if(value == NULL)
	{
		toml_free(root);
		return CLI_EXIT_INVALID;
	}
	cli_buf_init(&buf);
	if(strcmp(command, "get") == 0)
	{
		if(toml_get_string(value, &text, &length))
			fwrite(text, 1, length, stdout);
		else
		{
			cli_toml_inline(&buf, value);
			cli_put(&buf);
		}
		putchar('\n');
	}
	else if(strcmp(command, "type") == 0)
		printf("%s\n", toml_type_name(toml_type(value)));
	else if(strcmp(command, "keys") == 0)
	{
		if(toml_type(value) == TOML_TYPE_ARRAY)
		{
			for(i = 0; i < toml_array_count(value); i++)
			{
				toml_format_integer((toml_int64)i, index);
				printf("[%s]\n", index);
			}
		}
		else if(toml_type(value) == TOML_TYPE_TABLE)
		{
			for(i = 0; i < toml_table_count(value); i++)
			{
				key = toml_table_key(value, i, &length);
				buf.length = 0;
				cli_toml_key(&buf, key, length);
				cli_buf_append(&buf, "\n", 1);
				cli_put(&buf);
			}
		}
		else
		{
			fprintf(stderr, "%s: %s is a %s, not a table or array\n", argv[0], path[0] != '\0' ? path : "the document",
				toml_type_name(toml_type(value)));
			code = CLI_EXIT_INVALID;
		}
	}
	else if(strcmp(command, "json") == 0)
	{
		cli_json(value, tagged, 2, 0);
		putchar('\n');
	}
	else if(strcmp(command, "flat") == 0)
		cli_flat(value, &buf);
	else
	{
		/* fmt */
		if(toml_type(value) == TOML_TYPE_TABLE)
		{
			wrote = CLI_FALSE;
			cli_toml_section(value, &buf, &wrote);
		}
		else
		{
			cli_toml_inline(&buf, value);
			cli_buf_append(&buf, "\n", 1);
			cli_put(&buf);
		}
	}
	cli_buf_free(&buf);
	toml_free(root);
	return code;
}

/* toml-test: exit 0 with tagged JSON, or exit 1 with the error on stderr. */
static int cli_decode(int argc)
{
	TomlValue *root;
	int code;

	if(argc > 0)
		return cli_usage_error("decode reads standard input and takes no arguments");
	code = CLI_EXIT_OK;
	root = cli_load("-", &code);
	if(root == NULL)
		return CLI_EXIT_INVALID;
	cli_json(root, CLI_TRUE, 0, 0);
	putchar('\n');
	toml_free(root);
	return CLI_EXIT_OK;
}

int main(int argc, char **argv)
{
	const char *command;
	int code;

	if(argc < 2)
	{
		cli_usage(stderr);
		return CLI_EXIT_USAGE;
	}
	command = argv[1];
	if(strcmp(command, "help") == 0 || strcmp(command, "-h") == 0 || strcmp(command, "--help") == 0)
	{
		cli_usage(stdout);
		code = CLI_EXIT_OK;
	}
	else if(strcmp(command, "version") == 0 || strcmp(command, "-V") == 0 || strcmp(command, "--version") == 0)
	{
		printf(CLI_NAME " %s (TOML %s)\n", TOML_LIBRARY_VERSION, TOML_SPEC_VERSION);
		code = CLI_EXIT_OK;
	}
	else if(strcmp(command, "check") == 0)
		code = cli_check(argc - 2, argv + 2);
	else if(strcmp(command, "decode") == 0)
		code = cli_decode(argc - 2);
	else if(strcmp(command, "get") == 0 || strcmp(command, "type") == 0 || strcmp(command, "keys") == 0 ||
		strcmp(command, "json") == 0 || strcmp(command, "flat") == 0 || strcmp(command, "fmt") == 0)
		code = cli_query(command, argc - 2, argv + 2);
	else
	{
		fprintf(stderr, CLI_NAME ": unknown command '%s'\n", command);
		return cli_usage_error("expected one of: check get type keys json flat fmt decode version help");
	}
	if(fflush(stdout) != 0 || ferror(stdout))
	{
		fprintf(stderr, CLI_NAME ": error writing output\n");
		return CLI_EXIT_USAGE;
	}
	return code;
}
