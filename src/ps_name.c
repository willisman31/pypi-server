/*
 * ps_name.c - Python project names (PyPA "Name normalization" spec, PEP 503).
 */
#include <string.h>

#include "ps_name.h"
#include "ps_str.h"

static int ps_name_is_separator(char c)
{
	return c == '-' || c == '_' || c == '.';
}

int ps_name_is_valid(const char *name)
{
	size_t length, i;

	length = strlen(name);
	if(length == 0)
		return FALSE;
	if(!ps_ascii_is_alnum(name[0]) || !ps_ascii_is_alnum(name[length - 1]))
		return FALSE;
	for(i = 1; i + 1 < length; i++)
		if(!ps_ascii_is_alnum(name[i]) && !ps_name_is_separator(name[i]))
			return FALSE;
	return TRUE;
}

int ps_name_is_normalized(const char *name)
{
	size_t i;

	if(!ps_name_is_valid(name))
		return FALSE;
	for(i = 0; name[i] != '\0'; i++)
	{
		if(name[i] >= 'A' && name[i] <= 'Z')
			return FALSE;
		if(name[i] == '_' || name[i] == '.')
			return FALSE;
		if(name[i] == '-' && name[i + 1] == '-')
			return FALSE;
	}
	return TRUE;
}

static PsStatus ps_name_collapse(const char *name, char separator, char *out, size_t out_size)
{
	size_t used, i;
	char c;

	if(out_size == 0)
		return PS_ERR_TOO_LONG;
	used = 0;
	i = 0;
	while(name[i] != '\0')
	{
		if(ps_name_is_separator(name[i]))
		{
			c = separator;
			while(ps_name_is_separator(name[i]))
				i++;
		}else
			c = ps_ascii_lower(name[i++]);
		if(used + 1 >= out_size)
		{
			out[0] = '\0';
			return PS_ERR_TOO_LONG;
		}
		out[used++] = c;
	}
	out[used] = '\0';
	return PS_OK;
}

PsStatus ps_name_normalize(const char *name, char *out, size_t out_size)
{
	return ps_name_collapse(name, '-', out, out_size);
}

PsStatus ps_name_escape_filename(const char *name, char *out, size_t out_size)
{
	return ps_name_collapse(name, '_', out, out_size);
}

/* Returns the next character of the normalized form of *cursor and advances
 * the cursor past it; returns '\0' at the end. */
static char ps_name_next(const char **cursor)
{
	const char *p;
	char c;

	p = *cursor;
	if(*p == '\0')
		return '\0';
	if(ps_name_is_separator(*p))
	{
		while(ps_name_is_separator(*p))
			p++;
		c = '-';
	}else
	{
		c = ps_ascii_lower(*p);
		p++;
	}
	*cursor = p;
	return c;
}

int ps_name_equal(const char *a, const char *b)
{
	char ca, cb;

	do{
		ca = ps_name_next(&a);
		cb = ps_name_next(&b);
		if(ca != cb)
			return FALSE;
	}while(ca != '\0');
	return TRUE;
}
