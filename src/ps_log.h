/*
 * ps_log.h - minimal leveled logging to stderr.
 *
 * Messages look like "pypi_admin: warning: <text>". The program name and the
 * level threshold are process-wide settings.
 */
#ifndef PS_LOG_H
#define PS_LOG_H

#include "ps_base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum{
	PS_LOG_ERROR = 0,
	PS_LOG_WARNING,
	PS_LOG_INFO,
	PS_LOG_DEBUG
}PsLogLevel;

extern void ps_log_set_program(const char *name);
/* Messages above `level` are dropped. The default is PS_LOG_INFO. */
extern void ps_log_set_level(PsLogLevel level);
extern PsLogLevel ps_log_get_level(void);
/* printf-style; a newline is added. */
extern void ps_log(PsLogLevel level, const char *format, ...);

#ifdef __cplusplus
}
#endif

#endif
