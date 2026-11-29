/*
 * toml.c - a TOML v1.1.0 parser in Dependable C (C89 subset).
 *
 * STATUS: scaffolding. The value tree, accessors and freeing are in place;
 * toml_parse() reports TOML_ERROR_UNIMPLEMENTED. See README in this
 * directory for the implementation plan and the toml-test workflow.
 */
#include <stdlib.h>
#include <string.h>

#include "toml.h"

#define TOML_TRUE 1
#define TOML_FALSE 0

/* One node of the document tree. A single struct type with separate fields
 * instead of a union: Dependable C discourages pointers into union members,
 * and configuration files are small. */
struct TomlValue{
	TomlType type;
	unsigned int flags;      /* parser bookkeeping, see TOML_FLAG_* */
	char *string;            /* TOML_TYPE_STRING; '\0'-terminated */
	size_t string_length;
	toml_int64 integer;
	double number;
	int boolean;
	TomlDateTime datetime;
	/* arrays and tables: `count` children; tables also have keys */
	TomlValue **children;
	char **keys;
	size_t *key_lengths;
	size_t count;
	size_t capacity;
};

/* Flags the parser will need to enforce the "define only once" rules. */
#define TOML_FLAG_DEFINED     1  /* created by a [header] or key/value */
#define TOML_FLAG_IMPLICIT    2  /* created only as a parent of a header */
#define TOML_FLAG_DOTTED      4  /* created by a dotted key */
#define TOML_FLAG_INLINE      8  /* inline table or static array: sealed */
#define TOML_FLAG_TABLE_ARRAY 16 /* array created by [[header]] */

static void toml_error_set(TomlError *error, TomlStatus status, unsigned long line, unsigned long column, const char *message)
{
	size_t length;

	if(error == NULL)
		return;
	error->status = status;
	error->line = line;
	error->column = column;
	length = strlen(message);
	if(length >= TOML_ERROR_MESSAGE_SIZE)
		length = TOML_ERROR_MESSAGE_SIZE - 1;
	memcpy(error->message, message, length);
	error->message[length] = '\0';
}

TomlValue *toml_parse(const char *text, size_t length, TomlError *error)
{
	(void)text;
	(void)length;
	toml_error_set(error, TOML_ERROR_UNIMPLEMENTED, 0, 0, "the TOML parser is not implemented yet");
	return NULL;
}

/* Recursion depth is bounded by TOML_MAX_DEPTH, which the parser enforces. */
static void toml_free_value(TomlValue *value)
{
	size_t i;

	for(i = 0; i < value->count; i++)
	{
		toml_free_value(value->children[i]);
		if(value->keys != NULL)
			free(value->keys[i]);
	}
	free(value->children);
	free(value->keys);
	free(value->key_lengths);
	free(value->string);
	free(value);
}

void toml_free(TomlValue *root)
{
	if(root != NULL)
		toml_free_value(root);
}

const char *toml_status_string(TomlStatus status)
{
	switch(status)
	{
		case TOML_OK :
			return "ok";
		case TOML_ERROR_NOMEM :
			return "out of memory";
		case TOML_ERROR_SYNTAX :
			return "syntax error";
		case TOML_ERROR_ENCODING :
			return "invalid encoding";
		case TOML_ERROR_DUPLICATE :
			return "duplicate definition";
		case TOML_ERROR_RANGE :
			return "value out of range";
		case TOML_ERROR_DEPTH :
			return "nesting too deep";
		case TOML_ERROR_UNIMPLEMENTED :
			return "not implemented";
	}
	return "unknown error";
}

TomlType toml_type(const TomlValue *value)
{
	if(value == NULL)
		return TOML_TYPE_NONE;
	return value->type;
}

const char *toml_type_name(TomlType type)
{
	switch(type)
	{
		case TOML_TYPE_NONE :
			return "none";
		case TOML_TYPE_TABLE :
			return "table";
		case TOML_TYPE_ARRAY :
			return "array";
		case TOML_TYPE_STRING :
			return "string";
		case TOML_TYPE_INTEGER :
			return "integer";
		case TOML_TYPE_FLOAT :
			return "float";
		case TOML_TYPE_BOOLEAN :
			return "bool";
		case TOML_TYPE_OFFSET_DATETIME :
			return "datetime";
		case TOML_TYPE_LOCAL_DATETIME :
			return "datetime-local";
		case TOML_TYPE_LOCAL_DATE :
			return "date-local";
		case TOML_TYPE_LOCAL_TIME :
			return "time-local";
	}
	return "none";
}

size_t toml_table_count(const TomlValue *table)
{
	if(table == NULL || table->type != TOML_TYPE_TABLE)
		return 0;
	return table->count;
}

const char *toml_table_key(const TomlValue *table, size_t index, size_t *length)
{
	if(table == NULL || table->type != TOML_TYPE_TABLE || index >= table->count)
		return NULL;
	if(length != NULL)
		*length = table->key_lengths[index];
	return table->keys[index];
}

const TomlValue *toml_table_value(const TomlValue *table, size_t index)
{
	if(table == NULL || table->type != TOML_TYPE_TABLE || index >= table->count)
		return NULL;
	return table->children[index];
}

const TomlValue *toml_table_get(const TomlValue *table, const char *key)
{
	size_t i, length;

	if(table == NULL || table->type != TOML_TYPE_TABLE)
		return NULL;
	length = strlen(key);
	for(i = 0; i < table->count; i++)
		if(table->key_lengths[i] == length && memcmp(table->keys[i], key, length) == 0)
			return table->children[i];
	return NULL;
}

size_t toml_array_count(const TomlValue *array)
{
	if(array == NULL || array->type != TOML_TYPE_ARRAY)
		return 0;
	return array->count;
}

const TomlValue *toml_array_get(const TomlValue *array, size_t index)
{
	if(array == NULL || array->type != TOML_TYPE_ARRAY || index >= array->count)
		return NULL;
	return array->children[index];
}

int toml_get_string(const TomlValue *value, const char **text, size_t *length)
{
	if(value == NULL || value->type != TOML_TYPE_STRING)
		return TOML_FALSE;
	*text = value->string;
	if(length != NULL)
		*length = value->string_length;
	return TOML_TRUE;
}

int toml_get_integer(const TomlValue *value, toml_int64 *out)
{
	if(value == NULL || value->type != TOML_TYPE_INTEGER)
		return TOML_FALSE;
	*out = value->integer;
	return TOML_TRUE;
}

int toml_get_float(const TomlValue *value, double *out)
{
	if(value == NULL || value->type != TOML_TYPE_FLOAT)
		return TOML_FALSE;
	*out = value->number;
	return TOML_TRUE;
}

int toml_get_boolean(const TomlValue *value, int *out)
{
	if(value == NULL || value->type != TOML_TYPE_BOOLEAN)
		return TOML_FALSE;
	*out = value->boolean;
	return TOML_TRUE;
}

int toml_get_datetime(const TomlValue *value, TomlDateTime *out)
{
	if(value == NULL)
		return TOML_FALSE;
	if(value->type != TOML_TYPE_OFFSET_DATETIME && value->type != TOML_TYPE_LOCAL_DATETIME &&
		value->type != TOML_TYPE_LOCAL_DATE && value->type != TOML_TYPE_LOCAL_TIME)
		return TOML_FALSE;
	*out = value->datetime;
	return TOML_TRUE;
}
