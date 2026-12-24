/*
 * Transfer admission for the vendored libftpvita.
 * Adapted from devnoname120/vitacompanion (MIT).
 */
#ifndef FTPVITA_TRANSFER_H
#define FTPVITA_TRANSFER_H

#define FTPVITA_TRANSFER_KEY_MAX 2049
#define FTPVITA_TRANSFER_SLOTS 4
#define FTPVITA_TRANSFER_BUF_SIZE (64 * 1024)

enum ftpvita_transfer_result {
	FTPVITA_TRANSFER_OK = 0,
	FTPVITA_TRANSFER_PATH_BUSY,
	FTPVITA_TRANSFER_NO_SLOT,
	FTPVITA_TRANSFER_ERROR
};

/* Lives on the client thread's stack for the duration of one transfer. */
typedef struct ftpvita_lease {
	struct ftpvita_lease *next;
	int write;
	int slot;
	unsigned char *buffer; /* pool buffer, valid while the lease is held */
	char key[FTPVITA_TRANSFER_KEY_MAX];
} ftpvita_lease_t;

/* Allocates all slot buffers up front. */
int ftpvita_transfer_init(unsigned int buffer_size);
void ftpvita_transfer_fini(void);
int ftpvita_transfer_acquire(ftpvita_lease_t *lease, const char *path, int write);
void ftpvita_transfer_release(ftpvita_lease_t *lease);

#endif
