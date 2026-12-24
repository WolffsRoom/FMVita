#pragma once
#include <psp2/types.h>
typedef struct { unsigned int s_addr; } SceNetInAddr;
typedef struct { unsigned char sin_len, sin_family; unsigned short sin_port; SceNetInAddr sin_addr; unsigned short sin_vport; char sin_zero[6]; } SceNetSockaddrIn;
typedef struct { char data[16]; } SceNetSockaddr;
typedef struct { void *memory; int size; int flags; } SceNetInitParam;
#define SCE_NET_AF_INET 2
#define SCE_NET_SOCK_STREAM 1
#define SCE_NET_INADDR_ANY 0
#define SCE_NET_SOL_SOCKET 0xffff
#define SCE_NET_SO_SNDTIMEO 0x1005
#define SCE_NET_SO_RCVTIMEO 0x1006
#define SCE_NET_SOCKET_ABORT_FLAG_RCV_PRESERVATION 1
#define SCE_NET_SOCKET_ABORT_FLAG_SND_PRESERVATION 2
#define SCE_NET_ERROR_EINTR ((int)0x80410104)
#define SCE_NET_ERROR_ENOTINIT ((int)0x804101C8)
int sceNetSocket(const char *, int, int, int);
int sceNetBind(int, const SceNetSockaddr *, unsigned int);
int sceNetListen(int, int);
int sceNetAccept(int, SceNetSockaddr *, unsigned int *);
int sceNetConnect(int, const SceNetSockaddr *, unsigned int);
int sceNetSend(int, const void *, unsigned int, int);
int sceNetRecv(int, void *, unsigned int, int);
int sceNetSetsockopt(int, int, int, const void *, unsigned int);
int sceNetGetsockname(int, SceNetSockaddr *, unsigned int *);
int sceNetSocketClose(int);
int sceNetSocketAbort(int, int);
int sceNetInetPton(int, const char *, void *);
const char *sceNetInetNtop(int, const void *, char *, unsigned int);
unsigned int sceNetHtonl(unsigned int);
unsigned short sceNetHtons(unsigned short);
int sceNetShowNetstat(void);
int sceNetInit(SceNetInitParam *);
int sceNetTerm(void);
