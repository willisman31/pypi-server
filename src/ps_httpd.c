/*
 * ps_httpd.c - the HTTP server: listening socket, connections and routing.
 *
 * STATUS: scaffolding. The plan:
 *   - ps_net (new, POSIX): listen/accept/read/write with timeouts
 *   - one connection loop that reads a head, parses it with ps_http,
 *     routes it, and streams the response
 *   - static files come from <root>/simple and <root>/packages; the Accept
 *     header chooses index.html or index.json
 *   - uploads stream multipart/form-data into <root>/incoming, are verified
 *     against sha256_digest, then moved with ps_repo_arrange() and the
 *     index regenerated
 */
#include "ps_httpd.h"
#include "ps_log.h"

PsStatus ps_httpd_run(const PsConfig *config)
{
	(void)config;
	ps_log(PS_LOG_ERROR, "the HTTP server is not implemented yet");
	return PS_ERR_UNIMPLEMENTED;
}
