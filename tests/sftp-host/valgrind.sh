#!/bin/sh
# Runs the SFTP tests with the server under valgrind. Unlike the sanitizers in
# run.sh it also catches misuse of memory inside libssh. Needs valgrind.
here=$(cd "$(dirname "$0")" && pwd)
VALGRIND=1 SANITIZE= exec sh "$here/run.sh"
