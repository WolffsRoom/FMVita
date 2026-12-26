/*
 * POSIX calls that libssh references and the Vita does not have. A server never
 * takes these paths, so they fail. From pythoninthegrass/vita_ssh (Unlicense).
 * waitpid() is not here: src/files/archive.c already defines it.
 */
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <stddef.h>
#include <sys/types.h>
#include <unistd.h>

#define UNSUPPORTED(what) (errno = ENOSYS, (void)(what), -1)

int dup2(int oldfd, int newfd) { (void)newfd; return UNSUPPORTED(oldfd); }
int execv(const char *path, char *const argv[]) { (void)argv; return UNSUPPORTED(path); }
int symlink(const char *target, const char *linkpath) { (void)linkpath; return UNSUPPORTED(target); }
int readlink(const char *path, char *buf, size_t bufsiz) { (void)buf; (void)bufsiz; return UNSUPPORTED(path); }

int getpwuid_r(uid_t uid, struct passwd *pwd, char *buf, size_t buflen, struct passwd **result)
{
	(void)uid; (void)buf; (void)buflen; (void)pwd;
	if (result)
		*result = NULL;
	return 0;
}

struct passwd *getpwnam(const char *name)
{
	(void)name;
	errno = ENOENT;
	return NULL;
}

int getgrgid_r(gid_t gid, struct group *grp, char *buf, size_t buflen, struct group **result)
{
	(void)gid; (void)buf; (void)buflen; (void)grp;
	if (result)
		*result = NULL;
	return 0;
}
