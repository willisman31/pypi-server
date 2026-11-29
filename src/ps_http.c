/*
 * ps_http.c - HTTP/1.1 message parsing and formatting.
 */
#include <string.h>

#include "ps_http.h"

PsStatus ps_http_parse_request(PsHttpRequest *request, const char *data, size_t length)
{
	/* TODO: request-line and field parsing per RFC 9112 sections 3 and 5:
	 * reject bare CR, obs-fold, whitespace before ':', oversized heads
	 * (PS_HTTP_MAX_HEAD_SIZE) and too many fields (PS_HTTP_MAX_HEADERS). */
	(void)data;
	(void)length;
	request->method = PS_HTTP_METHOD_OTHER;
	request->method_text = NULL;
	request->method_length = 0;
	request->target = NULL;
	request->target_length = 0;
	request->version_minor = 0;
	request->header_count = 0;
	request->head_length = 0;
	return PS_ERR_UNIMPLEMENTED;
}

const PsHttpHeader *ps_http_find_header(const PsHttpRequest *request, const char *name)
{
	const PsHttpHeader *header;
	size_t length, i;
	unsigned int h;

	length = strlen(name);
	for(h = 0; h < request->header_count; h++)
	{
		header = &request->headers[h];
		if(header->name_length != length)
			continue;
		for(i = 0; i < length; i++)
			if(ps_ascii_lower(header->name[i]) != ps_ascii_lower(name[i]))
				break;
		if(i == length)
			return header;
	}
	return NULL;
}

const char *ps_http_status_text(int status)
{
	switch(status)
	{
		case 200 :
			return "OK";
		case 201 :
			return "Created";
		case 204 :
			return "No Content";
		case 301 :
			return "Moved Permanently";
		case 304 :
			return "Not Modified";
		case 400 :
			return "Bad Request";
		case 401 :
			return "Unauthorized";
		case 403 :
			return "Forbidden";
		case 404 :
			return "Not Found";
		case 405 :
			return "Method Not Allowed";
		case 406 :
			return "Not Acceptable";
		case 408 :
			return "Request Timeout";
		case 409 :
			return "Conflict";
		case 411 :
			return "Length Required";
		case 413 :
			return "Content Too Large";
		case 414 :
			return "URI Too Long";
		case 415 :
			return "Unsupported Media Type";
		case 431 :
			return "Request Header Fields Too Large";
		case 500 :
			return "Internal Server Error";
		case 501 :
			return "Not Implemented";
		case 503 :
			return "Service Unavailable";
		case 505 :
			return "HTTP Version Not Supported";
	}
	return "Unknown";
}

void ps_http_write_status(PsBuf *out, int status)
{
	ps_buf_append_str(out, "HTTP/1.1 ");
	ps_buf_append_u64_padded(out, (ps_u64)status, 3);
	ps_buf_append_char(out, ' ');
	ps_buf_append_str(out, ps_http_status_text(status));
	ps_buf_append_str(out, "\r\n");
}

void ps_http_write_header(PsBuf *out, const char *name, const char *value)
{
	ps_buf_append_str(out, name);
	ps_buf_append_str(out, ": ");
	ps_buf_append_str(out, value);
	ps_buf_append_str(out, "\r\n");
}

void ps_http_write_header_u64(PsBuf *out, const char *name, ps_u64 value)
{
	ps_buf_append_str(out, name);
	ps_buf_append_str(out, ": ");
	ps_buf_append_u64(out, value);
	ps_buf_append_str(out, "\r\n");
}

void ps_http_end_head(PsBuf *out)
{
	ps_buf_append_str(out, "\r\n");
}
