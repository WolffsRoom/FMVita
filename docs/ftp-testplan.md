# FTP hardening test plan

## What has been run

| Check | Where | Result |
|---|---|---|
| Every commit builds (VitaSDK container, GCC 15.2.0) | build only | pass, 15 warnings as before, none in `libftpvita/` |
| `tests/ftp-host/run.sh` (13 tests, ASan + UBSan, 5 consecutive runs) | Linux, psp2 calls emulated | pass |
| `tests/ftp_hardware.py` | Linux, against the emulated server | pass |
| `tests/ftp_hardware.py` with this `libftpvita/`, 2026-12-24 | PS Vita / PS TV over Wi-Fi | pass, 0 failures |
| Upload speed, aborted transfer, file name in the FTP dialog (manual) | hardware | no leftover file; name shown |
| FileZilla connect; stopping FTP from the app during a transfer (manual) | hardware | tested, ok |
| 1, 2 and 4 simultaneous transfers (manual) | hardware | stable; 3, 1.8 and 0.9 MB/s per file |
| Everything in the unchecked items below | hardware | **not run** |

The container builds used a placeholder for `resources/umass.skprx`, which is
not in the repository. Those VPKs must not be installed. The hardware run used a
build with the real module.

The first hardware run found a bug the host tests had missed (relative
`ux0:data/...` paths answered 550). It is fixed and the emulation now rejects
such paths too.

The host tests replace the Vita kernel, file system and network stack. They say
nothing about socket timeout and abort behaviour, `sceIoWrite` results on a full
card, file system case folding, memory use or throughput on a device.

## Hardware checklist

Build with the real `umass.skprx`, install, start FTP (SELECT), keep Wi-Fi on.

- [x] `python3 tests/ftp_hardware.py <vita-ip>` reports 0 failures
      (1/8 MiB SHA-256, 4 parallel uploads, refused 5th, same-path and alias
      writers, parallel alias reads, slot reuse, REST)
- [x] The FTP dialog shows the file name during a transfer
- [x] Stop FTP from the app during a transfer
- [x] FileZilla connects
- [x] Four simultaneous transfers
- [ ] Turn client Wi-Fi off mid-transfer: after about 15 s a new transfer works
- [ ] A PASV data connection that is never opened answers 425 after about 15 s
- [ ] Control connection idle for 10 minutes still answers NOOP
- [ ] Full card: a large upload answers 452, no empty file remains, free space
      is correct after a reboot (VitaShell issue #62)
- [ ] Upload speed compared with the previous release (buffer went from 4 MiB
      to 64 KiB; old speed not measured)
