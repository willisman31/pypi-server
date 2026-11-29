/*
 * ps_os.c - operating system layer for POSIX systems (Linux, BSD, macOS).
 *
 * _POSIX_C_SOURCE is the documented way to request POSIX declarations when
 * compiling in strict ISO C mode; it is defined here and nowhere else.
 */
#define _POSIX_C_SOURCE 200809L

#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ps_os.h"

#define PS_OS_COPY_CHUNK 16384

/* Distinguishes temporary files created by threads of one process. Not yet
 * thread safe; needs a lock once the server has worker threads. */
static unsigned long ps_os_temp_counter = 0;

static PsStatus ps_os_status_from_errno(int error)
{
	switch(error)
	{
		case ENOENT :
		case ENOTDIR :
			return PS_ERR_NOT_FOUND;
		case EEXIST :
			return PS_ERR_EXISTS;
		case ENOMEM :
			return PS_ERR_NOMEM;
		case ENAMETOOLONG :
			return PS_ERR_TOO_LONG;
	}
	return PS_ERR_IO;
}

PsStatus ps_os_stat(const char *path, PsFileInfo *info)
{
	struct stat st;

	info->is_dir = FALSE;
	info->is_file = FALSE;
	info->size = 0;
	info->mtime = 0;
	if(stat(path, &st) != 0)
		return ps_os_status_from_errno(errno);
	info->is_dir = S_ISDIR(st.st_mode) ? TRUE : FALSE;
	info->is_file = S_ISREG(st.st_mode) ? TRUE : FALSE;
	info->size = st.st_size < 0 ? 0 : (ps_u64)st.st_size;
	info->mtime = (ps_i64)st.st_mtime;
	return PS_OK;
}

PsStatus ps_os_list_dir(const char *path, PsStrList *names)
{
	struct dirent *entry;
	PsStatus status;
	DIR *dir;

	dir = opendir(path);
	if(dir == NULL)
		return ps_os_status_from_errno(errno);
	status = PS_OK;
	for(;;)
	{
		errno = 0;
		entry = readdir(dir);
		if(entry == NULL)
		{
			if(errno != 0)
				status = PS_ERR_IO;
			break;
		}
		if(strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		status = ps_strlist_push(names, entry->d_name);
		if(status != PS_OK)
			break;
	}
	closedir(dir);
	if(status == PS_OK)
		ps_strlist_sort(names);
	return status;
}

PsStatus ps_os_mkdir(const char *path)
{
	PsFileInfo info;

	if(mkdir(path, 0755) == 0)
		return PS_OK;
	if(errno != EEXIST)
		return ps_os_status_from_errno(errno);
	if(ps_os_stat(path, &info) == PS_OK && info.is_dir)
		return PS_OK;
	return PS_ERR_EXISTS;
}

PsStatus ps_os_mkdir_p(const char *path)
{
	char buffer[PS_PATH_MAX];
	PsStatus status;
	size_t i;

	if(path[0] == '\0')
		return PS_ERR_INVALID;
	status = ps_str_copy(buffer, PS_PATH_MAX, path);
	if(status != PS_OK)
		return status;
	for(i = 1; buffer[i] != '\0'; i++)
	{
		if(buffer[i] == '/' && buffer[i - 1] != '/')
		{
			buffer[i] = '\0';
			status = ps_os_mkdir(buffer);
			buffer[i] = '/';
			if(status != PS_OK)
				return status;
		}
	}
	return ps_os_mkdir(buffer);
}

static PsStatus ps_os_write_all(int fd, const void *data, size_t length)
{
	const char *bytes;
	ssize_t written;

	bytes = (const char *)data;
	while(length > 0)
	{
		written = write(fd, bytes, length);
		if(written < 0)
		{
			if(errno == EINTR)
				continue;
			return PS_ERR_IO;
		}
		bytes += written;
		length -= (size_t)written;
	}
	return PS_OK;
}

/* "<dir>/.<name>.tmp.<pid>.<counter>": hidden, so directory scans skip it,
 * and in the same directory as the target, so rename() stays atomic. */
static PsStatus ps_os_temp_name(const char *path, PsBuf *out)
{
	const char *base;

	base = ps_path_basename(path);
	ps_buf_append(out, path, (size_t)(base - path));
	ps_buf_append_char(out, '.');
	ps_buf_append_str(out, base);
	ps_buf_append_str(out, ".tmp.");
	ps_buf_append_u64(out, (ps_u64)getpid());
	ps_buf_append_char(out, '.');
	ps_buf_append_u64(out, (ps_u64)ps_os_temp_counter++);
	return ps_buf_status(out);
}

/* Copies `from` into a new file `to`, which must not exist yet. */
static PsStatus ps_os_copy_to_new(const char *from, const char *to)
{
	char chunk[PS_OS_COPY_CHUNK];
	PsStatus status;
	ssize_t got;
	int in, out;

	in = open(from, O_RDONLY);
	if(in < 0)
		return ps_os_status_from_errno(errno);
	out = open(to, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
	if(out < 0)
	{
		status = ps_os_status_from_errno(errno);
		close(in);
		return status;
	}
	status = PS_OK;
	for(;;)
	{
		got = read(in, chunk, PS_OS_COPY_CHUNK);
		if(got < 0)
		{
			if(errno == EINTR)
				continue;
			status = PS_ERR_IO;
			break;
		}
		if(got == 0)
			break;
		status = ps_os_write_all(out, chunk, (size_t)got);
		if(status != PS_OK)
			break;
	}
	if(status == PS_OK && fsync(out) != 0)
		status = PS_ERR_IO;
	if(close(out) != 0 && status == PS_OK)
		status = PS_ERR_IO;
	close(in);
	if(status != PS_OK)
		unlink(to);
	return status;
}

static PsStatus ps_os_move_across_devices(const char *from, const char *to)
{
	PsStatus status;
	PsBuf temp;

	ps_buf_init(&temp);
	status = ps_os_temp_name(to, &temp);
	if(status == PS_OK)
		status = ps_os_copy_to_new(from, ps_buf_str(&temp));
	if(status == PS_OK)
	{
		if(link(ps_buf_str(&temp), to) != 0)
			status = ps_os_status_from_errno(errno);
		unlink(ps_buf_str(&temp));
		if(status == PS_OK && unlink(from) != 0)
			status = PS_ERR_IO;
	}
	ps_buf_free(&temp);
	return status;
}

PsStatus ps_os_move_noreplace(const char *from, const char *to)
{
	PsFileInfo info;
	int error;

	if(link(from, to) == 0)
	{
		if(unlink(from) != 0)
			return PS_ERR_IO;
		return PS_OK;
	}
	error = errno;
	if(error == EEXIST)
		return PS_ERR_EXISTS;
	if(error == EXDEV)
		return ps_os_move_across_devices(from, to);
	if(error == EPERM)
	{
		/* No hard links here (some file systems, or Linux with
		 * fs.protected_hardlinks and a file we do not own). Fall back to
		 * check-then-rename, which can race with a concurrent writer of
		 * the same name. */
		if(ps_os_stat(to, &info) == PS_OK)
			return PS_ERR_EXISTS;
		if(rename(from, to) != 0)
			return ps_os_status_from_errno(errno);
		return PS_OK;
	}
	return ps_os_status_from_errno(error);
}

PsStatus ps_os_write_atomic(const char *path, const void *data, size_t length)
{
	PsStatus status;
	PsBuf temp;
	int fd;

	ps_buf_init(&temp);
	status = ps_os_temp_name(path, &temp);
	if(status != PS_OK)
	{
		ps_buf_free(&temp);
		return status;
	}
	fd = open(ps_buf_str(&temp), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
	if(fd < 0)
	{
		status = ps_os_status_from_errno(errno);
		ps_buf_free(&temp);
		return status;
	}
	status = ps_os_write_all(fd, data, length);
	if(status == PS_OK && fsync(fd) != 0)
		status = PS_ERR_IO;
	if(close(fd) != 0 && status == PS_OK)
		status = PS_ERR_IO;
	if(status == PS_OK && rename(ps_buf_str(&temp), path) != 0)
		status = ps_os_status_from_errno(errno);
	if(status != PS_OK)
		unlink(ps_buf_str(&temp));
	ps_buf_free(&temp);
	return status;
}

PsStatus ps_os_read_file(const char *path, PsBuf *out, size_t max_size)
{
	char chunk[PS_OS_COPY_CHUNK];
	size_t got, total;
	PsStatus status;
	FILE *file;

	file = fopen(path, "rb");
	if(file == NULL)
		return ps_os_status_from_errno(errno);
	status = PS_OK;
	total = 0;
	for(;;)
	{
		got = fread(chunk, 1, PS_OS_COPY_CHUNK, file);
		if(got > max_size - total)
		{
			status = PS_ERR_TOO_LONG;
			break;
		}
		total += got;
		ps_buf_append(out, chunk, got);
		if(got < PS_OS_COPY_CHUNK)
			break;
	}
	if(status == PS_OK && ferror(file))
		status = PS_ERR_IO;
	fclose(file);
	if(status == PS_OK)
		status = ps_buf_status(out);
	return status;
}

PsStatus ps_os_remove(const char *path)
{
	if(unlink(path) != 0)
		return ps_os_status_from_errno(errno);
	return PS_OK;
}

ps_i64 ps_os_time(void)
{
	return (ps_i64)time(NULL);
}
