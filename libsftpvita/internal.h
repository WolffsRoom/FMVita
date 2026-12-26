#ifndef SFTPVITA_INTERNAL_H
#define SFTPVITA_INTERNAL_H

#include <libssh/libssh.h>
#include <libssh/server.h>
#include <libssh/sftp.h>

#include <psp2/kernel/threadmgr.h>

#include "sftpvita.h"

#define SFTPVITA_PATH_MAX 1024
#define SFTPVITA_MAX_HANDLES 16

extern sftpvita_config_t sftpvita_cfg;
extern char sftpvita_devices[SFTPVITA_MAX_DEVICES][16];
extern volatile int sftpvita_stopping;

/* Serves SFTP requests until the client leaves or the server stops. */
void sftpvita_serve(ssh_session session, ssh_channel channel);

void sftpvita_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

int sftpvita_writers_init(void);
void sftpvita_writers_fini(void);

#endif
