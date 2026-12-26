#ifndef __SERVER_LOG_H__
#define __SERVER_LOG_H__

/*
 * Time stamped log of the FTP and SFTP servers in ux0:FMVita/log/. session1.log
 * is the newest app run that used a server; two older runs are kept.
 */

/* Call on the main thread before a server starts. Does nothing when repeated. */
void serverLogOpen(void);
void serverLog(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif
