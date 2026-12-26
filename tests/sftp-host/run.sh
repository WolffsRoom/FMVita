#!/bin/sh
# Builds libsftpvita against the FTP tests' POSIX stand-ins and drives it with
# the OpenSSH sftp client. Needs gcc, python3, sftp and the libssh headers, no
# VitaSDK. This does not replace testing on a Vita.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
shim="$here/../ftp-host"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

gcc -std=gnu11 -g -O1 -pthread -Wall -Wno-unused-result -Wno-deprecated-declarations -DWITH_SERVER \
	${SANITIZE--fsanitize=address,undefined -fno-sanitize-recover=all} \
	-I"$shim/include" -I"$root/libsftpvita" -I"$root/libftpvita" \
	"$here/server.c" "$shim/shim.c" "$root/libsftpvita/server.c" "$root/libsftpvita/sftp.c" \
	"$root/libsftpvita/path.c" "$root/libftpvita/path_key.c" -lssh -o "$out/server"
gcc -g -Wall -Wno-deprecated-declarations "$here/abrupt_client.c" -lssh -o "$out/abrupt_client"
export ABRUPT_CLIENT="$out/abrupt_client"

server="$out/server"
if [ -n "${VALGRIND-}" ]; then
	printf '#!/bin/sh\nexec valgrind -q --error-exitcode=99 --leak-check=no --log-file=%s/valgrind.%%p "%s" "$@"\n' \
		"$out" "$out/server" >"$out/checked"
	chmod +x "$out/checked"
	server="$out/checked"
fi
trap 'cat "$out"/valgrind.* 2>/dev/null | head -60; rm -rf "$out"' EXIT
LSAN_OPTIONS="suppressions=$here/lsan.supp" python3 "$here/test_sftp.py" "$server" -v
