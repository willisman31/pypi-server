/*
 * ps_config.h - server and tool configuration.
 *
 * Settings come from built-in defaults, then a TOML file (see
 * docs/pypi-server.example.toml), then command-line overrides. The same
 * struct is shared by pypi_server and every CLI tool, so tools always agree
 * with the server about where things live.
 */
#ifndef PS_CONFIG_H
#define PS_CONFIG_H

#include "ps_base.h"
#include "ps_str.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PS_CONFIG_DEFAULT_LISTEN "127.0.0.1"
#define PS_CONFIG_DEFAULT_PORT 8080
#define PS_CONFIG_DEFAULT_ROOT "."
/* 100 MiB, PyPI's default per-file limit */
#define PS_CONFIG_DEFAULT_MAX_UPLOAD 104857600
#define PS_CONFIG_ADDRESS_MAX 64
/* Configuration files larger than this are rejected. */
#define PS_CONFIG_FILE_MAX 1048576

typedef struct{
	/* [server] */
	char listen_address[PS_CONFIG_ADDRESS_MAX];
	unsigned int port;
	ps_u64 max_upload_size;
	/* [storage] */
	char data_root[PS_PATH_MAX];
	/* [index] */
	char files_url[PS_PATH_MAX];
}PsConfig;

/* Fills in the built-in defaults. */
extern void ps_config_init(PsConfig *config);

/* Applies a TOML configuration file on top of `config`. Unknown tables and
 * keys are errors, so typos do not go unnoticed. On failure a message is
 * appended to `error`. */
extern PsStatus ps_config_load(PsConfig *config, const char *path, PsBuf *error);

/* Writes "<data_root>/<subdir>" into out[out_size]. */
extern PsStatus ps_config_path(const PsConfig *config, const char *subdir, char *out, size_t out_size);

/* Appends the effective configuration as a TOML document. */
extern void ps_config_describe(const PsConfig *config, PsBuf *out);

#ifdef __cplusplus
}
#endif

#endif
