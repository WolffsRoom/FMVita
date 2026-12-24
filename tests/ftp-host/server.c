/* Runs the vendored server like FMVita does. A line on stdin restarts it,
 * EOF stops it. */
#include <stdio.h>
#include <stdlib.h>
#include <ftpvita.h>

static void start(void)
{
	char ip[16];
	unsigned short port;

	if (ftpvita_init(ip, &port) < 0)
		exit(1);
	ftpvita_add_device("ux0:");
	puts("ready");
	fflush(stdout);
}

int main(void)
{
	char line[16];

	start();
	while (fgets(line, sizeof(line), stdin)) {
		ftpvita_fini();
		start();
	}
	ftpvita_fini();
	return 0;
}
