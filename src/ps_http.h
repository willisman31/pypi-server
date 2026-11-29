/*
 * ps_http.h - HTTP/1.1 message parsing and formatting (RFC 9110, RFC 9112).
 *
 * Pure protocol code with no sockets, so the server, a test client and unit
 * tests can all use it. The network loop lives in ps_httpd.
 *
 * STATUS: scaffolding. Response formatting and header lookup work;
 * ps_http_parse_request() is not written yet.
 */
#ifndef PS_HTTP_H
#define PS_HTTP_H

#include "ps_base.h"
#include "ps_str.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PS_HTTP_MAX_HEADERS 64
/* Requests whose head (request line plus header fields) is larger than this
 * are rejected with 431. */
#define PS_HTTP_MAX_HEAD_SIZE 16384

typedef enum{
	PS_HTTP_METHOD_OTHER = 0,
	PS_HTTP_METHOD_GET,
	PS_HTTP_METHOD_HEAD,
	PS_HTTP_METHOD_POST
}PsHttpMethod;

/* Pointers into the caller's receive buffer; not '\0'-terminated. */
typedef struct{
	const char *name;
	size_t name_length;
	const char *value;          /* surrounding whitespace removed */
	size_t value_length;
}PsHttpHeader;

typedef struct{
	PsHttpMethod method;
	const char *method_text;
	size_t method_length;
	const char *target;         /* request-target as sent */
	size_t target_length;
	unsigned int version_minor; /* HTTP/1.<minor> */
	PsHttpHeader headers[PS_HTTP_MAX_HEADERS];
	unsigned int header_count;
	size_t head_length;         /* bytes up to and including the blank line */
}PsHttpRequest;

/* Parses the request head at the start of data[0..length). Returns
 * PS_ERR_INCOMPLETE until the blank line that ends the head has arrived.
 * The request points into `data`, which must outlive it. */
extern PsStatus ps_http_parse_request(PsHttpRequest *request, const char *data, size_t length);

/* Case-insensitive lookup; NULL if absent. */
extern const PsHttpHeader *ps_http_find_header(const PsHttpRequest *request, const char *name);

/* Reason phrase for a status code, e.g. "Not Found". */
extern const char *ps_http_status_text(int status);

/* Response head writers: a status line, header fields, then the empty
 * line that ends the head. */
extern void ps_http_write_status(PsBuf *out, int status);
extern void ps_http_write_header(PsBuf *out, const char *name, const char *value);
extern void ps_http_write_header_u64(PsBuf *out, const char *name, ps_u64 value);
extern void ps_http_end_head(PsBuf *out);

#ifdef __cplusplus
}
#endif

#endif
