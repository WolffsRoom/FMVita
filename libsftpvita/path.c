#include "path.h"

#include <string.h>

int sftpvita_path_normalize(const char *in, char *out, size_t out_size)
{
	size_t len = 0;

	if (out_size < 2)
		return -1;

	while (*in) {
		size_t n;

		while (*in == '/')
			in++;
		n = strcspn(in, "/");
		if (n == 0 || (n == 1 && in[0] == '.')) {
			/* nothing to add */
		} else if (n == 2 && in[0] == '.' && in[1] == '.') {
			while (len > 0 && out[--len] != '/')
				;
		} else {
			if (len + 1 + n + 1 > out_size)
				return -1;
			out[len++] = '/';
			memcpy(out + len, in, n);
			len += n;
		}
		in += n;
	}

	if (len == 0)
		out[len++] = '/';
	out[len] = '\0';
	return 0;
}
