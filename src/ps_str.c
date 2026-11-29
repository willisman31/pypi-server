/*
 * ps_str.c - growable byte buffers, string lists and ASCII helpers.
 */
#include <stdlib.h>
#include <string.h>

#include "ps_str.h"

#define PS_BUF_MIN_CAPACITY 64
#define PS_STRLIST_MIN_CAPACITY 16
#define PS_SIZE_MAX ((size_t)-1)

void ps_buf_init(PsBuf *buf)
{
	buf->data = NULL;
	buf->length = 0;
	buf->capacity = 0;
	buf->failed = FALSE;
}

void ps_buf_free(PsBuf *buf)
{
	if(buf->data != NULL)
		free(buf->data);
	ps_buf_init(buf);
}

void ps_buf_clear(PsBuf *buf)
{
	buf->length = 0;
	buf->failed = FALSE;
	if(buf->data != NULL)
		buf->data[0] = '\0';
}

int ps_buf_reserve(PsBuf *buf, size_t extra)
{
	size_t needed, capacity;
	char *data;

	if(buf->failed)
		return FALSE;
	/* length + extra + 1 for the '\0' must not wrap around */
	if(extra > PS_SIZE_MAX - buf->length - 1)
	{
		buf->failed = TRUE;
		return FALSE;
	}
	needed = buf->length + extra + 1;
	if(needed <= buf->capacity)
		return TRUE;
	capacity = buf->capacity;
	if(capacity < PS_BUF_MIN_CAPACITY)
		capacity = PS_BUF_MIN_CAPACITY;
	while(capacity < needed)
	{
		if(capacity > PS_SIZE_MAX / 2)
		{
			capacity = needed;
			break;
		}
		capacity *= 2;
	}
	data = (char *)realloc(buf->data, capacity);
	if(data == NULL)
	{
		buf->failed = TRUE;
		return FALSE;
	}
	buf->data = data;
	buf->capacity = capacity;
	return TRUE;
}

void ps_buf_append(PsBuf *buf, const void *data, size_t length)
{
	if(!ps_buf_reserve(buf, length))
		return;
	if(length > 0)
		memcpy(buf->data + buf->length, data, length);
	buf->length += length;
	buf->data[buf->length] = '\0';
}

void ps_buf_append_str(PsBuf *buf, const char *text)
{
	ps_buf_append(buf, text, strlen(text));
}

void ps_buf_append_char(PsBuf *buf, char c)
{
	ps_buf_append(buf, &c, 1);
}

void ps_buf_append_u64_padded(PsBuf *buf, ps_u64 value, unsigned int width)
{
	char digits[24]; /* 2^64 has 20 decimal digits */
	char ordered[24];
	unsigned int count, i;

	count = 0;
	do{
		digits[count++] = (char)('0' + (int)(value % 10));
		value /= 10;
	}while(value != 0);
	if(width > 20)
		width = 20;
	while(count < width)
		digits[count++] = '0';
	for(i = 0; i < count; i++)
		ordered[i] = digits[count - 1 - i];
	ps_buf_append(buf, ordered, count);
}

void ps_buf_append_u64(PsBuf *buf, ps_u64 value)
{
	ps_buf_append_u64_padded(buf, value, 1);
}

void ps_buf_append_i64(PsBuf *buf, ps_i64 value)
{
	ps_u64 magnitude;

	if(value < 0)
	{
		ps_buf_append_char(buf, '-');
		/* -(value + 1) cannot overflow, even for the most negative value */
		magnitude = (ps_u64)(-(value + 1)) + 1;
	}else
		magnitude = (ps_u64)value;
	ps_buf_append_u64(buf, magnitude);
}

const char *ps_buf_str(const PsBuf *buf)
{
	if(buf->data == NULL)
		return "";
	return buf->data;
}

PsStatus ps_buf_status(const PsBuf *buf)
{
	return buf->failed ? PS_ERR_NOMEM : PS_OK;
}

void ps_strlist_init(PsStrList *list)
{
	list->items = NULL;
	list->count = 0;
	list->capacity = 0;
}

void ps_strlist_free(PsStrList *list)
{
	size_t i;

	for(i = 0; i < list->count; i++)
		free(list->items[i]);
	if(list->items != NULL)
		free(list->items);
	ps_strlist_init(list);
}

PsStatus ps_strlist_push(PsStrList *list, const char *text)
{
	char **items;
	char *copy;
	size_t capacity;

	if(list->count == list->capacity)
	{
		capacity = list->capacity == 0 ? PS_STRLIST_MIN_CAPACITY : list->capacity * 2;
		if(capacity < list->capacity || capacity > PS_SIZE_MAX / sizeof(char *))
			return PS_ERR_NOMEM;
		items = (char **)realloc(list->items, capacity * sizeof(char *));
		if(items == NULL)
			return PS_ERR_NOMEM;
		list->items = items;
		list->capacity = capacity;
	}
	copy = ps_str_dup(text);
	if(copy == NULL)
		return PS_ERR_NOMEM;
	list->items[list->count++] = copy;
	return PS_OK;
}

static int ps_strlist_compare(const void *a, const void *b)
{
	return strcmp(*(char * const *)a, *(char * const *)b);
}

void ps_strlist_sort(PsStrList *list)
{
	if(list->count > 1)
		qsort(list->items, list->count, sizeof(char *), ps_strlist_compare);
}

char *ps_str_dup_n(const char *text, size_t length)
{
	char *copy;

	if(length == PS_SIZE_MAX)
		return NULL;
	copy = (char *)malloc(length + 1);
	if(copy == NULL)
		return NULL;
	if(length > 0)
		memcpy(copy, text, length);
	copy[length] = '\0';
	return copy;
}

char *ps_str_dup(const char *text)
{
	return ps_str_dup_n(text, strlen(text));
}

int ps_ascii_is_digit(char c)
{
	return c >= '0' && c <= '9';
}

int ps_ascii_is_alpha(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

int ps_ascii_is_alnum(char c)
{
	return ps_ascii_is_digit(c) || ps_ascii_is_alpha(c);
}

int ps_ascii_is_hex(char c)
{
	return ps_ascii_is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

char ps_ascii_lower(char c)
{
	if(c >= 'A' && c <= 'Z')
		return (char)(c - 'A' + 'a');
	return c;
}

int ps_str_equal_nocase(const char *a, const char *b)
{
	while(*a != '\0' && ps_ascii_lower(*a) == ps_ascii_lower(*b))
	{
		a++;
		b++;
	}
	return ps_ascii_lower(*a) == ps_ascii_lower(*b);
}

int ps_str_has_prefix(const char *text, const char *prefix)
{
	return strncmp(text, prefix, strlen(prefix)) == 0;
}

int ps_str_has_suffix(const char *text, const char *suffix)
{
	size_t text_length, suffix_length;

	text_length = strlen(text);
	suffix_length = strlen(suffix);
	if(suffix_length > text_length)
		return FALSE;
	return strcmp(text + text_length - suffix_length, suffix) == 0;
}

PsStatus ps_str_copy(char *out, size_t out_size, const char *text)
{
	size_t length;

	length = strlen(text);
	if(length >= out_size)
	{
		if(out_size > 0)
			out[0] = '\0';
		return PS_ERR_TOO_LONG;
	}
	memcpy(out, text, length + 1);
	return PS_OK;
}

PsStatus ps_path_join(char *out, size_t out_size, const char *dir, const char *name)
{
	size_t dir_length, name_length, separator;

	dir_length = strlen(dir);
	name_length = strlen(name);
	separator = (dir_length > 0 && dir[dir_length - 1] != '/') ? 1 : 0;
	if(out_size == 0 || dir_length + separator + name_length >= out_size)
	{
		if(out_size > 0)
			out[0] = '\0';
		return PS_ERR_TOO_LONG;
	}
	memcpy(out, dir, dir_length);
	if(separator)
		out[dir_length] = '/';
	memcpy(out + dir_length + separator, name, name_length + 1);
	return PS_OK;
}

const char *ps_path_basename(const char *path)
{
	const char *slash;

	slash = strrchr(path, '/');
	if(slash == NULL)
		return path;
	return slash + 1;
}
