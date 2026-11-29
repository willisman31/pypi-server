/*
 * ps_httpd.h - the HTTP server: listening socket, connections and routing.
 *
 * Planned routes (docs/architecture.md):
 *
 *     GET  /simple/                 project list (HTML or JSON, negotiated)
 *     GET  /simple/<project>/       project page (HTML or JSON, negotiated)
 *     GET  /packages/<project>/<f>  distribution files and .metadata files
 *     POST /legacy/                 twine-compatible upload
 *     GET  /_health                 liveness check for deployment tooling
 *
 * STATUS: scaffolding. ps_httpd_run() reports PS_ERR_UNIMPLEMENTED.
 */
#ifndef PS_HTTPD_H
#define PS_HTTPD_H

#include "ps_base.h"
#include "ps_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Serves the repository described by `config` until stopped by SIGINT or
 * SIGTERM. */
extern PsStatus ps_httpd_run(const PsConfig *config);

#ifdef __cplusplus
}
#endif

#endif
