/* Runs libsftpvita on the PC: server <port> <state-dir>. EOF on stdin stops it,
 * a line restarts it. Devices live under FTPTEST_ROOT, as in the FTP tests. */
#include <stdio.h>
#include <stdlib.h>
#include <sftpvita.h>

static void on_event(sftpvita_event_t ev, const char *name)
{
	fprintf(stderr, "event %d %s\n", (int)ev, name);
}

static void on_log(const char *line)
{
	fprintf(stderr, "log %s\n", line);
}

int main(int argc, char **argv)
{
	static const char *devices[] = {"ux0:", "ur0:"};
	static char hostkey[4096];
	sftpvita_config_t cfg = {0};
	sftpvita_info_t info;
	char line[16];

	if (argc != 3)
		return 2;
	snprintf(hostkey, sizeof(hostkey), "%s/hostkey", argv[2]);
	cfg.port = atoi(argv[1]);
	cfg.hostkey_path = hostkey;
	cfg.password_path = "ux0:password";
	cfg.devices = devices;
	cfg.n_devices = 2;
	cfg.on_event = on_event;
	cfg.log = on_log;

	do {
		sftpvita_stop();
		if (sftpvita_start(&cfg, &info) < 0)
			return 1;
		printf("ready %s %s\n", info.password, info.fingerprint);
		fflush(stdout);
	} while (fgets(line, sizeof(line), stdin));
	sftpvita_stop();
	return 0;
}
