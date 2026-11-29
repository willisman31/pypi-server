/*
 * ps_log.c - minimal leveled logging to stderr.
 *
 * Not thread safe yet: when the server gains worker threads, ps_log() needs a
 * lock (or one write() per message) so lines do not interleave.
 */
#include <stdarg.h>
#include <stdio.h>

#include "ps_log.h"

static const char *ps_log_program = "pypi-server";
static PsLogLevel ps_log_level = PS_LOG_INFO;

void ps_log_set_program(const char *name)
{
	ps_log_program = name;
}

void ps_log_set_level(PsLogLevel level)
{
	ps_log_level = level;
}

PsLogLevel ps_log_get_level(void)
{
	return ps_log_level;
}

static const char *ps_log_prefix(PsLogLevel level)
{
	switch(level)
	{
		case PS_LOG_ERROR :
			return "error: ";
		case PS_LOG_WARNING :
			return "warning: ";
		case PS_LOG_INFO :
			return "";
		case PS_LOG_DEBUG :
			return "debug: ";
	}
	return "";
}

void ps_log(PsLogLevel level, const char *format, ...)
{
	va_list args;

	if(level > ps_log_level)
		return;
	fprintf(stderr, "%s: %s", ps_log_program, ps_log_prefix(level));
	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);
	fputc('\n', stderr);
}
