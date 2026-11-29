/*
 * ps_escape.c - escaping for HTML, JSON and URLs.
 */
#include "ps_escape.h"

static const char *ps_escape_html_entity(char c)
{
	switch(c)
	{
		case '&' :
			return "&amp;";
		case '<' :
			return "&lt;";
		case '>' :
			return "&gt;";
		case '"' :
			return "&quot;";
		case '\'' :
			return "&#39;";
	}
	return NULL;
}

void ps_escape_html(PsBuf *buf, const char *text)
{
	const char *run, *entity;

	/* copy runs of safe characters in one append */
	run = text;
	for(; *text != '\0'; text++)
	{
		entity = ps_escape_html_entity(*text);
		if(entity == NULL)
			continue;
		ps_buf_append(buf, run, (size_t)(text - run));
		ps_buf_append_str(buf, entity);
		run = text + 1;
	}
	ps_buf_append(buf, run, (size_t)(text - run));
}

void ps_escape_json(PsBuf *buf, const char *text)
{
	static const char hex[] = "0123456789abcdef";
	unsigned char c;

	ps_buf_append_char(buf, '"');
	for(; *text != '\0'; text++)
	{
		c = (unsigned char)*text;
		switch(c)
		{
			case '"' :
				ps_buf_append_str(buf, "\\\"");
				break;
			case '\\' :
				ps_buf_append_str(buf, "\\\\");
				break;
			case '\b' :
				ps_buf_append_str(buf, "\\b");
				break;
			case '\f' :
				ps_buf_append_str(buf, "\\f");
				break;
			case '\n' :
				ps_buf_append_str(buf, "\\n");
				break;
			case '\r' :
				ps_buf_append_str(buf, "\\r");
				break;
			case '\t' :
				ps_buf_append_str(buf, "\\t");
				break;
			default :
				if(c < 0x20)
				{
					ps_buf_append_str(buf, "\\u00");
					ps_buf_append_char(buf, hex[(c >> 4) & 0x0F]);
					ps_buf_append_char(buf, hex[c & 0x0F]);
				}else
					ps_buf_append_char(buf, (char)c);
				break;
		}
	}
	ps_buf_append_char(buf, '"');
}

static int ps_escape_is_unreserved(char c)
{
	return ps_ascii_is_alnum(c) || c == '-' || c == '.' || c == '_' || c == '~';
}

void ps_escape_url_component(PsBuf *buf, const char *text)
{
	static const char hex[] = "0123456789ABCDEF";
	unsigned char c;

	for(; *text != '\0'; text++)
	{
		if(ps_escape_is_unreserved(*text))
		{
			ps_buf_append_char(buf, *text);
			continue;
		}
		c = (unsigned char)*text;
		ps_buf_append_char(buf, '%');
		ps_buf_append_char(buf, hex[(c >> 4) & 0x0F]);
		ps_buf_append_char(buf, hex[c & 0x0F]);
	}
}

static unsigned int ps_escape_hex_value(char c)
{
	if(c >= '0' && c <= '9')
		return (unsigned int)(c - '0');
	if(c >= 'a' && c <= 'f')
		return (unsigned int)(c - 'a' + 10);
	return (unsigned int)(c - 'A' + 10);
}

PsStatus ps_unescape_url(PsBuf *buf, const char *text, size_t length)
{
	unsigned int value;
	size_t i;

	for(i = 0; i < length; i++)
	{
		if(text[i] != '%')
		{
			if(text[i] == '\0')
				return PS_ERR_INVALID;
			ps_buf_append_char(buf, text[i]);
			continue;
		}
		if(i + 2 >= length || !ps_ascii_is_hex(text[i + 1]) || !ps_ascii_is_hex(text[i + 2]))
			return PS_ERR_INVALID;
		value = ps_escape_hex_value(text[i + 1]) * 16 + ps_escape_hex_value(text[i + 2]);
		if(value == 0)
			return PS_ERR_INVALID;
		ps_buf_append_char(buf, (char)value);
		i += 2;
	}
	return ps_buf_status(buf);
}
