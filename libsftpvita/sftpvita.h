/*
 * SFTP server for FMVita, on top of libssh.
 *
 * SFTP paths follow the FTP server's layout: "/" lists the devices and
 * "/ux0:/data" is "ux0:data".
 */
#ifndef SFTPVITA_H
#define SFTPVITA_H

#define SFTPVITA_MAX_CLIENTS 4
#define SFTPVITA_MAX_DEVICES 16
#define SFTPVITA_PASSWORD_LEN 10
#define SFTPVITA_FINGERPRINT_MAX 80

typedef enum {
	SFTPVITA_EV_CONNECTED,
	SFTPVITA_EV_LISTING,
	SFTPVITA_EV_RECEIVING,
	SFTPVITA_EV_SENDING,
	SFTPVITA_EV_DELETING,
	SFTPVITA_EV_CREATING_FOLDER,
	SFTPVITA_EV_REMOVING_FOLDER,
	SFTPVITA_EV_RENAMING,
} sftpvita_event_t;

/* Called from client threads. name is a basename and may be empty. */
typedef void (*sftpvita_event_cb_t)(sftpvita_event_t event, const char *name);

typedef struct {
	unsigned short port;
	const char *hostkey_path;  /* created on first start */
	const char *password_path; /* created on first start */
	const char *const *devices; /* e.g. "ux0:" */
	int n_devices;
	sftpvita_event_cb_t on_event; /* may be NULL */
	/* One line without a newline; called from any thread. May be NULL. */
	void (*log)(const char *line);
} sftpvita_config_t;

typedef struct {
	char password[SFTPVITA_PASSWORD_LEN + 1];
	char fingerprint[SFTPVITA_FINGERPRINT_MAX]; /* "SHA256:..." of the host key */
} sftpvita_info_t;

/* The network must already be up. Returns 0, or -1 on failure. */
int sftpvita_start(const sftpvita_config_t *config, sftpvita_info_t *info);
/* Disconnects all clients and returns once every thread has ended. */
void sftpvita_stop(void);
int sftpvita_is_running(void);
/* Which step of the last sftpvita_start() failed, and why. */
const char *sftpvita_error(void);

#endif
