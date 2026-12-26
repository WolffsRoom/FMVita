#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "path_key.h"

static void same(const char *a, const char *b, int expected)
{
	char x[2049], y[2049];

	assert(ftpvita_path_key(a, x, sizeof(x)) == 0);
	assert(ftpvita_path_key(b, y, sizeof(y)) == 0);
	if ((strcmp(x, y) == 0) != expected) {
		printf("FAIL %s / %s -> %s / %s\n", a, b, x, y);
		assert(0);
	}
}

int main(void)
{
	same("ux0:/data/a.bin", "UX0:/DATA/A.BIN", 1);
	same("ux0:/data/a.bin", "ux0:data/a.bin", 1);
	same("ux0:/data/a.bin", "ux0://data///a.bin", 1);
	same("ux0:/data/a.bin", "ux0:/./data/./a.bin", 1);
	same("ux0:/data/a.bin", "ux0:/data/x/../a.bin", 1);
	same("ux0:/data/a.bin", "ux0:/../../data/a.bin", 1);
	same("ux0:/data/\xc3\xa4.bin", "ux0:/data/\xc3\x84.bin", 1);       /* a-umlaut */
	same("ux0:/\xd0\xb4", "ux0:/\xd0\x94", 1);                         /* Cyrillic de */
	same("ux0:/data/a.bin", "ux0:/data/b.bin", 0);
	same("ux0:/data/a.bin", "uma0:/data/a.bin", 0);
	same("ux0:/data/a", "ux0:/data/a.bin", 0);
	puts("path_key: ok");
	return 0;
}
