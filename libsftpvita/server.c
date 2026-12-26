/* Listener, host key, password login and one thread per client. */
#include "internal.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <libssh/callbacks.h>

#include <psp2/io/fcntl.h>

#define THREAD_STACK (512 * 1024)
#define THREAD_PRIORITY 0x10000100
#define LOGIN_TIMEOUT_SECONDS 60
#define MAX_PASSWORD_TRIES 3
/* The client's order decides, so ciphers that are slower on the Vita are left
 * out altogether. aes128-gcm was the fastest on hardware; aes128-ctr is for
 * clients without GCM. */
#define CIPHERS "aes128-gcm@openssh.com,aes128-ctr"

sftpvita_config_t sftpvita_cfg;
char sftpvita_devices[SFTPVITA_MAX_DEVICES][16];
volatile int sftpvita_stopping;

typedef struct {
	SceUID thread;       /* 0 when the slot was never used */
	volatile int done;
	ssh_session session;
} slot_t;

typedef struct {
	ssh_session session;
	ssh_channel channel;
	int authenticated;
	int tries;
	int sftp;
	struct ssh_channel_callbacks_struct channel_cb;
} login_t;

static slot_t slots[SFTPVITA_MAX_CLIENTS];
static ssh_bind bind_;
static SceUID listener = -1;
static char password[SFTPVITA_PASSWORD_LEN + 1];
static int running;
static char start_error[160];

/* Records the failing step with whatever libssh and libc know about it. */
static void set_error(const char *step, const char *detail)
{
	int err = errno;

	snprintf(start_error, sizeof(start_error), "%s (errno %d%s%s)", step, err,
		detail && *detail ? ", " : "", detail ? detail : "");
}

static void set_sce_error(const char *step, int code)
{
	snprintf(start_error, sizeof(start_error), "%s (0x%08X)", step, (unsigned int)code);
}

const char *sftpvita_error(void)
{
	return start_error;
}

void sftpvita_log(const char *format, ...)
{
	char line[SFTPVITA_PATH_MAX + 256];
	va_list args;

	if (!sftpvita_cfg.log)
		return;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	sftpvita_cfg.log(line);
}

static int password_matches(const char *given)
{
	size_t i, n = strlen(given);
	unsigned char diff = n != SFTPVITA_PASSWORD_LEN;

	/* Constant time, so the reply time says nothing about the password. */
	for (i = 0; i < SFTPVITA_PASSWORD_LEN; i++)
		diff |= (unsigned char)password[i] ^ (unsigned char)(i < n ? given[i] : 0);
	return diff == 0;
}

static int on_password(ssh_session session, const char *user, const char *pass, void *userdata)
{
	login_t *l = userdata;
	(void)session;
	(void)user; /* any user name */

	if (l->tries < MAX_PASSWORD_TRIES && password_matches(pass)) {
		l->authenticated = 1;
		return SSH_AUTH_SUCCESS;
	}
	l->tries++;
	sftpvita_log("SFTP login refused: wrong password (try %d)", l->tries);
	sceKernelDelayThread(1000000);
	return SSH_AUTH_DENIED;
}

static int on_subsystem(ssh_session session, ssh_channel channel, const char *name, void *userdata)
{
	login_t *l = userdata;
	(void)session;
	(void)channel;

	if (strcmp(name, "sftp") != 0)
		return 1;
	l->sftp = 1;
	return 0;
}

static ssh_channel on_channel(ssh_session session, void *userdata)
{
	login_t *l = userdata;

	if (!l->authenticated || l->channel)
		return NULL;
	l->channel = ssh_channel_new(session);
	if (!l->channel)
		return NULL;
	memset(&l->channel_cb, 0, sizeof(l->channel_cb));
	l->channel_cb.userdata = l;
	l->channel_cb.channel_subsystem_request_function = on_subsystem;
	ssh_callbacks_init(&l->channel_cb);
	ssh_set_channel_callbacks(l->channel, &l->channel_cb);
	return l->channel;
}

static void handle_client(ssh_session session)
{
	struct ssh_server_callbacks_struct cb;
	login_t login;
	ssh_event event = NULL;
	long timeout = LOGIN_TIMEOUT_SECONDS;
	int waited;

	memset(&login, 0, sizeof(login));
	login.session = session;
	memset(&cb, 0, sizeof(cb));
	cb.userdata = &login;
	cb.auth_password_function = on_password;
	cb.channel_open_request_session_function = on_channel;
	ssh_callbacks_init(&cb);
	ssh_set_server_callbacks(session, &cb);
	ssh_set_auth_methods(session, SSH_AUTH_METHOD_PASSWORD);
	ssh_options_set(session, SSH_OPTIONS_TIMEOUT, &timeout);

	if (ssh_handle_key_exchange(session) != SSH_OK) {
		sftpvita_log("SFTP %p: key exchange failed: %s", (void *)session, ssh_get_error(session));
		return;
	}
	event = ssh_event_new();
	if (!event)
		return;
	if (ssh_event_add_session(event, session) == SSH_OK) {
		for (waited = 0; !login.sftp && !sftpvita_stopping && login.tries < MAX_PASSWORD_TRIES &&
				waited < LOGIN_TIMEOUT_SECONDS * 10; waited++) {
			if (ssh_event_dopoll(event, 100) == SSH_ERROR)
				break;
		}
		ssh_event_remove_session(event, session);
	}
	ssh_event_free(event);

	if (login.sftp && !sftpvita_stopping) {
		if (sftpvita_cfg.on_event)
			sftpvita_cfg.on_event(SFTPVITA_EV_CONNECTED, "");
		sftpvita_log("SFTP %p: logged in, cipher %s, session started", (void *)session,
			ssh_get_cipher_in(session));
		sftpvita_serve(session, login.channel);
		sftpvita_log("SFTP %p: session ended (%s)", (void *)session,
			sftpvita_stopping ? "server stopping" :
			ssh_is_connected(session) ? "client closed it" : ssh_get_error(session));
	}
	if (login.channel) {
		ssh_channel_send_eof(login.channel);
		ssh_channel_close(login.channel);
	}
}

static int client_thread(SceSize args, void *argp)
{
	slot_t *slot = *(slot_t **)argp;
	(void)args;

	handle_client(slot->session);
	/* The session is freed by whoever reaps the slot, after the thread ended. */
	ssh_disconnect(slot->session);
	slot->done = 1;
	return sceKernelExitDeleteThread(0);
}

static void reap(slot_t *slot)
{
	if (!slot->thread)
		return;
	sceKernelWaitThreadEnd(slot->thread, NULL, NULL);
	ssh_free(slot->session);
	memset(slot, 0, sizeof(*slot));
}

static void accept_client(void)
{
	ssh_session session;
	slot_t *slot = NULL, *arg;
	int fd, i;

	fd = accept(ssh_bind_get_fd(bind_), NULL, NULL);
	if (fd < 0)
		return;
	for (i = 0; i < SFTPVITA_MAX_CLIENTS; i++) {
		if (slots[i].done)
			reap(&slots[i]);
		if (!slots[i].thread && !slot)
			slot = &slots[i];
	}
	session = slot ? ssh_new() : NULL;
	if (!session || ssh_bind_accept_fd(bind_, session, fd) != SSH_OK) {
		if (session)
			ssh_free(session);
		close(fd);
		return;
	}
	slot->session = session; /* owns fd from here on */
	sftpvita_log("SFTP %p: client connected", (void *)session);
	slot->done = 0;
	slot->thread = sceKernelCreateThread("sftpvita_client", client_thread,
		THREAD_PRIORITY, THREAD_STACK, 0, 0, NULL);
	arg = slot;
	if (slot->thread < 0 || sceKernelStartThread(slot->thread, sizeof(arg), &arg) < 0) {
		ssh_free(session);
		memset(slot, 0, sizeof(*slot));
	}
}

static int listener_thread(SceSize args, void *argp)
{
	int fd = ssh_bind_get_fd(bind_);
	(void)args;
	(void)argp;

	while (!sftpvita_stopping) {
		struct timeval tv = {0, 200000};
		fd_set set;
		int n;

		FD_ZERO(&set);
		FD_SET(fd, &set);
		n = select(fd + 1, &set, NULL, NULL, &tv);
		if (n > 0)
			accept_client();
		else if (n < 0)
			sceKernelDelayThread(200000);
	}
	return sceKernelExitDeleteThread(0);
}

/* Reads the saved password, or makes and saves a new one. */
static int load_password(const char *path)
{
	/* No characters that are easily mistaken for each other. */
	static const char alphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
	const int n_alphabet = sizeof(alphabet) - 1;
	unsigned char r;
	SceUID fd;
	int i = 0;

	fd = sceIoOpen(path, SCE_O_RDONLY, 0);
	if (fd >= 0) {
		int n = sceIoRead(fd, password, SFTPVITA_PASSWORD_LEN);
		sceIoClose(fd);
		if (n == SFTPVITA_PASSWORD_LEN && strspn(password, alphabet) >= SFTPVITA_PASSWORD_LEN) {
			password[SFTPVITA_PASSWORD_LEN] = '\0';
			return 0;
		}
	}

	while (i < SFTPVITA_PASSWORD_LEN) {
		if (ssh_get_random(&r, 1, 1) != 1) {
			set_error("password: no random bytes", NULL);
			return -1;
		}
		if (r < 256 - 256 % n_alphabet) /* no modulo bias */
			password[i++] = alphabet[r % n_alphabet];
	}
	password[i] = '\0';

	/* 0777 as elsewhere in the app: these are not Unix permission bits. */
	fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	if (fd < 0) {
		set_sce_error("password: cannot create file", fd);
		return -1;
	}
	i = sceIoWrite(fd, password, SFTPVITA_PASSWORD_LEN);
	sceIoClose(fd);
	if (i != SFTPVITA_PASSWORD_LEN) {
		set_sce_error("password: cannot write file", i);
		return -1;
	}
	return 0;
}

/* libssh reads and writes the key file itself, so the path is its libc path. */
static ssh_key load_hostkey(const char *path)
{
	ssh_key key = NULL;

	if (ssh_pki_import_privkey_file(path, NULL, NULL, NULL, &key) == SSH_OK)
		return key;
	if (ssh_pki_generate(SSH_KEYTYPE_ED25519, 0, &key) != SSH_OK)
		return NULL;
	if (ssh_pki_export_privkey_file(key, NULL, NULL, NULL, path) != SSH_OK) {
		ssh_key_free(key);
		return NULL;
	}
	return key;
}

static int fingerprint(ssh_key key, char *out, size_t size)
{
	unsigned char *hash = NULL;
	size_t len = 0;
	char *text;

	if (ssh_get_publickey_hash(key, SSH_PUBLICKEY_HASH_SHA256, &hash, &len) != 0)
		return -1;
	text = ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256, hash, len);
	ssh_clean_pubkey_hash(&hash);
	if (!text)
		return -1;
	snprintf(out, size, "%s", text);
	ssh_string_free_char(text);
	return 0;
}

int sftpvita_start(const sftpvita_config_t *config, sftpvita_info_t *info)
{
	ssh_key key = NULL;
	bool no_config = false;
	int port = config->port;
	int i;

	if (running || config->n_devices > SFTPVITA_MAX_DEVICES) {
		set_error("already running or too many devices", NULL);
		return -1;
	}
	sftpvita_cfg = *config;
	for (i = 0; i < config->n_devices; i++)
		snprintf(sftpvita_devices[i], sizeof(sftpvita_devices[i]), "%s", config->devices[i]);
	sftpvita_stopping = 0;
	memset(slots, 0, sizeof(slots));

	errno = 0;
	if (ssh_init() != SSH_OK) {
		set_error("ssh_init", NULL);
		return -1;
	}
	if (load_password(config->password_path) < 0)
		goto fail_init;
	key = load_hostkey(config->hostkey_path);
	if (!key) {
		set_error("host key", NULL);
		goto fail_init;
	}
	if (fingerprint(key, info->fingerprint, sizeof(info->fingerprint)) < 0) {
		set_error("fingerprint", NULL);
		goto fail_init;
	}
	bind_ = ssh_bind_new();
	if (!bind_) {
		set_error("ssh_bind_new", NULL);
		goto fail_init;
	}
	ssh_bind_options_set(bind_, SSH_BIND_OPTIONS_PROCESS_CONFIG, &no_config);
	ssh_bind_options_set(bind_, SSH_BIND_OPTIONS_BINDPORT, &port);
	ssh_bind_options_set(bind_, SSH_BIND_OPTIONS_CIPHERS_C_S, CIPHERS);
	ssh_bind_options_set(bind_, SSH_BIND_OPTIONS_CIPHERS_S_C, CIPHERS);
	/* The bind owns the key from here on. */
	if (ssh_bind_options_set(bind_, SSH_BIND_OPTIONS_IMPORT_KEY, key) != SSH_OK) {
		set_error("import key", ssh_get_error(bind_));
		goto fail_bind;
	}
	key = NULL;
	if (ssh_bind_listen(bind_) != SSH_OK) {
		set_error("listen", ssh_get_error(bind_));
		goto fail_bind;
	}
	if (sftpvita_writers_init() < 0) {
		set_error("mutex", NULL);
		goto fail_bind;
	}

	listener = sceKernelCreateThread("sftpvita_listener", listener_thread,
		THREAD_PRIORITY, THREAD_STACK, 0, 0, NULL);
	if (listener < 0 || sceKernelStartThread(listener, 0, NULL) < 0) {
		set_error("listener thread", NULL);
		sftpvita_writers_fini();
		goto fail_bind;
	}
	memcpy(info->password, password, sizeof(password));
	running = 1;
	sftpvita_log("SFTP server started on port %d", port);
	return 0;

fail_bind:
	ssh_bind_free(bind_);
	bind_ = NULL;
fail_init:
	if (key)
		ssh_key_free(key);
	ssh_finalize();
	return -1;
}

void sftpvita_stop(void)
{
	int i;

	if (!running)
		return;
	sftpvita_log("SFTP server stopping");
	sftpvita_stopping = 1;
	sceKernelWaitThreadEnd(listener, NULL, NULL);
	for (i = 0; i < SFTPVITA_MAX_CLIENTS; i++) {
		/* Unblocks a thread that is waiting on its client. */
		if (slots[i].thread && !slots[i].done)
			shutdown(ssh_get_fd(slots[i].session), SHUT_RDWR);
		reap(&slots[i]);
	}
	ssh_bind_free(bind_);
	bind_ = NULL;
	sftpvita_writers_fini();
	ssh_finalize();
	running = 0;
	sftpvita_log("SFTP server stopped");
}

int sftpvita_is_running(void)
{
	return running;
}
