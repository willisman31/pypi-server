/*
 * ps_base.c - status code descriptions.
 */
#include "ps_base.h"

const char *ps_status_string(PsStatus status)
{
	switch(status)
	{
		case PS_OK :
			return "ok";
		case PS_ERR_NOMEM :
			return "out of memory";
		case PS_ERR_INVALID :
			return "invalid input";
		case PS_ERR_TOO_LONG :
			return "input too long";
		case PS_ERR_NOT_FOUND :
			return "not found";
		case PS_ERR_EXISTS :
			return "already exists";
		case PS_ERR_IO :
			return "input/output error";
		case PS_ERR_INCOMPLETE :
			return "incomplete input";
		case PS_ERR_UNSUPPORTED :
			return "unsupported";
		case PS_ERR_UNIMPLEMENTED :
			return "not implemented yet";
	}
	return "unknown error";
}
