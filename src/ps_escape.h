/*
 * ps_escape.h - escaping for HTML, JSON and URLs.
 *
 * All functions append to a PsBuf and follow its sticky-error convention.
 */
#ifndef PS_ESCAPE_H
#define PS_ESCAPE_H

#include "ps_base.h"
#include "ps_str.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Escapes & < > " ' so the result is safe in HTML text and in quoted
 * attribute values. */
extern void ps_escape_html(PsBuf *buf, const char *text);

/* Appends `text` as a quoted JSON string (RFC 8259). Bytes >= 0x80 are
 * copied unchanged, so the input must be valid UTF-8. */
extern void ps_escape_json(PsBuf *buf, const char *text);

/* Percent-encodes every byte outside the RFC 3986 unreserved set
 * [A-Za-z0-9-._~], making `text` safe as one URL path segment. The output
 * contains no HTML metacharacters. */
extern void ps_escape_url_component(PsBuf *buf, const char *text);

/* Decodes %XX sequences from text[0..length). '+' is left alone (it only
 * means space in form-encoded query strings). Rejects malformed escapes and
 * %00 with PS_ERR_INVALID. */
extern PsStatus ps_unescape_url(PsBuf *buf, const char *text, size_t length);

#ifdef __cplusplus
}
#endif

#endif
