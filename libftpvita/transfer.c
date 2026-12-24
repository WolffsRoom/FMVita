/*
 * Transfer admission for the vendored libftpvita.
 * Adapted from devnoname120/vitacompanion (MIT).
 */
#include "transfer.h"
#include "path_key.h"

#include <stdlib.h>
#include <string.h>

#include <psp2/kernel/threadmgr.h>

static SceUID transfer_mtx = -1;
static ftpvita_lease_t *active_leases = NULL;
static unsigned char *slot_buffers[FTPVITA_TRANSFER_SLOTS];
static int slot_used[FTPVITA_TRANSFER_SLOTS];

static void free_buffers(void)
{
	int i;

	for (i = 0; i < FTPVITA_TRANSFER_SLOTS; i++) {
		free(slot_buffers[i]);
		slot_buffers[i] = NULL;
		slot_used[i] = 0;
	}
}

int ftpvita_transfer_init(unsigned int buffer_size)
{
	int i;

	active_leases = NULL;
	for (i = 0; i < FTPVITA_TRANSFER_SLOTS; i++) {
		slot_used[i] = 0;
		slot_buffers[i] = malloc(buffer_size);
		if (!slot_buffers[i]) {
			free_buffers();
			return -1;
		}
	}

	transfer_mtx = sceKernelCreateMutex("FTPVita_transfer_mutex", 0, 0, NULL);
	if (transfer_mtx < 0) {
		free_buffers();
		return transfer_mtx;
	}
	return 0;
}

void ftpvita_transfer_fini(void)
{
	if (transfer_mtx >= 0)
		sceKernelDeleteMutex(transfer_mtx);
	transfer_mtx = -1;
	active_leases = NULL;
	free_buffers();
}

/* Any number of readers may share a path; a writer needs it exclusively. */
int ftpvita_transfer_acquire(ftpvita_lease_t *lease, const char *path, int write)
{
	ftpvita_lease_t *it;
	int slot;

	if (ftpvita_path_key(path, lease->key, sizeof(lease->key)) < 0)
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

	for (slot = 0; slot < FTPVITA_TRANSFER_SLOTS && slot_used[slot]; slot++)
		;
	if (slot == FTPVITA_TRANSFER_SLOTS) {
		sceKernelUnlockMutex(transfer_mtx, 1);
		return FTPVITA_TRANSFER_NO_SLOT;
	}

	slot_used[slot] = 1;
	lease->slot = slot;
	lease->buffer = slot_buffers[slot];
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
			slot_used[lease->slot] = 0;
			break;
		}
	}

	sceKernelUnlockMutex(transfer_mtx, 1);
}
