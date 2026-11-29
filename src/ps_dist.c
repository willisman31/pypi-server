/*
 * ps_dist.c - distribution file names (wheels and source distributions).
 */
#include <string.h>

#include "ps_dist.h"
#include "ps_name.h"
#include "ps_str.h"

/* A wheel name has 5 or 6 dash-separated parts. */
#define PS_DIST_WHEEL_PARTS_MAX 6

static void ps_dist_clear(PsDistFile *dist)
{
	dist->kind = PS_DIST_UNKNOWN;
	dist->canonical = FALSE;
	dist->name[0] = '\0';
	dist->project[0] = '\0';
	dist->version[0] = '\0';
	dist->build_tag[0] = '\0';
	dist->python_tag[0] = '\0';
	dist->abi_tag[0] = '\0';
	dist->platform_tag[0] = '\0';
}

int ps_dist_is_safe_filename(const char *filename)
{
	size_t length, i;
	char c;

	length = strlen(filename);
	if(length == 0 || length >= PS_FILENAME_MAX)
		return FALSE;
	if(filename[0] == '.' || filename[0] == '-')
		return FALSE;
	for(i = 0; i < length; i++)
	{
		c = filename[i];
		if(!ps_ascii_is_alnum(c) && c != '.' && c != '_' && c != '-' && c != '+' && c != '!')
			return FALSE;
	}
	return TRUE;
}

static PsStatus ps_dist_copy_part(char *out, const char *start, size_t length)
{
	if(length == 0)
		return PS_ERR_INVALID;
	if(length >= PS_DIST_FIELD_MAX)
		return PS_ERR_TOO_LONG;
	memcpy(out, start, length);
	out[length] = '\0';
	return PS_OK;
}

/* Loose version check until a PEP 440 module exists: versions start with a
 * digit, optionally after a 'v', and use only [A-Za-z0-9.!+_]. */
static int ps_dist_version_plausible(const char *version)
{
	size_t i;
	char c;

	i = 0;
	if(version[0] == 'v' || version[0] == 'V')
		i = 1;
	if(!ps_ascii_is_digit(version[i]))
		return FALSE;
	for(; version[i] != '\0'; i++)
	{
		c = version[i];
		if(!ps_ascii_is_alnum(c) && c != '.' && c != '!' && c != '+' && c != '_')
			return FALSE;
	}
	return TRUE;
}

static PsStatus ps_dist_parse_wheel(const char *filename, size_t stem, PsDistFile *dist)
{
	size_t starts[PS_DIST_WHEEL_PARTS_MAX];
	size_t lengths[PS_DIST_WHEEL_PARTS_MAX];
	size_t part_count, start, i, tag;
	PsStatus status;

	part_count = 0;
	start = 0;
	for(i = 0; i <= stem; i++)
	{
		if(i == stem || filename[i] == '-')
		{
			if(part_count == PS_DIST_WHEEL_PARTS_MAX)
				return PS_ERR_INVALID;
			starts[part_count] = start;
			lengths[part_count] = i - start;
			part_count++;
			start = i + 1;
		}
	}
	if(part_count != 5 && part_count != 6)
		return PS_ERR_INVALID;

	status = ps_dist_copy_part(dist->name, filename + starts[0], lengths[0]);
	if(status == PS_OK)
		status = ps_dist_copy_part(dist->version, filename + starts[1], lengths[1]);
	tag = 2;
	if(status == PS_OK && part_count == 6)
	{
		/* "Optional build number. Must start with a digit." */
		if(!ps_ascii_is_digit(filename[starts[2]]))
			return PS_ERR_INVALID;
		status = ps_dist_copy_part(dist->build_tag, filename + starts[2], lengths[2]);
		tag = 3;
	}
	if(status == PS_OK)
		status = ps_dist_copy_part(dist->python_tag, filename + starts[tag], lengths[tag]);
	if(status == PS_OK)
		status = ps_dist_copy_part(dist->abi_tag, filename + starts[tag + 1], lengths[tag + 1]);
	if(status == PS_OK)
		status = ps_dist_copy_part(dist->platform_tag, filename + starts[tag + 2], lengths[tag + 2]);
	return status;
}

static PsStatus ps_dist_parse_sdist(const char *filename, size_t stem, PsDistFile *dist)
{
	size_t dash, i;
	PsStatus status;

	/* Canonical sdists have exactly one '-'. Legacy names such as
	 * "Foo-Bar-1.0.tar.gz" are split at the last one. */
	dash = stem;
	for(i = 0; i < stem; i++)
		if(filename[i] == '-')
			dash = i;
	if(dash == stem || dash == 0 || dash + 1 == stem)
		return PS_ERR_INVALID;
	status = ps_dist_copy_part(dist->name, filename, dash);
	if(status == PS_OK)
		status = ps_dist_copy_part(dist->version, filename + dash + 1, stem - dash - 1);
	return status;
}

static PsStatus ps_dist_parse(const char *filename, PsDistFile *dist)
{
	char escaped[PS_DIST_FIELD_MAX];
	size_t length, stem;
	PsStatus status;

	if(!ps_dist_is_safe_filename(filename))
		return PS_ERR_INVALID;
	length = strlen(filename);
	if(ps_str_has_suffix(filename, ".whl"))
	{
		dist->kind = PS_DIST_WHEEL;
		stem = length - 4;
	}else if(ps_str_has_suffix(filename, ".tar.gz"))
	{
		dist->kind = PS_DIST_SDIST;
		stem = length - 7;
	}else if(ps_str_has_suffix(filename, ".zip"))
	{
		dist->kind = PS_DIST_SDIST_ZIP;
		stem = length - 4;
	}else
		return PS_ERR_UNSUPPORTED;

	if(dist->kind == PS_DIST_WHEEL)
		status = ps_dist_parse_wheel(filename, stem, dist);
	else
		status = ps_dist_parse_sdist(filename, stem, dist);
	if(status != PS_OK)
		return status;

	if(!ps_name_is_valid(dist->name) || !ps_dist_version_plausible(dist->version))
		return PS_ERR_INVALID;
	status = ps_name_normalize(dist->name, dist->project, PS_DIST_FIELD_MAX);
	if(status != PS_OK)
		return status;
	status = ps_name_escape_filename(dist->name, escaped, PS_DIST_FIELD_MAX);
	if(status != PS_OK)
		return status;
	dist->canonical = dist->kind != PS_DIST_SDIST_ZIP && strcmp(escaped, dist->name) == 0;
	return PS_OK;
}

PsStatus ps_dist_parse_filename(const char *filename, PsDistFile *dist)
{
	PsStatus status;

	ps_dist_clear(dist);
	status = ps_dist_parse(filename, dist);
	if(status != PS_OK)
		ps_dist_clear(dist);
	return status;
}

const char *ps_dist_kind_name(PsDistKind kind)
{
	switch(kind)
	{
		case PS_DIST_WHEEL :
			return "bdist_wheel";
		case PS_DIST_SDIST :
		case PS_DIST_SDIST_ZIP :
			return "sdist";
		case PS_DIST_UNKNOWN :
			break;
	}
	return "unknown";
}
