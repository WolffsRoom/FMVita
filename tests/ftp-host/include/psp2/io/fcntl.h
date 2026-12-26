#pragma once
#include <psp2/types.h>
#undef st_mtime /* glibc macro */
typedef struct { int st_mode; long long st_size; SceDateTime st_mtime; } SceIoStat;
#define SCE_O_RDONLY 0x0001
#define SCE_O_WRONLY 0x0002
#define SCE_O_RDWR   0x0003
#define SCE_O_APPEND 0x0100
#define SCE_O_CREAT  0x0200
#define SCE_O_TRUNC  0x0400
#define SCE_SEEK_SET 0
SceUID sceIoOpen(const char *, int, int);
int sceIoClose(SceUID);
int sceIoRead(SceUID, void *, unsigned int);
int sceIoWrite(SceUID, const void *, unsigned int);
long sceIoLseek32(SceUID, long, int);
long long sceIoLseek(SceUID, long long, int);
int sceIoRemove(const char *);
int sceIoRename(const char *, const char *);
int sceIoMkdir(const char *, int);
int sceIoRmdir(const char *);
int sceIoGetstat(const char *, SceIoStat *);
