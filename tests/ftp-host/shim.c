/* POSIX stand-ins for the psp2 calls used by libftpvita. Host tests only.
 *
 * FTPTEST_ROOT   directory that holds one subdirectory per device ("ux0")
 * FTPTEST_PORT   listen port instead of 1337
 * Writes to a path containing "DISKFULL" fail with ENOSPC after 100000 bytes,
 * close() on a path containing "CLOSEFAIL" reports ENOSPC.
 */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <psp2/io/dirent.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/rtc.h>

#define SCE_ENOSPC ((int)0x8001001C)
#define SCE_ERR ((int)0x80010005)

/* The Vita cannot open "/ux0:...", so neither may the emulation. */
static void vita_path(const char *in, char *out, size_t size)
{
	const char *colon = strchr(in, ':');
	const char *root = getenv("FTPTEST_ROOT");

	if (*in == '/')
		snprintf(out, size, "%s/nonexistent/leading-slash", root);
	else if (colon)
		snprintf(out, size, "%s/%.*s/%s", root, (int)(colon - in), in, colon + 1);
	else
		snprintf(out, size, "%s/%s", root, in);
}

/* ---- threads and mutexes ---- */
static struct { pthread_t thread; SceKernelThreadEntry entry; char args[64]; SceSize size; } threads[4096];
static pthread_mutex_t mutexes[4096];
static int nthreads = 1, nmutexes = 1;

static void *trampoline(void *p)
{
	int i = (int)(intptr_t)p;
	threads[i].entry(threads[i].size, threads[i].args);
	return NULL;
}

SceUID sceKernelCreateThread(const char *n, SceKernelThreadEntry e, int p, SceSize s, int a, int c, const void *o)
{
	int i = __sync_fetch_and_add(&nthreads, 1);
	threads[i].entry = e;
	return i;
}

int sceKernelStartThread(SceUID i, SceSize size, void *argp)
{
	threads[i].size = size;
	if (size)
		memcpy(threads[i].args, argp, size);
	return pthread_create(&threads[i].thread, NULL, trampoline, (void *)(intptr_t)i) ? SCE_ERR : 0;
}

int sceKernelWaitThreadEnd(SceUID i, int *s, unsigned int *t) { pthread_join(threads[i].thread, NULL); return 0; }
int sceKernelExitDeleteThread(int s) { pthread_exit(NULL); }
int sceKernelDelayThread(unsigned int us) { usleep(us); return 0; }

SceUID sceKernelCreateMutex(const char *n, int a, int c, const void *o)
{
	int i = __sync_fetch_and_add(&nmutexes, 1);
	pthread_mutex_init(&mutexes[i], NULL);
	return i;
}
int sceKernelDeleteMutex(SceUID i) { return -pthread_mutex_destroy(&mutexes[i]); }
int sceKernelLockMutex(SceUID i, int c, unsigned int *t) { return -pthread_mutex_lock(&mutexes[i]); }
int sceKernelUnlockMutex(SceUID i, int c) { return -pthread_mutex_unlock(&mutexes[i]); }

unsigned long long sceKernelGetProcessTimeWide(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000ULL + t.tv_nsec / 1000;
}

/* ---- files ---- */
static struct { long written; int full, closefail; } files[4096];

SceUID sceIoOpen(const char *path, int flags, int mode)
{
	char real[4096];
	int f = (flags & SCE_O_RDWR) == SCE_O_RDWR ? O_RDWR :
		(flags & SCE_O_WRONLY) ? O_WRONLY : O_RDONLY;

	if (flags & SCE_O_APPEND) f |= O_APPEND;
	if (flags & SCE_O_CREAT) f |= O_CREAT;
	if (flags & SCE_O_TRUNC) f |= O_TRUNC;
	vita_path(path, real, sizeof(real));
	int fd = open(real, f, 0644);
	if (fd < 0)
		return SCE_ERR;
	files[fd].written = 0;
	files[fd].full = strstr(path, "DISKFULL") != NULL;
	files[fd].closefail = strstr(path, "CLOSEFAIL") != NULL;
	return fd;
}

int sceIoClose(SceUID fd)
{
	int fail = files[fd].closefail;
	files[fd].closefail = 0;
	close(fd);
	return fail ? SCE_ENOSPC : 0;
}

int sceIoRead(SceUID fd, void *b, unsigned int n) { return read(fd, b, n); }

int sceIoWrite(SceUID fd, const void *b, unsigned int n)
{
	if (files[fd].full) {
		long room = 100000 - files[fd].written;
		if (room <= 0)
			return SCE_ENOSPC;
		if (n > room)
			n = room;
	}
	int r = write(fd, b, n);
	if (r > 0)
		files[fd].written += r;
	return r < 0 ? SCE_ERR : r;
}

long sceIoLseek32(SceUID fd, long o, int w) { return lseek(fd, o, SEEK_SET); }
long long sceIoLseek(SceUID fd, long long o, int w) { return lseek(fd, o, SEEK_SET); }

#define PATHOP(call) char real[4096]; vita_path(p, real, sizeof(real)); return (call) ? SCE_ERR : 0
int sceIoRemove(const char *p) { PATHOP(unlink(real)); }
int sceIoRmdir(const char *p) { PATHOP(rmdir(real)); }
int sceIoMkdir(const char *p, int m) { PATHOP(mkdir(real, 0755)); }
int sceIoRename(const char *a, const char *b)
{
	char x[4096], y[4096];
	vita_path(a, x, sizeof(x));
	vita_path(b, y, sizeof(y));
	return rename(x, y) ? SCE_ERR : 0;
}

int sceIoGetstat(const char *p, SceIoStat *out)
{
	char real[4096];
	struct stat st;

	if (!p)
		return SCE_ERR;
	vita_path(p, real, sizeof(real));
	if (stat(real, &st))
		return SCE_ERR;
	memset(out, 0, sizeof(*out));
	out->st_mode = S_ISDIR(st.st_mode) ? 1 : 0;
	out->st_size = st.st_size;
	out->st_mtime.year = 2026;
	out->st_mtime.month = 1;
	out->st_mtime.day = 1;
	return 0;
}

static DIR *dirs[64];
static char dirpaths[64][4096];

SceUID sceIoDopen(const char *p)
{
	char real[4096];
	if (!p)
		return SCE_ERR;
	vita_path(p, real, sizeof(real));
	for (int i = 1; i < 64; i++)
		if (!dirs[i]) {
			if (!(dirs[i] = opendir(real)))
				return SCE_ERR;
			strcpy(dirpaths[i], p);
			return i;
		}
	return SCE_ERR;
}

int sceIoDread(SceUID d, SceIoDirent *out)
{
	struct dirent *e;
	while ((e = readdir(dirs[d])) && e->d_name[0] == '.')
		;
	if (!e)
		return 0;
	char full[8192];
	snprintf(full, sizeof(full), "%s/%s", dirpaths[d], e->d_name);
	sceIoGetstat(full, &out->d_stat);
	snprintf(out->d_name, sizeof(out->d_name), "%s", e->d_name);
	return 1;
}

int sceIoDclose(SceUID d) { closedir(dirs[d]); dirs[d] = NULL; return 0; }

/* ---- network ---- */

/* As on the Vita, an aborted socket fails with EINTR, now and on later calls.
 * A plain shutdown() would look like a clean end of stream instead. */
static volatile int aborted[4096];
static void to_host(const SceNetSockaddr *in, struct sockaddr_in *out)
{
	const SceNetSockaddrIn *s = (const void *)in;
	memset(out, 0, sizeof(*out));
	out->sin_family = AF_INET;
	out->sin_port = s->sin_port;
	out->sin_addr.s_addr = s->sin_addr.s_addr;
}

static void from_host(const struct sockaddr_in *in, SceNetSockaddr *out)
{
	SceNetSockaddrIn *s = (void *)out;
	s->sin_port = in->sin_port;
	s->sin_addr.s_addr = in->sin_addr.s_addr;
}

int sceNetSocket(const char *n, int d, int t, int p)
{
	int fd = socket(AF_INET, SOCK_STREAM, 0), one = 1;
	signal(SIGPIPE, SIG_IGN);
	aborted[fd] = 0;
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	return fd;
}

int sceNetBind(int fd, const SceNetSockaddr *a, unsigned int l)
{
	struct sockaddr_in h;
	to_host(a, &h);
	if (ntohs(h.sin_port) == 1337 && getenv("FTPTEST_PORT"))
		h.sin_port = htons(atoi(getenv("FTPTEST_PORT")));
	return bind(fd, (void *)&h, sizeof(h)) ? SCE_ERR : 0;
}

int sceNetListen(int fd, int b) { return listen(fd, b) ? SCE_ERR : 0; }

int sceNetAccept(int fd, SceNetSockaddr *a, unsigned int *l)
{
	struct sockaddr_in h;
	socklen_t n = sizeof(h);
	int r = accept(fd, (void *)&h, &n);
	if (aborted[fd])
		return SCE_NET_ERROR_EINTR;
	if (r < 0)
		return SCE_ERR;
	aborted[r] = 0;
	from_host(&h, a);
	return r;
}

int sceNetConnect(int fd, const SceNetSockaddr *a, unsigned int l)
{
	struct sockaddr_in h;
	to_host(a, &h);
	return connect(fd, (void *)&h, sizeof(h)) ? SCE_ERR : 0;
}

int sceNetSend(int fd, const void *b, unsigned int n, int f)
{
	int r = send(fd, b, n, MSG_NOSIGNAL);
	return r < 0 ? SCE_ERR : r;
}

int sceNetRecv(int fd, void *b, unsigned int n, int f)
{
	int r = recv(fd, b, n, 0);
	if (aborted[fd])
		return SCE_NET_ERROR_EINTR;
	return r < 0 ? SCE_ERR : r;
}

/* Timeouts are shortened 10x so the stall tests stay quick. */
int sceNetSetsockopt(int fd, int level, int name, const void *v, unsigned int l)
{
	int us = *(const int *)v / 10;
	struct timeval tv = {us / 1000000, us % 1000000};
	return setsockopt(fd, SOL_SOCKET, name == SCE_NET_SO_SNDTIMEO ? SO_SNDTIMEO : SO_RCVTIMEO,
		&tv, sizeof(tv)) ? SCE_ERR : 0;
}

int sceNetGetsockname(int fd, SceNetSockaddr *a, unsigned int *l)
{
	struct sockaddr_in h;
	socklen_t n = sizeof(h);
	if (getsockname(fd, (void *)&h, &n))
		return SCE_ERR;
	from_host(&h, a);
	return 0;
}

int sceNetSocketClose(int fd)
{
	if (fd < 0)
		return SCE_ERR;
	shutdown(fd, SHUT_RDWR);
	return close(fd) ? SCE_ERR : 0;
}
int sceNetSocketAbort(int fd, int flags)
{
	if (fd < 0)
		return SCE_ERR;
	aborted[fd] = 1;
	shutdown(fd, SHUT_RD);
	return 0;
}
int sceNetInetPton(int af, const char *s, void *d) { return inet_pton(AF_INET, s, d); }
const char *sceNetInetNtop(int af, const void *s, char *d, unsigned int n) { return inet_ntop(AF_INET, s, d, n); }
unsigned int sceNetHtonl(unsigned int v) { return htonl(v); }
unsigned short sceNetHtons(unsigned short v) { return htons(v); }
int sceNetShowNetstat(void) { return 0; }
int sceNetInit(SceNetInitParam *p) { return 0; }
int sceNetTerm(void) { return 0; }
int sceNetCtlInit(void) { return 0; }
void sceNetCtlTerm(void) {}
int sceNetCtlInetGetInfo(int c, SceNetCtlInfo *i) { strcpy(i->ip_address, "127.0.0.1"); return 0; }
int sceRtcGetCurrentClockLocalTime(SceDateTime *t) { memset(t, 0, sizeof(*t)); t->year = 2026; return 0; }
