/* Connects libsftpvita to the app: devices, key files and status texts. */
#include "main.h"
#include "file.h"
#include "init.h"
#include "language.h"
#include "utils.h"
#include "sftp_ui.h"
#include "server_log.h"

#include <openssl/rand.h>
#include <psp2/kernel/rng.h>

#include <sftpvita.h>

#define SFTP_PORT 22

static sftpvita_info_t sftp_info;
static char sftp_error[192];

const char *sftpError(void) {
  return sftp_error;
}

/* Keeps the reason for the dialog and ux0:data/vitashell_log.txt. */
static int failed(const char *reason, int code) {
  if (code)
    snprintf(sftp_error, sizeof(sftp_error), "%s (0x%08X)", reason, code);
  else
    snprintf(sftp_error, sizeof(sftp_error), "%s", reason);
  serverLog("SFTP start failed: %s", sftp_error);
  return -1;
}

const char *sftpPassword(void) {
  return sftp_info.password;
}

const char *sftpFingerprint(void) {
  return sftp_info.fingerprint;
}

/*
 * The OpenSSL in VitaSDK asks the kernel for all its seed bytes in one call and
 * ignores errors, but the kernel serves at most 64 bytes a time. Add entropy
 * fetched correctly, as the host key and password depend on it.
 */
static int seedRandom(void) {
  unsigned char seed[64];
  int i;

  for (i = 0; i < 4; i++) {
    int res = sceKernelGetRandomNumber(seed, sizeof(seed));
    if (res != 0)
      return res;
    RAND_add(seed, sizeof(seed), sizeof(seed));
  }

  return 0;
}

/* Runs on the server's threads. */
static void sftpEventCallback(sftpvita_event_t event, const char *name) {
  int text = -1;

  switch (event) {
    case SFTPVITA_EV_CONNECTED:       text = FTP_STATUS_CONNECTED; break;
    case SFTPVITA_EV_LISTING:         text = FTP_STATUS_LISTING; break;
    case SFTPVITA_EV_RECEIVING:       text = FTP_STATUS_RECEIVING; break;
    case SFTPVITA_EV_SENDING:         text = FTP_STATUS_SENDING; break;
    case SFTPVITA_EV_DELETING:        text = FTP_STATUS_DELETING; break;
    case SFTPVITA_EV_CREATING_FOLDER: text = FTP_STATUS_CREATING_FOLDER; break;
    case SFTPVITA_EV_REMOVING_FOLDER: text = FTP_STATUS_REMOVING_FOLDER; break;
    case SFTPVITA_EV_RENAMING:        text = FTP_STATUS_RENAMING; break;
  }

  if (text < 0)
    return;

  /* Texts without a %s ignore the name. */
  snprintf(ftp_status_msg, 255, language_container[text], name);
  ftp_status_msg[255] = '\0';
}

static void sftpLogCallback(const char *line) {
  serverLog("%s", line);
}

int startSftp(void) {
  serverLogOpen();

  const char *devices[SFTPVITA_MAX_DEVICES];
  int n_devices = 0;
  int i;

  SceNetCtlInfo info;
  int res = sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info);
  if (res < 0)
    return failed("IP address", res);

  res = seedRandom();
  if (res != 0)
    return failed("random number generator", res);

  // Same devices as the FTP server
  for (i = 0; i < getNumberOfDevices() && n_devices < SFTPVITA_MAX_DEVICES; i++) {
    char **list = getDevices();
    if (!list[i] || (isSafeMode() && strcmp(list[i], "ux0:") != 0))
      continue;
    devices[n_devices++] = list[i];
  }

  sftpvita_config_t config = {
    .port = SFTP_PORT,
    .hostkey_path = "ux0:FMVita/sftp_hostkey",
    .password_path = "ux0:FMVita/sftp_password",
    .devices = devices,
    .n_devices = n_devices,
    .on_event = sftpEventCallback,
    .log = sftpLogCallback,
  };

  ftp_status_msg[0] = '\0';

  if (sftpvita_start(&config, &sftp_info) < 0)
    return failed(sftpvita_error(), 0);

  snprintf(vita_ip, sizeof(vita_ip), "%s", info.ip_address);
  vita_port = SFTP_PORT;

  return 0;
}

void stopFileServer(void) {
  if (!ftpvita_is_initialized() && !sftpvita_is_running())
    return;

  if (ftpvita_is_initialized())
    serverLog("FTP server stopping");

  ftpvita_fini();
  sftpvita_stop();
  ftp_status_msg[0] = '\0';
  powerUnlock();
}
