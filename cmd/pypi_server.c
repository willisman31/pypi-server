/*
 * pypi_server.c - pypi_server, the package index daemon.
 */
#include <stdio.h>
#include <string.h>

#include "../src/ps_base.h"
#include "../src/ps_config.h"
#include "../src/ps_httpd.h"
#include "../src/ps_log.h"
#include "../src/ps_str.h"

#define SERVER_EXIT_OK 0
#define SERVER_EXIT_FAILURE 1
#define SERVER_EXIT_USAGE 2

static void server_usage(FILE *out)
{
	fputs("usage: pypi_server [options]\n"
		"\n"
		"  -c, --config FILE     read settings from a TOML file\n"
		"  -r, --root DIR        data root\n"
		"  -l, --listen ADDRESS  address to listen on\n"
		"  -p, --port PORT       port to listen on\n"
		"      --check-config    validate the configuration, print it, and exit\n"
		"  -V, --version         print the version and exit\n"
		"  -h, --help            print this help and exit\n", out);
}

static int server_is_option(const char *arg, const char *short_name, const char *long_name)
{
	return (short_name != NULL && strcmp(arg, short_name) == 0) || strcmp(arg, long_name) == 0;
}

/* Decimal 1..65535 with no sign or trailing characters. */
static int server_parse_port(const char *text, unsigned int *port)
{
	unsigned long value;
	size_t i;

	value = 0;
	if(text[0] == '\0')
		return FALSE;
	for(i = 0; text[i] != '\0'; i++)
	{
		if(!ps_ascii_is_digit(text[i]))
			return FALSE;
		value = value * 10 + (unsigned long)(text[i] - '0');
		if(value > 65535)
			return FALSE;
	}
	if(value == 0)
		return FALSE;
	*port = (unsigned int)value;
	return TRUE;
}

int main(int argc, char **argv)
{
	const char *config_path, *root, *listen_address, *port;
	int i, check_config;
	PsConfig config;
	PsStatus status;
	PsBuf text;

	ps_log_set_program("pypi_server");
	config_path = NULL;
	root = NULL;
	listen_address = NULL;
	port = NULL;
	check_config = FALSE;
	for(i = 1; i < argc; i++)
	{
		if(server_is_option(argv[i], "-h", "--help"))
		{
			server_usage(stdout);
			return SERVER_EXIT_OK;
		}
		if(server_is_option(argv[i], "-V", "--version"))
		{
			printf("pypi_server %s\n", PS_VERSION_STRING);
			return SERVER_EXIT_OK;
		}
		if(server_is_option(argv[i], NULL, "--check-config"))
		{
			check_config = TRUE;
			continue;
		}
		if(i + 1 >= argc)
		{
			ps_log(PS_LOG_ERROR, "unknown option or missing value: '%s'", argv[i]);
			return SERVER_EXIT_USAGE;
		}
		if(server_is_option(argv[i], "-c", "--config"))
			config_path = argv[++i];
		else if(server_is_option(argv[i], "-r", "--root"))
			root = argv[++i];
		else if(server_is_option(argv[i], "-l", "--listen"))
			listen_address = argv[++i];
		else if(server_is_option(argv[i], "-p", "--port"))
			port = argv[++i];
		else
		{
			ps_log(PS_LOG_ERROR, "unknown option '%s'", argv[i]);
			return SERVER_EXIT_USAGE;
		}
	}

	ps_config_init(&config);
	ps_buf_init(&text);
	if(config_path != NULL)
	{
		status = ps_config_load(&config, config_path, &text);
		if(status != PS_OK)
		{
			ps_log(PS_LOG_ERROR, "%s", ps_buf_str(&text));
			ps_buf_free(&text);
			return SERVER_EXIT_FAILURE;
		}
	}
	if((root != NULL && ps_str_copy(config.data_root, PS_PATH_MAX, root) != PS_OK) ||
		(listen_address != NULL && ps_str_copy(config.listen_address, PS_CONFIG_ADDRESS_MAX, listen_address) != PS_OK))
	{
		ps_log(PS_LOG_ERROR, "option value too long");
		ps_buf_free(&text);
		return SERVER_EXIT_USAGE;
	}
	if(port != NULL && !server_parse_port(port, &config.port))
	{
		ps_log(PS_LOG_ERROR, "invalid port '%s'", port);
		ps_buf_free(&text);
		return SERVER_EXIT_USAGE;
	}
	if(check_config)
	{
		ps_buf_clear(&text);
		ps_config_describe(&config, &text);
		fputs(ps_buf_str(&text), stdout);
		ps_buf_free(&text);
		return SERVER_EXIT_OK;
	}
	ps_buf_free(&text);

	status = ps_httpd_run(&config);
	if(status != PS_OK)
		return SERVER_EXIT_FAILURE;
	return SERVER_EXIT_OK;
}
