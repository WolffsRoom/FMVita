#pragma once
typedef union { char ip_address[16]; } SceNetCtlInfo;
#define SCE_NETCTL_INFO_GET_IP_ADDRESS 15
int sceNetCtlInit(void);
void sceNetCtlTerm(void);
int sceNetCtlInetGetInfo(int, SceNetCtlInfo *);
