/*
 * Transfer admission for the vendored libftpvita.
 * Adapted from devnoname120/vitacompanion (MIT).
 */
#include "transfer.h"

#include <stdio.h>
#include <string.h>

#include <psp2/kernel/threadmgr.h>

static SceUID transfer_mtx = -1;
static ftpvita_lease_t *active_leases = NULL;

int ftpvita_transfer_init(void)
{
	active_leases = NULL;
	transfer_mtx = sceKernelCreateMutex("FTPVita_transfer_mutex", 0, 0, NULL);
	return transfer_mtx < 0 ? transfer_mtx : 0;
}

void ftpvita_transfer_fini(void)
{
	if (transfer_mtx >= 0)
		sceKernelDeleteMutex(transfer_mtx);
	transfer_mtx = -1;
	active_leases = NULL;
}

/* Any number of readers may share a path; a writer needs it exclusively. */
int ftpvita_transfer_acquire(ftpvita_lease_t *lease, const char *path, int write)
{
	ftpvita_lease_t *it;
	int len;

	len = snprintf(lease->key, sizeof(lease->key), "%s", path);
	if (len < 0 || len >= (int)sizeof(lease->key))
		return FTPVITA_TRANSFER_ERROR;
	lease->write = write;

	if (sceKernelLockMutex(transfer_mtx, 1, NULL) < 0)
		return FTPVITA_TRANSFER_ERROR;

	for (it = active_leases; it; it = it->next) {
		if ((write || it->write) && strcmp(it->key, lease->key) == 0) {
			sceKernelUnlockMutex(transfer_mtx, 1);
			return FTPVITA_TRANSFER_PATH_BUSY;
		}
	}

	lease->next = active_leases;
	active_leases = lease;

	sceKernelUnlockMutex(transfer_mtx, 1);
	return FTPVITA_TRANSFER_OK;
}

void ftpvita_transfer_release(ftpvita_lease_t *lease)
{
	ftpvita_lease_t **link;

	if (sceKernelLockMutex(transfer_mtx, 1, NULL) < 0)
		return;

	for (link = &active_leases; *link; link = &(*link)->next) {
		if (*link == lease) {
			*link = lease->next;
			break;
		}
	}

	sceKernelUnlockMutex(transfer_mtx, 1);
}
