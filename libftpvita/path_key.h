/*
 * Conflict keys for transfer admission. Never used for I/O.
 * Adapted from devnoname120/vitacompanion (MIT).
 */
#ifndef FTPVITA_PATH_KEY_H
#define FTPVITA_PATH_KEY_H

#include <stddef.h>

/* Returns 0 on success, -1 if the key does not fit. */
int ftpvita_path_key(const char *path, char *key, size_t key_size);

#endif
