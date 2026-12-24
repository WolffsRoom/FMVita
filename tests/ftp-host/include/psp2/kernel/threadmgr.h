#pragma once
#include <psp2/types.h>
typedef int (*SceKernelThreadEntry)(SceSize args, void *argp);
SceUID sceKernelCreateThread(const char *, SceKernelThreadEntry, int, SceSize, int, int, const void *);
int sceKernelStartThread(SceUID, SceSize, void *);
int sceKernelWaitThreadEnd(SceUID, int *, unsigned int *);
int sceKernelExitDeleteThread(int);
int sceKernelDelayThread(unsigned int);
SceUID sceKernelCreateMutex(const char *, int, int, const void *);
int sceKernelDeleteMutex(SceUID);
int sceKernelLockMutex(SceUID, int, unsigned int *);
int sceKernelUnlockMutex(SceUID, int);
