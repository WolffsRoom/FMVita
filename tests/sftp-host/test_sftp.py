#!/usr/bin/env python3
"""Drives the host build of libsftpvita with the OpenSSH sftp client."""
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest

SERVER = None


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class SftpTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.root = os.path.join(self.tmp, "vita")
        self.local = os.path.join(self.tmp, "local")
        for d in (self.root + "/ux0/data", self.root + "/ur0", self.local):
            os.makedirs(d)
        self.port = free_port()
        self.server = subprocess.Popen(
            [SERVER, str(self.port), self.tmp], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
            env=dict(os.environ, FTPTEST_ROOT=self.root))
        ready = self.server.stdout.readline().split()
        self.assertEqual(ready[0], "ready")
        self.password, self.fingerprint = ready[1], ready[2]

    def tearDown(self):
        self.server.stdin.close()
        self.assertEqual(self.server.wait(timeout=20), 0)
        self.server.stdout.close()
        shutil.rmtree(self.tmp)

    def command(self, password):
        askpass = os.path.join(self.tmp, "askpass")
        with open(askpass, "w") as f:
            f.write("#!/bin/sh\necho '%s'\n" % password)
        os.chmod(askpass, 0o700)
        env = dict(os.environ, SSH_ASKPASS=askpass, SSH_ASKPASS_REQUIRE="force")
        args = ["sftp", "-F", "/dev/null", "-P", str(self.port),
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "PubkeyAuthentication=no", "-o", "NumberOfPasswordPrompts=1",
                "vita@127.0.0.1"]
        return args, env

    def sftp(self, *batch, password=None):
        args, env = self.command(password or self.password)
        # Batch mode makes any failed command fail the run. It would also switch
        # off password prompts unless BatchMode is set first.
        args[1:1] = ["-o", "BatchMode=no", "-b", "-"]
        return subprocess.run(args, env=env, input="".join(c + "\n" for c in batch),
                              capture_output=True, text=True, timeout=60,
                              start_new_session=True)

    def local_file(self, name, size):
        path = os.path.join(self.local, name)
        with open(path, "wb") as f:
            f.write(os.urandom(size))
        return path

    def read(self, path):
        with open(path, "rb") as f:
            return f.read()

    def vita(self, path):
        return os.path.join(self.root, path)

    def test_round_trip_of_a_large_file(self):
        src = self.local_file("big", 5 * 1024 * 1024 + 123)
        back = os.path.join(self.local, "back")
        r = self.sftp("put %s /ux0:/data/big" % src, "get /ux0:/data/big %s" % back)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.read(self.vita("ux0/data/big")), self.read(src))
        self.assertEqual(self.read(back), self.read(src))

    def test_listing_devices_and_folders(self):
        open(self.vita("ux0/data/hello.txt"), "w").close()
        r = self.sftp("ls -1 /", "cd /ux0:", "ls -1 data", "cd data", "pwd")
        self.assertIn("ux0:", r.stdout, r.stderr)
        self.assertIn("ur0:", r.stdout)
        self.assertIn("hello.txt", r.stdout)
        self.assertIn("/ux0:/data", r.stdout)

    def test_folders_rename_overwrite_delete(self):
        src = self.local_file("a", 10)
        other = self.local_file("b", 20)
        r = self.sftp("mkdir /ux0:/data/d", "put %s /ux0:/data/d/a" % src,
                      "put %s /ux0:/data/d/b" % other,
                      "rename /ux0:/data/d/b /ux0:/data/d/a")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(os.listdir(self.vita("ux0/data/d")), ["a"])
        self.assertEqual(self.read(self.vita("ux0/data/d/a")), self.read(other))
        r = self.sftp("rm /ux0:/data/d/a", "rmdir /ux0:/data/d")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(os.listdir(self.vita("ux0/data")), [])

    def test_shorter_upload_truncates_and_resume_appends(self):
        long, short = self.local_file("long", 100000), self.local_file("short", 10)
        r = self.sftp("put %s /ux0:/data/f" % long, "put %s /ux0:/data/f" % short)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.read(self.vita("ux0/data/f")), self.read(short))
        with open(self.vita("ux0/data/f"), "wb") as f:
            f.write(self.read(long)[:40000])
        r = self.sftp("reput %s /ux0:/data/f" % long)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.read(self.vita("ux0/data/f")), self.read(long))

    def test_cannot_leave_the_devices(self):
        with open(os.path.join(self.tmp, "secret"), "w") as f:
            f.write("x")
        stolen = os.path.join(self.local, "stolen")
        for path in ("/../secret", "/ux0:/../../secret", "/ux0:/data/../../../secret",
                     "/nope:/secret", "/etc/passwd"):
            r = self.sftp("get %s %s" % (path, stolen))
            self.assertNotEqual(r.returncode, 0, path)
            self.assertFalse(os.path.exists(stolen), path)

    def test_full_disk_is_reported(self):
        src = self.local_file("src", 300000)
        r = self.sftp("put %s /ux0:/data/DISKFULL" % src)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("Failure", r.stderr + r.stdout)

    def test_failing_close_is_reported(self):
        src = self.local_file("src", 1000)
        r = self.sftp("put %s /ux0:/data/CLOSEFAIL" % src)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("Failure", r.stderr + r.stdout)

    def test_wrong_password_is_refused(self):
        r = self.sftp("ls /", password="wrongwrong")
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("Permission denied", r.stderr)

    def test_password_and_host_key_survive_a_restart(self):
        self.server.stdin.write("\n")
        self.server.stdin.flush()
        again = self.server.stdout.readline().split()
        self.assertEqual(again[1:], [self.password, self.fingerprint])

    def test_two_clients_and_stopping_with_one_connected(self):
        args, env = self.command(self.password)
        idle = subprocess.Popen(args, env=env, stdin=subprocess.PIPE,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                start_new_session=True)
        time.sleep(1)
        r = self.sftp("ls /")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.server.stdin.close()
        self.assertEqual(self.server.wait(timeout=20), 0)
        idle.stdin.close()
        idle.wait(timeout=20)
        self.server.stdin = open(os.devnull, "w")

    def test_abrupt_close_then_restart(self):
        """Crashed the server on the Vita: the channel was used after sftp_free()."""
        for _ in range(3):
            for _ in range(3):
                r = subprocess.run([os.environ["ABRUPT_CLIENT"], str(self.port), self.password],
                                   capture_output=True, timeout=60)
                self.assertEqual(r.returncode, 0, r.stderr)
            self.server.stdin.write("\n")
            self.server.stdin.flush()
            self.assertTrue(self.server.stdout.readline().startswith("ready"))

    def test_fast_cipher_wins_over_the_client_preference(self):
        args, env = self.command(self.password)
        args[1:1] = ["-v", "-o", "BatchMode=no", "-b", "-", "-o",
                     "Ciphers=aes256-gcm@openssh.com,chacha20-poly1305@openssh.com,"
                     "aes256-ctr,aes128-gcm@openssh.com,aes128-ctr"]
        r = subprocess.run(args, env=env, input="ls /\n", capture_output=True,
                           text=True, timeout=60, start_new_session=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("cipher: aes128-gcm@openssh.com", r.stderr)


if __name__ == "__main__":
    SERVER = sys.argv.pop(1)
    unittest.main()
