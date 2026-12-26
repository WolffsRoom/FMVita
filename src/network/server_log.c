#include "main.h"
#include "server_log.h"

#include <psp2/rtc.h>

#define LOG_DIR "ux0:FMVita/log"
#define LOG_PATH LOG_DIR "/session%d.log"
#define LOG_SESSIONS 3

static SceUID log_mtx = -1;

void serverLogOpen(void) {
  char from[64], to[64];
  int i;

  if (log_mtx >= 0)
    return;

  sceIoMkdir(LOG_DIR, 0777);

  snprintf(to, sizeof(to), LOG_PATH, LOG_SESSIONS);
  sceIoRemove(to);
  for (i = LOG_SESSIONS - 1; i >= 1; i--) {
    snprintf(from, sizeof(from), LOG_PATH, i);
    snprintf(to, sizeof(to), LOG_PATH, i + 1);
    sceIoRename(from, to);
  }

  log_mtx = sceKernelCreateMutex("server_log", 0, 0, NULL);
}

/* The file is closed after every line, so that a crash loses nothing. */
void serverLog(const char *format, ...) {
  char line[1536], path[64];
  SceDateTime t;
  va_list list;
  int n;

  if (log_mtx < 0)
    return;

  sceRtcGetCurrentClockLocalTime(&t);
  n = snprintf(line, sizeof(line), "%04d-%02d-%02d %02d:%02d:%02d.%03d ", t.year, t.month, t.day,
               t.hour, t.minute, t.second, (int)(t.microsecond / 1000));

  va_start(list, format);
  vsnprintf(line + n, sizeof(line) - n - 1, format, list);
  va_end(list);

  n = strlen(line);
  while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
    n--;
  line[n++] = '\n';

  snprintf(path, sizeof(path), LOG_PATH, 1);

  sceKernelLockMutex(log_mtx, 1, NULL);
  SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
  if (fd >= 0) {
    sceIoWrite(fd, line, n);
    sceIoClose(fd);
  }
  sceKernelUnlockMutex(log_mtx, 1);
}
