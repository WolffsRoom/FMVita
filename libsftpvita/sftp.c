/* SFTP version 3 requests, served with Vita IO calls. */
#include "internal.h"
#include "path.h"
#include "path_key.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

#define READ_MAX (64 * 1024)
#define NAMES_PER_REPLY 32
#define KEY_MAX 2049
#define EXT_RENAME "posix-rename@openssh.com"
#define REPORT_EVERY_US 5000000

typedef struct {
	int used;
	int is_dir;
	SceUID fd;         /* -1 for the device list */
	int next_device;
	int write;
	int append;
	int failed;        /* a write failed; close must not report success */
	/* Transfer statistics for the log. */
	uint64_t bytes, opened_us;
	uint64_t mark_us, mark_bytes, mark_io_us; /* since the last progress line */
	uint64_t io_us, longest_io_us;
	char path[SFTPVITA_PATH_MAX];
} handle_t;

typedef struct {
	sftp_session sftp;
	handle_t handles[SFTPVITA_MAX_HANDLES];
	unsigned char buffer[READ_MAX];
} client_t;

/* One writer per file, across all clients. */
static SceUID writers_mtx = -1;
static char writer_keys[SFTPVITA_MAX_CLIENTS * SFTPVITA_MAX_HANDLES][KEY_MAX];

int sftpvita_writers_init(void)
{
	memset(writer_keys, 0, sizeof(writer_keys));
	writers_mtx = sceKernelCreateMutex("sftpvita_writers", 0, 0, NULL);
	return writers_mtx < 0 ? -1 : 0;
}

void sftpvita_writers_fini(void)
{
	if (writers_mtx >= 0)
		sceKernelDeleteMutex(writers_mtx);
	writers_mtx = -1;
}

/* Returns a slot, or -1 if the file already has a writer. */
static int writer_acquire(const char *vita)
{
	char key[KEY_MAX];
	int i, slot = -1;

	if (ftpvita_path_key(vita, key, sizeof(key)) < 0)
		return -1;
	sceKernelLockMutex(writers_mtx, 1, NULL);
	for (i = 0; i < SFTPVITA_MAX_CLIENTS * SFTPVITA_MAX_HANDLES; i++) {
		if (!writer_keys[i][0]) {
			if (slot < 0)
				slot = i;
		} else if (strcmp(writer_keys[i], key) == 0) {
			slot = -1;
			break;
		}
	}
	if (slot >= 0)
		strcpy(writer_keys[slot], key);
	sceKernelUnlockMutex(writers_mtx, 1);
	return slot;
}

static void writer_release(const char *vita)
{
	char key[KEY_MAX];
	int i;

	if (ftpvita_path_key(vita, key, sizeof(key)) < 0)
		return;
	sceKernelLockMutex(writers_mtx, 1, NULL);
	for (i = 0; i < SFTPVITA_MAX_CLIENTS * SFTPVITA_MAX_HANDLES; i++)
		if (strcmp(writer_keys[i], key) == 0)
			writer_keys[i][0] = '\0';
	sceKernelUnlockMutex(writers_mtx, 1);
}

static void event(sftpvita_event_t ev, const char *path)
{
	const char *slash;

	if (!sftpvita_cfg.on_event)
		return;
	slash = strrchr(path, '/');
	sftpvita_cfg.on_event(ev, slash ? slash + 1 : path);
}

static unsigned long long kib_per_s(uint64_t bytes, uint64_t us)
{
	return us ? bytes * 1000000 / 1024 / us : 0;
}

/*
 * Counts one read or write and now and then logs the speed. "card" is the share
 * of the time spent in sceIo; the rest is network, encryption and the client.
 */
static void account(handle_t *h, size_t bytes, uint64_t io_start)
{
	uint64_t now = sceKernelGetProcessTimeWide(), io = now - io_start;

	h->bytes += bytes;
	h->io_us += io;
	if (io > h->longest_io_us)
		h->longest_io_us = io;
	if (now - h->mark_us < REPORT_EVERY_US)
		return;
	sftpvita_log("SFTP %s %s: %llu KiB done, %llu KiB/s, card %llu%%, longest card call %llu ms",
		h->write ? "receiving" : "sending", h->path,
		(unsigned long long)(h->bytes / 1024),
		kib_per_s(h->bytes - h->mark_bytes, now - h->mark_us),
		(unsigned long long)((h->io_us - h->mark_io_us) * 100 / (now - h->mark_us)),
		(unsigned long long)(h->longest_io_us / 1000));
	h->mark_us = now;
	h->mark_bytes = h->bytes;
	h->mark_io_us = h->io_us;
	h->longest_io_us = 0;
}

/* What a canonical path points at. */
enum target { T_ROOT, T_DEVICE, T_ENTRY, T_NONE };

/* Fills vita with the sceIo name for T_DEVICE ("ux0:") and T_ENTRY ("ux0:a/b"). */
static enum target resolve(const char *client_path, char *canon, char *vita)
{
	const char *p;
	size_t n;
	int i;

	canon[0] = '\0';
	if (!client_path || sftpvita_path_normalize(client_path, canon, SFTPVITA_PATH_MAX) < 0)
		return T_NONE;
	if (strcmp(canon, "/") == 0)
		return T_ROOT;

	p = canon + 1;
	n = strcspn(p, "/");
	for (i = 0; i < sftpvita_cfg.n_devices; i++) {
		if (strlen(sftpvita_devices[i]) == n && memcmp(p, sftpvita_devices[i], n) == 0) {
			if (!p[n]) {
				strcpy(vita, sftpvita_devices[i]);
				return T_DEVICE;
			}
			snprintf(vita, SFTPVITA_PATH_MAX, "%s%s", sftpvita_devices[i], p + n + 1);
			return T_ENTRY;
		}
	}
	return T_NONE;
}

/* Days since 1970-01-01 of a proleptic Gregorian date. */
static long long days_from_civil(int y, int m, int d)
{
	y -= m <= 2;
	long long era = (y >= 0 ? y : y - 399) / 400;
	int yoe = (int)(y - era * 400);
	int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

static uint32_t unix_time(const SceDateTime *t)
{
	long long s;

	if (t->year < 1970 || t->month < 1 || t->month > 12)
		return 0;
	s = days_from_civil(t->year, t->month, t->day) * 86400 +
		t->hour * 3600 + t->minute * 60 + t->second;
	return s < 0 || s > UINT32_MAX ? 0 : (uint32_t)s;
}

static void fill_attr(struct sftp_attributes_struct *a, int dir, uint64_t size, const SceDateTime *mtime)
{
	memset(a, 0, sizeof(*a));
	a->flags = SSH_FILEXFER_ATTR_SIZE | SSH_FILEXFER_ATTR_PERMISSIONS |
		SSH_FILEXFER_ATTR_UIDGID | SSH_FILEXFER_ATTR_ACMODTIME;
	a->permissions = dir ? 040755 : 0100644;
	a->size = size;
	if (mtime)
		a->atime = a->mtime = unix_time(mtime);
}

static int attr_of(enum target t, const char *vita, struct sftp_attributes_struct *a)
{
	SceIoStat st;

	if (t == T_NONE)
		return -1;
	/* Devices cannot always be stat'ed, but they are always directories. */
	if (t == T_ROOT || t == T_DEVICE) {
		fill_attr(a, 1, 0, NULL);
		return 0;
	}
	memset(&st, 0, sizeof(st));
	if (sceIoGetstat(vita, &st) < 0)
		return -1;
	fill_attr(a, SCE_S_ISDIR(st.st_mode), st.st_size, &st.st_mtime);
	return 0;
}

static handle_t *handle_new(client_t *c)
{
	int i;

	for (i = 0; i < SFTPVITA_MAX_HANDLES; i++) {
		if (!c->handles[i].used) {
			memset(&c->handles[i], 0, sizeof(c->handles[i]));
			c->handles[i].used = 1;
			c->handles[i].fd = -1;
			return &c->handles[i];
		}
	}
	return NULL;
}

/* Returns 0 if everything, including the final close, succeeded. */
static int handle_close(handle_t *h)
{
	int res = 0;

	if (h->fd >= 0) {
		if (h->is_dir)
			sceIoDclose(h->fd);
		else
			res = sceIoClose(h->fd);
	}
	if (h->used && !h->is_dir && h->opened_us) {
		uint64_t us = sceKernelGetProcessTimeWide() - h->opened_us;
		sftpvita_log("SFTP closed %s: %llu bytes in %llu ms, %llu KiB/s, card %llu%%%s",
			h->path, (unsigned long long)h->bytes, (unsigned long long)(us / 1000),
			kib_per_s(h->bytes, us), (unsigned long long)(us ? h->io_us * 100 / us : 0),
			res < 0 || h->failed ? ", WITH ERRORS" : "");
	}
	if (h->write) {
		char canon[SFTPVITA_PATH_MAX], vita[SFTPVITA_PATH_MAX];
		if (resolve(h->path, canon, vita) == T_ENTRY)
			writer_release(vita);
		if (res < 0 || h->failed)
			res = -1;
	}
	h->used = 0;
	return res < 0 ? -1 : 0;
}

static int reply_handle(client_t *c, sftp_client_message msg, handle_t *h)
{
	ssh_string id = sftp_handle_alloc(c->sftp, h);
	int rc;

	if (!id) {
		handle_close(h);
		return sftp_reply_status(msg, SSH_FX_FAILURE, "Too many open handles");
	}
	rc = sftp_reply_handle(msg, id);
	ssh_string_free(id);
	return rc;
}

static int ok(sftp_client_message msg)
{
	return sftp_reply_status(msg, SSH_FX_OK, "Success");
}

static int fail(sftp_client_message msg, const char *why)
{
	sftpvita_log("SFTP request %d on %s failed: %s", msg->type,
		msg->filename ? msg->filename : "a handle", why);
	return sftp_reply_status(msg, SSH_FX_FAILURE, why);
}

static int no_such_file(sftp_client_message msg)
{
	return sftp_reply_status(msg, SSH_FX_NO_SUCH_FILE, "No such file");
}

static int do_open(client_t *c, sftp_client_message msg)
{
	char canon[SFTPVITA_PATH_MAX], vita[SFTPVITA_PATH_MAX];
	uint32_t flags = sftp_client_message_get_flags(msg);
	int write = (flags & (SSH_FXF_WRITE | SSH_FXF_APPEND | SSH_FXF_CREAT | SSH_FXF_TRUNC)) != 0;
	enum target t = resolve(msg->filename, canon, vita);
	SceIoStat st;
	int sce = 0, exists;
	handle_t *h;

	if (t != T_ENTRY)
		return t == T_NONE ? no_such_file(msg) : fail(msg, "Is a directory");

	memset(&st, 0, sizeof(st));
	exists = sceIoGetstat(vita, &st) >= 0;
	if (exists && SCE_S_ISDIR(st.st_mode))
		return fail(msg, "Is a directory");
	if (!exists && !(flags & SSH_FXF_CREAT))
		return no_such_file(msg);
	if (exists && (flags & SSH_FXF_CREAT) && (flags & SSH_FXF_EXCL))
		return fail(msg, "File exists");

	h = handle_new(c);
	if (!h)
		return fail(msg, "Too many open handles");
	strcpy(h->path, canon);

	if (write) {
		if (writer_acquire(vita) < 0) {
			h->used = 0;
			return fail(msg, "File is being written by another client");
		}
		h->write = 1;
		h->append = (flags & SSH_FXF_APPEND) != 0;
		sce = (flags & SSH_FXF_READ) ? SCE_O_RDWR : SCE_O_WRONLY;
		if (flags & SSH_FXF_CREAT) sce |= SCE_O_CREAT;
		if (flags & SSH_FXF_TRUNC) sce |= SCE_O_TRUNC;
		if (h->append) sce |= SCE_O_APPEND;
	} else {
		sce = SCE_O_RDONLY;
	}

	h->fd = sceIoOpen(vita, sce, 0777);
	if (h->fd < 0) {
		sftpvita_log("SFTP sceIoOpen %s: 0x%08X", canon, (unsigned int)h->fd);
		handle_close(h);
		return fail(msg, "Could not open file");
	}
	h->opened_us = h->mark_us = sceKernelGetProcessTimeWide();
	sftpvita_log("SFTP opened %s for %s", canon, write ? "writing" : "reading");
	event(write ? SFTPVITA_EV_RECEIVING : SFTPVITA_EV_SENDING, canon);
	return reply_handle(c, msg, h);
}

static int do_read(client_t *c, sftp_client_message msg, handle_t *h)
{
	uint32_t want = msg->len < READ_MAX ? msg->len : READ_MAX;
	int n;

	if (!h || h->is_dir)
		return fail(msg, "Invalid handle");
	uint64_t start = sceKernelGetProcessTimeWide();
	if (sceIoLseek(h->fd, msg->offset, SCE_SEEK_SET) < 0)
		return fail(msg, "Seek failed");
	n = sceIoRead(h->fd, c->buffer, want);
	if (n < 0) {
		sftpvita_log("SFTP sceIoRead %s: 0x%08X", h->path, (unsigned int)n);
		return fail(msg, "Read failed");
	}
	account(h, n, start);
	if (n == 0 && want > 0)
		return sftp_reply_status(msg, SSH_FX_EOF, "End of file");
	return sftp_reply_data(msg, c->buffer, n);
}

static int do_write(sftp_client_message msg, handle_t *h)
{
	const unsigned char *data;
	size_t left;

	if (!h || h->is_dir || !h->write || !msg->data)
		return fail(msg, "Invalid handle");
	data = ssh_string_data(msg->data);
	left = ssh_string_len(msg->data);

	uint64_t start = sceKernelGetProcessTimeWide();
	size_t total = left;
	if (!h->append && sceIoLseek(h->fd, msg->offset, SCE_SEEK_SET) < 0) {
		h->failed = 1;
		return fail(msg, "Seek failed");
	}
	while (left > 0) {
		int n = sceIoWrite(h->fd, data, left);
		/* No progress means the device is full. */
		if (n <= 0) {
			h->failed = 1;
			sftpvita_log("SFTP sceIoWrite %s: 0x%08X", h->path, (unsigned int)n);
			return fail(msg, "Write failed (is the device full?)");
		}
		data += n;
		left -= n;
	}
	account(h, total, start);
	return ok(msg);
}

static int do_opendir(client_t *c, sftp_client_message msg)
{
	char canon[SFTPVITA_PATH_MAX], vita[SFTPVITA_PATH_MAX];
	enum target t = resolve(msg->filename, canon, vita);
	handle_t *h;

	if (t == T_NONE)
		return no_such_file(msg);
	h = handle_new(c);
	if (!h)
		return fail(msg, "Too many open handles");
	h->is_dir = 1;
	strcpy(h->path, canon);
	if (t != T_ROOT) {
		h->fd = sceIoDopen(vita);
		if (h->fd < 0) {
			h->used = 0;
			return no_such_file(msg);
		}
	}
	event(SFTPVITA_EV_LISTING, canon);
	return reply_handle(c, msg, h);
}

static void add_name(sftp_client_message msg, const char *name, struct sftp_attributes_struct *a)
{
	char longname[512];

	snprintf(longname, sizeof(longname), "%s 1 vita vita %12llu Jan  1  1970 %s",
		(a->permissions & 040000) ? "drwxr-xr-x" : "-rw-r--r--",
		(unsigned long long)a->size, name);
	sftp_reply_names_add(msg, name, longname, a);
}

static int do_readdir(sftp_client_message msg, handle_t *h)
{
	struct sftp_attributes_struct a;
	int count = 0;

	if (!h || !h->is_dir)
		return fail(msg, "Invalid handle");

	while (count < NAMES_PER_REPLY) {
		if (h->fd < 0) {
			if (h->next_device >= sftpvita_cfg.n_devices)
				break;
			fill_attr(&a, 1, 0, NULL);
			add_name(msg, sftpvita_devices[h->next_device++], &a);
		} else {
			SceIoDirent d;
			int res;

			memset(&d, 0, sizeof(d));
			res = sceIoDread(h->fd, &d);
			if (res < 0)
				return fail(msg, "Could not read directory");
			if (res == 0)
				break;
			fill_attr(&a, SCE_S_ISDIR(d.d_stat.st_mode), d.d_stat.st_size, &d.d_stat.st_mtime);
			add_name(msg, d.d_name, &a);
		}
		count++;
	}

	if (count == 0)
		return sftp_reply_status(msg, SSH_FX_EOF, "End of directory");
	return sftp_reply_names(msg);
}

static int do_rename(sftp_client_message msg, const char *from, const char *to, int replace)
{
	char c1[SFTPVITA_PATH_MAX], v1[SFTPVITA_PATH_MAX];
	char c2[SFTPVITA_PATH_MAX], v2[SFTPVITA_PATH_MAX];
	enum target t1 = resolve(from, c1, v1), t2 = resolve(to, c2, v2);
	SceIoStat st;

	if (t1 != T_ENTRY || t2 != T_ENTRY)
		return t1 == T_NONE ? no_such_file(msg) : fail(msg, "Cannot rename that");
	memset(&st, 0, sizeof(st));
	if (sceIoGetstat(v1, &st) < 0)
		return no_such_file(msg);
	if (sceIoGetstat(v2, &st) >= 0) {
		if (!replace || SCE_S_ISDIR(st.st_mode) || strcmp(c1, c2) == 0)
			return fail(msg, "Target exists");
		if (sceIoRemove(v2) < 0)
			return fail(msg, "Could not replace target");
	}
	if (sceIoRename(v1, v2) < 0)
		return fail(msg, "Rename failed");
	sftpvita_log("SFTP renamed %s to %s", c1, c2);
	event(SFTPVITA_EV_RENAMING, c2);
	return ok(msg);
}

static int dispatch(client_t *c, sftp_client_message msg)
{
	char canon[SFTPVITA_PATH_MAX], vita[SFTPVITA_PATH_MAX];
	struct sftp_attributes_struct a;
	handle_t *h = msg->handle ? sftp_handle(c->sftp, msg->handle) : NULL;
	int type = sftp_client_message_get_type(msg);
	enum target t;

	switch (type) {
	case SSH_FXP_REALPATH:
		t = resolve(msg->filename, canon, vita);
		if (t == T_NONE && !canon[0])
			return no_such_file(msg);
		fill_attr(&a, 1, 0, NULL);
		return sftp_reply_name(msg, canon, &a);
	case SSH_FXP_STAT:
	case SSH_FXP_LSTAT:
		t = resolve(msg->filename, canon, vita);
		return attr_of(t, vita, &a) < 0 ? no_such_file(msg) : sftp_reply_attr(msg, &a);
	case SSH_FXP_FSTAT:
		if (!h)
			return fail(msg, "Invalid handle");
		t = resolve(h->path, canon, vita);
		return attr_of(t, vita, &a) < 0 ? no_such_file(msg) : sftp_reply_attr(msg, &a);
	case SSH_FXP_OPEN:
		return do_open(c, msg);
	case SSH_FXP_READ:
		return do_read(c, msg, h);
	case SSH_FXP_WRITE:
		return do_write(msg, h);
	case SSH_FXP_OPENDIR:
		return do_opendir(c, msg);
	case SSH_FXP_READDIR:
		return do_readdir(msg, h);
	case SSH_FXP_CLOSE:
		if (!h)
			return fail(msg, "Invalid handle");
		sftp_handle_remove(c->sftp, h);
		return handle_close(h) < 0 ? fail(msg, "File was not written completely") : ok(msg);
	case SSH_FXP_REMOVE:
		if (resolve(msg->filename, canon, vita) != T_ENTRY || sceIoRemove(vita) < 0)
			return fail(msg, "Could not delete");
		sftpvita_log("SFTP deleted %s", canon);
		event(SFTPVITA_EV_DELETING, canon);
		return ok(msg);
	case SSH_FXP_MKDIR:
		if (resolve(msg->filename, canon, vita) != T_ENTRY || sceIoMkdir(vita, 0777) < 0)
			return fail(msg, "Could not create folder");
		sftpvita_log("SFTP created folder %s", canon);
		event(SFTPVITA_EV_CREATING_FOLDER, canon);
		return ok(msg);
	case SSH_FXP_RMDIR:
		if (resolve(msg->filename, canon, vita) != T_ENTRY || sceIoRmdir(vita) < 0)
			return fail(msg, "Could not remove folder");
		sftpvita_log("SFTP removed folder %s", canon);
		event(SFTPVITA_EV_REMOVING_FOLDER, canon);
		return ok(msg);
	case SSH_FXP_RENAME:
		return do_rename(msg, msg->filename, sftp_client_message_get_data(msg), 0);
	case SSH_FXP_EXTENDED:
		if (msg->submessage && strcmp(msg->submessage, EXT_RENAME) == 0)
			return do_rename(msg, msg->filename, sftp_client_message_get_data(msg), 1);
		break;
	case SSH_FXP_SETSTAT:
	case SSH_FXP_FSETSTAT:
		/* Times and permissions cannot be set. Clients send them after every
		 * upload, so accept those, but never pretend to have resized a file. */
		if (msg->attr && (msg->attr->flags & SSH_FILEXFER_ATTR_SIZE))
			break;
		return ok(msg);
	}
	return sftp_reply_status(msg, SSH_FX_OP_UNSUPPORTED, "Not supported");
}

void sftpvita_serve(ssh_session session, ssh_channel channel)
{
	client_t *c = calloc(1, sizeof(*c));
	int i;

	if (!c)
		return;
	c->sftp = sftp_server_new(session, channel);
	if (c->sftp && sftp_server_init(c->sftp) == 0) {
		while (!sftpvita_stopping) {
			sftp_client_message msg;
			/* Wake up regularly so that stopping the server is not held
			 * up by an idle client. */
			int n = ssh_channel_poll_timeout(channel, 200, 0);

			if (n == 0 && !ssh_channel_is_eof(channel) && ssh_is_connected(session))
				continue;
			if (n <= 0)
				break;
			msg = sftp_get_client_message(c->sftp);
			if (!msg)
				break;
			dispatch(c, msg);
			sftp_client_message_free(msg);
		}
	}
	for (i = 0; i < SFTPVITA_MAX_HANDLES; i++)
		if (c->handles[i].used)
			handle_close(&c->handles[i]);
	/* Not sftp_free(): that also frees the channel, which the caller still
	 * closes. It crashed the app. */
	if (c->sftp)
		sftp_server_free(c->sftp);
	free(c);
}
