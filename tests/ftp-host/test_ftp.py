"""End-to-end tests of the vendored libftpvita on the host (see run.sh)."""
import ftplib
import hashlib
import io
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest

SERVER = os.path.abspath(sys.argv.pop(1))
BUSY = "450 File busy."
NO_SLOT = "450 Transfer slot unavailable; retry later."
MIB = 1024 * 1024


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def sha(data):
    return hashlib.sha256(data).hexdigest()


class FtpTest(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        os.makedirs(self.root + "/ux0/d")
        self.port = free_port()
        env = dict(os.environ, FTPTEST_ROOT=self.root, FTPTEST_PORT=str(self.port))
        self.server = subprocess.Popen([SERVER], env=env, stdin=subprocess.PIPE,
                                       stdout=subprocess.PIPE, text=True)
        self.assertEqual(self.server.stdout.readline(), "ready\n")
        self.clients = []

    def tearDown(self):
        for c in self.clients:
            c.close()
        self.server.stdin.close()
        # A sanitizer report or crash shows up as a non-zero exit status
        self.assertEqual(self.server.wait(timeout=20), 0)
        self.server.stdout.close()
        shutil.rmtree(self.root)

    def client(self):
        for _ in range(50):
            try:
                c = ftplib.FTP()
                c.connect("127.0.0.1", self.port, timeout=10)
                break
            except ConnectionRefusedError:
                time.sleep(0.05)
        c.login()
        c.voidcmd("TYPE I")
        self.clients.append(c)
        return c

    def path(self, name):
        return self.root + "/ux0/d/" + name

    def read(self, name):
        with open(self.path(name), "rb") as f:
            return f.read()

    def put(self, name, data):
        with open(self.path(name), "wb") as f:
            f.write(data)

    def hold(self, command):
        """Start a transfer and leave it open. Returns (client, data socket)."""
        c = self.client()
        return c, c.transfercmd(command)

    def finish(self, c, data):
        data.close()
        self.assertTrue(c.voidresp().startswith("226"))

    def refused(self, command, reply):
        c = self.client()
        with self.assertRaises(ftplib.error_temp) as caught:
            c.transfercmd(command)
        self.assertEqual(str(caught.exception), reply)
        c.voidcmd("NOOP")  # control connection survives

    def test_roundtrip(self):
        c = self.client()
        for size in (MIB, 8 * MIB):
            data = os.urandom(size)
            c.storbinary("STOR ux0:/d/r.bin", io.BytesIO(data))
            back = io.BytesIO()
            c.retrbinary("RETR ux0:/d/r.bin", back.write)
            self.assertEqual(sha(back.getvalue()), sha(data))
            self.assertEqual(sha(self.read("r.bin")), sha(data))

    def test_four_parallel_uploads_fifth_refused_then_slots_reusable(self):
        for _ in range(3):
            blobs = [os.urandom(MIB) for _ in range(4)]
            held = [self.hold("STOR ux0:/d/p%d" % i) for i in range(4)]
            self.refused("STOR ux0:/d/fifth", NO_SLOT)
            self.assertFalse(os.path.exists(self.path("fifth")))
            threads = [threading.Thread(target=d.sendall, args=(b,))
                       for (_, d), b in zip(held, blobs)]
            for t in threads:
                t.start()
            for t in threads:
                t.join()
            for c, d in held:
                self.finish(c, d)
            for i, blob in enumerate(blobs):
                self.assertEqual(sha(self.read("p%d" % i)), sha(blob))

    def test_writers_conflict_on_same_path_and_aliases(self):
        self.put("w.bin", b"original")
        c, d = self.hold("APPE ux0:/d/w.bin")
        for alias in ("ux0:/d/w.bin", "ux0:d/w.bin", "UX0:/D/W.BIN",
                      "ux0://d//w.bin", "ux0:/d/./w.bin", "ux0:/d/x/../w.bin",
                      "ux0:/../d/w.bin"):
            for verb in ("STOR", "APPE", "RETR"):
                with self.subTest(verb=verb, alias=alias):
                    self.refused("%s %s" % (verb, alias), BUSY)
        self.assertEqual(self.read("w.bin"), b"original")
        self.finish(c, d)
        self.client().storbinary("STOR ux0:/d/w.bin", io.BytesIO(b"new"))
        self.assertEqual(self.read("w.bin"), b"new")

    def test_parallel_alias_reads_block_writers(self):
        data = os.urandom(8 * MIB)
        self.put("s.bin", data)
        held = [self.hold("RETR " + p) for p in
                ("ux0:/d/s.bin", "ux0:d/s.bin", "ux0:/d/./s.bin")]
        self.refused("STOR ux0:/d/s.bin", BUSY)
        for c, d in held:
            got = io.BytesIO()
            while chunk := d.recv(65536):
                got.write(chunk)
            self.assertEqual(sha(got.getvalue()), sha(data))
            self.finish(c, d)
        self.assertEqual(sha(self.read("s.bin")), sha(data))

    def test_oversized_command_does_not_crash(self):
        c = self.client()
        for line in ("A" * 400, "B" * 2000):
            c.sock.sendall(line.encode() + b"\r\n")
            time.sleep(0.3)
        c.sock.settimeout(1)
        try:
            while c.sock.recv(4096):
                pass
        except socket.timeout:
            pass
        self.client().voidcmd("NOOP")

    def test_rest(self):
        self.put("o.bin", b"0123456789")
        c = self.client()
        back = io.BytesIO()
        c.retrbinary("RETR ux0:/d/o.bin", back.write, rest=4)
        self.assertEqual(back.getvalue(), b"456789")
        for bad in ("REST", "REST abc", "REST -1", "REST 1x", "REST 2147483648"):
            with self.subTest(bad=bad):
                with self.assertRaises(ftplib.error_perm) as caught:
                    c.sendcmd(bad)
                self.assertTrue(str(caught.exception).startswith("501"))
        self.assertTrue(c.sendcmd("REST 2147483647").startswith("350"))
        c.sendcmd("REST 0")

    def test_disk_full(self):
        c = self.client()
        for name in ("DISKFULL.bin", "CLOSEFAIL.bin"):
            with self.subTest(name=name):
                with self.assertRaises((ftplib.error_temp, ConnectionError)):
                    c.storbinary("STOR ux0:/d/" + name, io.BytesIO(os.urandom(MIB)))
                self.assertFalse(os.path.exists(self.path(name)))
                c = self.client()

    def test_disk_full_reply_and_append_keeps_data(self):
        self.put("DISKFULL.log", b"keep me")
        c, d = self.hold("APPE ux0:/d/DISKFULL.log")
        d.sendall(b"x" * 200000)
        d.close()
        with self.assertRaises(ftplib.error_temp) as caught:
            c.voidresp()
        self.assertEqual(str(caught.exception), "452 Insufficient storage space.")
        self.assertTrue(self.read("DISKFULL.log").startswith(b"keep me"))

    def test_aborted_upload_keeps_resumed_data_only(self):
        self.put("log", b"keep me")
        appending = self.hold("APPE ux0:/d/log")
        fresh = self.hold("STOR ux0:/d/fresh")
        for _, data in (appending, fresh):
            data.sendall(b"+more")
        for c, _ in (appending, fresh):  # stall until the data timeout
            with self.assertRaises(ftplib.error_temp) as caught:
                c.voidresp()
            self.assertTrue(str(caught.exception).startswith("426"))
        self.assertEqual(self.read("log"), b"keep me+more")
        self.assertFalse(os.path.exists(self.path("fresh")))

    def test_failed_data_connection_leaves_file_alone(self):
        self.put("k.bin", b"precious")
        c = self.client()
        c.sendcmd("PASV")  # never connect: accept times out
        with self.assertRaises(ftplib.error_temp) as caught:
            c.sendcmd("STOR ux0:/d/k.bin")
        self.assertTrue(str(caught.exception).startswith("425"))
        self.assertEqual(self.read("k.bin"), b"precious")

    def test_stalled_peers_release_their_slots(self):
        self.put("big", os.urandom(32 * MIB))
        stalled = [self.hold("STOR ux0:/d/stall%d" % i) for i in range(2)]
        stalled += [self.hold("RETR ux0:/d/big") for _ in range(2)]
        self.refused("RETR ux0:/d/big", NO_SLOT)
        time.sleep(3)  # data timeout is 1.5 s under the shim
        c = self.client()
        c.storbinary("STOR ux0:/d/after", io.BytesIO(b"ok"))
        self.assertEqual(self.read("after"), b"ok")

    def test_idle_control_connection_stays_open(self):
        c = self.client()
        time.sleep(3)
        c.voidcmd("NOOP")

    def test_list_and_restart_with_transfer_running(self):
        c = self.client()
        listing = []
        c.retrlines("LIST /ux0:/", listing.append)
        self.assertTrue(any(line.endswith(" d") for line in listing))
        held = self.hold("STOR ux0:/d/open")  # keep the data socket open
        self.server.stdin.write("restart\n")
        self.server.stdin.flush()
        self.assertEqual(self.server.stdout.readline(), "ready\n")
        # The interrupted upload must not be left behind as if it had completed
        self.assertFalse(os.path.exists(self.path("open")))
        held[1].close()
        self.client().storbinary("STOR ux0:/d/again", io.BytesIO(b"ok"))
        self.assertEqual(self.read("again"), b"ok")


if __name__ == "__main__":
    unittest.main()
