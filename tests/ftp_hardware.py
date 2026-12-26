#!/usr/bin/env python3
"""FTP checks against a running FMVita.

    python3 tests/ftp_hardware.py <vita-ip> [port]

Start the FTP server in FMVita first. Works in ux0:/data/ftptest and removes
its files afterwards. Python 3.8+, standard library only.
"""
import ftplib
import hashlib
import io
import os
import sys
import threading

BASE = "ux0:/data/ftptest"
BUSY = "450 File busy."
NO_SLOT = "450 Transfer slot unavailable; retry later."
MIB = 1024 * 1024

host = sys.argv[1]
port = int(sys.argv[2]) if len(sys.argv) > 2 else 1337
clients = []
failures = 0


def client():
    c = ftplib.FTP()
    c.connect(host, port, timeout=30)
    c.login()
    c.voidcmd("TYPE I")
    clients.append(c)
    return c


def check(label, ok):
    global failures
    failures += not ok
    print("%-4s %s" % ("ok" if ok else "FAIL", label))


def put(name, data):
    client().storbinary("STOR %s/%s" % (BASE, name), io.BytesIO(data), 65536)


def get(name, rest=None):
    out = io.BytesIO()
    client().retrbinary("RETR %s/%s" % (BASE, name), out.write, 65536, rest)
    return out.getvalue()


def same(a, b):
    return hashlib.sha256(a).digest() == hashlib.sha256(b).digest()


def refused(command, reply):
    c = client()
    try:
        c.transfercmd(command).close()
        got = "accepted"
    except ftplib.Error as error:
        got = str(error)
    c.voidcmd("NOOP")  # control connection must survive
    check("%s -> %s" % (command, got), got == reply)


def hold(command):
    c = client()
    return c, c.transfercmd(command)


def finish(c, data):
    data.close()
    return c.voidresp().startswith("226")


def exists(name):
    try:
        client().size("%s/%s" % (BASE, name))
        return True
    except ftplib.error_perm:
        return False


def main():
    setup = client()
    for directory in ("ux0:/data", BASE):
        try:
            setup.mkd(directory)
        except ftplib.Error:
            pass

    for size in (MIB, 8 * MIB):
        data = os.urandom(size)
        put("round.bin", data)
        check("SHA-256 round trip %d MiB" % (size // MIB), same(get("round.bin"), data))

    for turn in range(3):
        blobs = [os.urandom(MIB) for _ in range(4)]
        held = [hold("STOR %s/p%d.bin" % (BASE, i)) for i in range(4)]
        refused("STOR %s/fifth.bin" % BASE, NO_SLOT)
        check("fifth upload left no file", not exists("fifth.bin"))
        threads = [threading.Thread(target=d.sendall, args=(b,))
                   for (_, d), b in zip(held, blobs)]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        check("run %d: four uploads completed" % turn, all([finish(c, d) for c, d in held]))
        check("run %d: four uploads hash-verified" % turn,
              all(same(get("p%d.bin" % i), b) for i, b in enumerate(blobs)))

    original = os.urandom(8 * MIB)
    put("lock.bin", original)
    writer = hold("APPE %s/lock.bin" % BASE)
    for alias in (BASE + "/lock.bin", "ux0:data/ftptest/lock.bin",
                  "UX0:/DATA/FTPTEST/LOCK.BIN", "ux0://data//ftptest/./lock.bin",
                  "ux0:/../data/ftptest/x/../lock.bin"):
        refused("STOR " + alias, BUSY)
    check("writer finished", finish(*writer))
    check("contents unchanged", same(get("lock.bin"), original))

    readers = [hold("RETR " + p) for p in (BASE + "/lock.bin", "ux0:data/ftptest/lock.bin",
                                           BASE + "/lock.bin")]
    refused("STOR %s/lock.bin" % BASE, BUSY)
    for c, d in readers:
        chunks = []
        while True:
            chunk = d.recv(65536)
            if not chunk:
                break
            chunks.append(chunk)
        check("parallel alias read", finish(c, d) and same(b"".join(chunks), original))

    probe = "ux0:/data/./ftptest/lock.bin"
    try:
        client().retrbinary("RETR " + probe, lambda chunk: None)
        print("note: the device can read " + probe)
    except ftplib.error_perm as error:
        print("note: the device cannot read %s (%s)" % (probe, error))

    put("lock.bin", b"reused")
    check("slots reusable", get("lock.bin") == b"reused")
    check("REST offset", get("lock.bin", rest=2) == b"used")


try:
    main()
finally:
    for c in clients:
        c.close()
    try:
        cleanup = client()
        for name in ["round.bin", "lock.bin", "fifth.bin"] + ["p%d.bin" % i for i in range(4)]:
            try:
                cleanup.delete("%s/%s" % (BASE, name))
            except ftplib.Error:
                pass
        cleanup.rmd(BASE)
    except (OSError, ftplib.Error):
        print("note: could not clean up " + BASE)

print("\n%d failure(s)" % failures)
sys.exit(1 if failures else 0)
