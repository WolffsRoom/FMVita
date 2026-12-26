# Vendored libftpvita

Upstream: https://github.com/xerpi/libftpvita (MIT, see `LICENSE`)
Vendored commit: `77a1d39c1d6f11a55fe65a6ed9fe707bff5ede4b`

The only build change is an added `#include <psp2/io/stat.h>`, required by GCC 15.

Built as a static library by `CMakeLists.txt` in this directory, replacing the
`libftpvita.a` shipped with VitaSDK. The public `ftpvita_*` API is unchanged.

Local hardening is adapted from the MIT-licensed
https://github.com/devnoname120/vitacompanion (releases 1.04-1.11).
