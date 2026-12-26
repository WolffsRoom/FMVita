#ifndef SFTPVITA_PATH_H
#define SFTPVITA_PATH_H

#include <stddef.h>

/*
 * Resolves a client path to its canonical absolute form: "/" or "/dev:/a/b".
 * Relative paths start at "/". ".." never climbs above "/".
 * Returns 0, or -1 if the result does not fit.
 */
int sftpvita_path_normalize(const char *in, char *out, size_t out_size);

#endif
