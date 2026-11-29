/*
 * ps_config.c - server and tool configuration.
 */
#include <string.h>

#include "ps_config.h"
#include "ps_index.h"
#include "ps_os.h"
#include "../toml-parser/toml.h"

void ps_config_init(PsConfig *config)
{
	ps_str_copy(config->listen_address, PS_CONFIG_ADDRESS_MAX, PS_CONFIG_DEFAULT_LISTEN);
	config->port = PS_CONFIG_DEFAULT_PORT;
	config->max_upload_size = PS_CONFIG_DEFAULT_MAX_UPLOAD;
	ps_str_copy(config->data_root, PS_PATH_MAX, PS_CONFIG_DEFAULT_ROOT);
	ps_str_copy(config->files_url, PS_PATH_MAX, PS_INDEX_DEFAULT_FILES_URL);
}

PsStatus ps_config_path(const PsConfig *config, const char *subdir, char *out, size_t out_size)
{
	return ps_path_join(out, out_size, config->data_root, subdir);
}

/* ---- loading ----------------------------------------------------------- */

/* Keys may contain '\0', so compare with the length as well. */
static int ps_config_key_is(const char *key, size_t length, const char *expected)
{
	return length == strlen(expected) && memcmp(key, expected, length) == 0;
}

static void ps_config_error(PsBuf *error, const char *path, const char *table, const char *key, const char *message)
{
	ps_buf_append_str(error, path);
	ps_buf_append_str(error, ": ");
	if(table != NULL)
	{
		ps_buf_append_char(error, '[');
		ps_buf_append_str(error, table);
		ps_buf_append_str(error, "] ");
	}
	if(key != NULL)
	{
		ps_buf_append_str(error, key);
		ps_buf_append_str(error, ": ");
	}
	ps_buf_append_str(error, message);
}

static PsStatus ps_config_string(const TomlValue *value, char *out, size_t out_size,
	const char *path, const char *table, const char *key, PsBuf *error)
{
	const char *text;
	size_t length;

	if(!toml_get_string(value, &text, &length) || length != strlen(text))
	{
		ps_config_error(error, path, table, key, "expected a string");
		return PS_ERR_INVALID;
	}
	if(ps_str_copy(out, out_size, text) != PS_OK)
	{
		ps_config_error(error, path, table, key, "value too long");
		return PS_ERR_TOO_LONG;
	}
	return PS_OK;
}

static PsStatus ps_config_integer(const TomlValue *value, toml_int64 min, toml_int64 max, toml_int64 *out,
	const char *path, const char *table, const char *key, PsBuf *error)
{
	toml_int64 number;

	if(!toml_get_integer(value, &number) || number < min || number > max)
	{
		ps_config_error(error, path, table, key, "expected an integer in range");
		return PS_ERR_INVALID;
	}
	*out = number;
	return PS_OK;
}

static PsStatus ps_config_apply_server(PsConfig *config, const TomlValue *table, const char *path, PsBuf *error)
{
	const TomlValue *value;
	toml_int64 number;
	PsStatus status;
	const char *key;
	size_t i, length;

	status = PS_OK;
	for(i = 0; i < toml_table_count(table) && status == PS_OK; i++)
	{
		key = toml_table_key(table, i, &length);
		value = toml_table_value(table, i);
		if(ps_config_key_is(key, length, "listen"))
			status = ps_config_string(value, config->listen_address, PS_CONFIG_ADDRESS_MAX, path, "server", key, error);
		else if(ps_config_key_is(key, length, "port"))
		{
			status = ps_config_integer(value, 1, 65535, &number, path, "server", key, error);
			if(status == PS_OK)
				config->port = (unsigned int)number;
		}else if(ps_config_key_is(key, length, "max_upload_size"))
		{
			status = ps_config_integer(value, 1, LONG_MAX, &number, path, "server", key, error);
			if(status == PS_OK)
				config->max_upload_size = (ps_u64)number;
		}else
		{
			ps_config_error(error, path, "server", key, "unknown key");
			status = PS_ERR_INVALID;
		}
	}
	return status;
}

static PsStatus ps_config_apply_storage(PsConfig *config, const TomlValue *table, const char *path, PsBuf *error)
{
	PsStatus status;
	const char *key;
	size_t i, length;

	status = PS_OK;
	for(i = 0; i < toml_table_count(table) && status == PS_OK; i++)
	{
		key = toml_table_key(table, i, &length);
		if(ps_config_key_is(key, length, "root"))
			status = ps_config_string(toml_table_value(table, i), config->data_root, PS_PATH_MAX, path, "storage", key, error);
		else
		{
			ps_config_error(error, path, "storage", key, "unknown key");
			status = PS_ERR_INVALID;
		}
	}
	return status;
}

static PsStatus ps_config_apply_index(PsConfig *config, const TomlValue *table, const char *path, PsBuf *error)
{
	PsStatus status;
	const char *key;
	size_t i, length;

	status = PS_OK;
	for(i = 0; i < toml_table_count(table) && status == PS_OK; i++)
	{
		key = toml_table_key(table, i, &length);
		if(ps_config_key_is(key, length, "files_url"))
			status = ps_config_string(toml_table_value(table, i), config->files_url, PS_PATH_MAX, path, "index", key, error);
		else
		{
			ps_config_error(error, path, "index", key, "unknown key");
			status = PS_ERR_INVALID;
		}
	}
	return status;
}

static PsStatus ps_config_apply(PsConfig *config, const TomlValue *root, const char *path, PsBuf *error)
{
	const TomlValue *value;
	PsStatus status;
	const char *key;
	size_t i, length;

	status = PS_OK;
	for(i = 0; i < toml_table_count(root) && status == PS_OK; i++)
	{
		key = toml_table_key(root, i, &length);
		value = toml_table_value(root, i);
		if(toml_type(value) != TOML_TYPE_TABLE)
		{
			ps_config_error(error, path, NULL, key, "expected a table");
			status = PS_ERR_INVALID;
		}else if(ps_config_key_is(key, length, "server"))
			status = ps_config_apply_server(config, value, path, error);
		else if(ps_config_key_is(key, length, "storage"))
			status = ps_config_apply_storage(config, value, path, error);
		else if(ps_config_key_is(key, length, "index"))
			status = ps_config_apply_index(config, value, path, error);
		else
		{
			ps_config_error(error, path, NULL, key, "unknown table");
			status = PS_ERR_INVALID;
		}
	}
	return status;
}

PsStatus ps_config_load(PsConfig *config, const char *path, PsBuf *error)
{
	TomlError toml_error;
	TomlValue *root;
	PsStatus status;
	PsBuf text;

	ps_buf_init(&text);
	status = ps_os_read_file(path, &text, PS_CONFIG_FILE_MAX);
	if(status != PS_OK)
	{
		ps_buf_free(&text);
		ps_config_error(error, path, NULL, NULL, ps_status_string(status));
		return status;
	}
	root = toml_parse(ps_buf_str(&text), text.length, &toml_error);
	ps_buf_free(&text);
	if(root == NULL)
	{
		ps_buf_append_str(error, path);
		if(toml_error.line > 0)
		{
			ps_buf_append_char(error, ':');
			ps_buf_append_u64(error, (ps_u64)toml_error.line);
			ps_buf_append_char(error, ':');
			ps_buf_append_u64(error, (ps_u64)toml_error.column);
		}
		ps_buf_append_str(error, ": ");
		ps_buf_append_str(error, toml_error.message);
		return toml_error.status == TOML_ERROR_UNIMPLEMENTED ? PS_ERR_UNIMPLEMENTED : PS_ERR_INVALID;
	}
	status = ps_config_apply(config, root, path, error);
	toml_free(root);
	return status;
}

/* ---- describing -------------------------------------------------------- */

/* TOML basic string. */
static void ps_config_toml_string(PsBuf *out, const char *text)
{
	static const char hex[] = "0123456789ABCDEF";
	unsigned char c;

	ps_buf_append_char(out, '"');
	for(; *text != '\0'; text++)
	{
		c = (unsigned char)*text;
		if(c == '"' || c == '\\')
		{
			ps_buf_append_char(out, '\\');
			ps_buf_append_char(out, (char)c);
		}else if(c < 0x20 || c == 0x7F)
		{
			ps_buf_append_str(out, "\\u00");
			ps_buf_append_char(out, hex[(c >> 4) & 0x0F]);
			ps_buf_append_char(out, hex[c & 0x0F]);
		}else
			ps_buf_append_char(out, (char)c);
	}
	ps_buf_append_char(out, '"');
}

void ps_config_describe(const PsConfig *config, PsBuf *out)
{
	ps_buf_append_str(out, "[server]\nlisten = ");
	ps_config_toml_string(out, config->listen_address);
	ps_buf_append_str(out, "\nport = ");
	ps_buf_append_u64(out, (ps_u64)config->port);
	ps_buf_append_str(out, "\nmax_upload_size = ");
	ps_buf_append_u64(out, config->max_upload_size);
	ps_buf_append_str(out, "\n\n[storage]\nroot = ");
	ps_config_toml_string(out, config->data_root);
	ps_buf_append_str(out, "\n\n[index]\nfiles_url = ");
	ps_config_toml_string(out, config->files_url);
	ps_buf_append_char(out, '\n');
}
