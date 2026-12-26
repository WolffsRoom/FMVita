#ifndef __SFTP_UI_H__
#define __SFTP_UI_H__

/* Starts the SFTP server and fills vita_ip and vita_port. 0 on success. */
int startSftp(void);
/* Stops whichever file server is running and releases its power lock. */
void stopFileServer(void);

/* Why the last startSftp() failed. */
const char *sftpError(void);

const char *sftpPassword(void);
const char *sftpFingerprint(void);

#endif
