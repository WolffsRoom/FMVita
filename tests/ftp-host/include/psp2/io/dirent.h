#pragma once
#include <psp2/io/fcntl.h>
typedef struct { SceIoStat d_stat; char d_name[256]; } SceIoDirent;
#define SCE_S_ISDIR(m) ((m) == 1)
SceUID sceIoDopen(const char *);
int sceIoDread(SceUID, SceIoDirent *);
int sceIoDclose(SceUID);
