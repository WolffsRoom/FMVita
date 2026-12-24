#!/bin/sh
# Builds libftpvita against POSIX stand-ins and runs the tests. Needs gcc and
# python3, no VitaSDK. This does not replace testing on a Vita.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
lib="$here/../../libftpvita"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cflags="-std=gnu11 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -pthread"

gcc $cflags -I"$lib" "$here/test_path_key.c" "$lib/path_key.c" -o "$out/test_path_key"
"$out/test_path_key"

gcc $cflags -I"$here/include" -I"$lib" "$here/server.c" "$here/shim.c" \
	"$lib/ftpvita.c" "$lib/transfer.c" "$lib/path_key.c" -o "$out/server"
ASAN_OPTIONS=detect_leaks=1 python3 "$here/test_ftp.py" "$out/server" -v
