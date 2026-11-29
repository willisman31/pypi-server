/*
 * toml_decode.c - decoder for the toml-test compliance suite.
 *
 * Reads TOML on stdin. On success prints the document as toml-test's tagged
 * JSON on stdout and exits 0; on failure prints the error on stderr and
 * exits 1. See https://github.com/toml-lang/toml-test
 *
 *     toml-test test -toml=1.1 -decoder=./bin/toml-decode
 *
 * Scalars are encoded as {"type": "<type>", "value": "<text>"}; tables and
 * arrays as JSON objects and arrays.
 */
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../toml.h"

#define DECODE_CHUNK 65536

static char *decode_read_all(FILE *input, size_t *length)
{
	size_t used, capacity, got;
	char *data, *grown;

	used = 0;
	capacity = DECODE_CHUNK;
	data = (char *)malloc(capacity);
	if(data == NULL)
		return NULL;
	for(;;)
	{
		if(capacity - used < DECODE_CHUNK)
		{
			if(capacity > ((size_t)-1) / 2)
			{
				free(data);
				return NULL;
			}
			capacity *= 2;
			grown = (char *)realloc(data, capacity);
			if(grown == NULL)
			{
				free(data);
				return NULL;
			}
			data = grown;
		}
		got = fread(data + used, 1, DECODE_CHUNK, input);
		used += got;
		if(got < DECODE_CHUNK)
			break;
	}
	if(ferror(input))
	{
		free(data);
		return NULL;
	}
	*length = used;
	return data;
}

/* JSON string from text[0..length). The parser guarantees valid UTF-8, so
 * bytes >= 0x80 are copied through. */
static void decode_json_string(const char *text, size_t length)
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
			printf("\\u%04x", (unsigned int)c);
		else
			putchar((int)c);
	}
	putchar('"');
}

static void decode_integer(toml_int64 value)
{
	char digits[24];
	unsigned int count;
	int negative;

	/* Peel digits off with the sign kept, so the most negative value
	 * never has to be negated. */
	negative = value < 0;
	count = 0;
	do{
		int digit;

		digit = (int)(value % 10);
		if(digit < 0)
			digit = -digit;
		digits[count++] = (char)('0' + digit);
		value /= 10;
	}while(value != 0);
	if(negative)
		putchar('-');
	while(count > 0)
		putchar(digits[--count]);
}

static void decode_float(double value)
{
	if(value != value)
		fputs("nan", stdout);
	else if(value > DBL_MAX)
		fputs("inf", stdout);
	else if(value < -DBL_MAX)
		fputs("-inf", stdout);
	else
		printf("%.17g", value);
}

static void decode_fraction(long nanosecond)
{
	char digits[10];
	int i, last;

	if(nanosecond <= 0)
		return;
	for(i = 8; i >= 0; i--)
	{
		digits[i] = (char)('0' + (int)(nanosecond % 10));
		nanosecond /= 10;
	}
	last = 8;
	while(last > 0 && digits[last] == '0')
		last--;
	putchar('.');
	for(i = 0; i <= last; i++)
		putchar(digits[i]);
}

static void decode_datetime(TomlType type, const TomlDateTime *dt)
{
	int offset;

	if(type != TOML_TYPE_LOCAL_TIME)
		printf("%04d-%02d-%02d", dt->year, dt->month, dt->day);
	if(type == TOML_TYPE_LOCAL_DATE)
		return;
	if(type != TOML_TYPE_LOCAL_TIME)
		putchar('T');
	printf("%02d:%02d:%02d", dt->hour, dt->minute, dt->second);
	decode_fraction(dt->nanosecond);
	if(type != TOML_TYPE_OFFSET_DATETIME)
		return;
	offset = dt->offset_minutes;
	if(offset == 0)
	{
		putchar('Z');
		return;
	}
	putchar(offset < 0 ? '-' : '+');
	if(offset < 0)
		offset = -offset;
	printf("%02d:%02d", offset / 60, offset % 60);
}

static void decode_scalar_begin(TomlType type)
{
	printf("{\"type\":\"%s\",\"value\":\"", toml_type_name(type));
}

static void decode_scalar_end(void)
{
	fputs("\"}", stdout);
}

/* Recursion is bounded: the parser rejects documents nested deeper than
 * TOML_MAX_DEPTH. */
static void decode_value(const TomlValue *value, unsigned int depth)
{
	TomlDateTime dt;
	const char *text;
	toml_int64 integer;
	double number;
	size_t i, count, length;
	int boolean;
	TomlType type;

	if(depth > TOML_MAX_DEPTH + 1)
		abort();
	type = toml_type(value);
	switch(type)
	{
		case TOML_TYPE_TABLE :
			putchar('{');
			count = toml_table_count(value);
			for(i = 0; i < count; i++)
			{
				if(i > 0)
					putchar(',');
				text = toml_table_key(value, i, &length);
				decode_json_string(text, length);
				putchar(':');
				decode_value(toml_table_value(value, i), depth + 1);
			}
			putchar('}');
			break;
		case TOML_TYPE_ARRAY :
			putchar('[');
			count = toml_array_count(value);
			for(i = 0; i < count; i++)
			{
				if(i > 0)
					putchar(',');
				decode_value(toml_array_get(value, i), depth + 1);
			}
			putchar(']');
			break;
		case TOML_TYPE_STRING :
			text = "";
			length = 0;
			toml_get_string(value, &text, &length);
			printf("{\"type\":\"string\",\"value\":");
			decode_json_string(text, length);
			putchar('}');
			break;
		case TOML_TYPE_INTEGER :
			integer = 0;
			toml_get_integer(value, &integer);
			decode_scalar_begin(type);
			decode_integer(integer);
			decode_scalar_end();
			break;
		case TOML_TYPE_FLOAT :
			number = 0.0;
			toml_get_float(value, &number);
			decode_scalar_begin(type);
			decode_float(number);
			decode_scalar_end();
			break;
		case TOML_TYPE_BOOLEAN :
			boolean = 0;
			toml_get_boolean(value, &boolean);
			decode_scalar_begin(type);
			fputs(boolean ? "true" : "false", stdout);
			decode_scalar_end();
			break;
		case TOML_TYPE_OFFSET_DATETIME :
		case TOML_TYPE_LOCAL_DATETIME :
		case TOML_TYPE_LOCAL_DATE :
		case TOML_TYPE_LOCAL_TIME :
			dt.year = 0;
			dt.month = 0;
			dt.day = 0;
			dt.hour = 0;
			dt.minute = 0;
			dt.second = 0;
			dt.nanosecond = 0;
			dt.offset_minutes = 0;
			toml_get_datetime(value, &dt);
			decode_scalar_begin(type);
			decode_datetime(type, &dt);
			decode_scalar_end();
			break;
		case TOML_TYPE_NONE :
			fputs("null", stdout);
			break;
	}
}

int main(void)
{
	TomlError error;
	TomlValue *root;
	size_t length;
	char *text;

	text = decode_read_all(stdin, &length);
	if(text == NULL)
	{
		fputs("toml-decode: cannot read standard input\n", stderr);
		return 1;
	}
	root = toml_parse(text, length, &error);
	free(text);
	if(root == NULL)
	{
		fprintf(stderr, "toml-decode: line %lu, column %lu: %s (%s)\n",
			error.line, error.column, error.message, toml_status_string(error.status));
		return 1;
	}
	decode_value(root, 0);
	putchar('\n');
	toml_free(root);
	return 0;
}
