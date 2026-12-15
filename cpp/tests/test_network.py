#!/usr/bin/env python3
"""Network robustness of the native engine (1.1.0): the phone finds its
server again after the address changed (new Wi-Fi, the Android phone's
hotspot, a new address from the router), and a connection that drops part
way through is resumed in the same sync.

Runs the C++ engine through rssync_cli ("sync --robust 1" is rs_sync_folder,
what the Symbian app runs; "locate" is rs_locate) against the real
pc/retrosyncd.py on 127.0.0.1. RS_FAKE_NET="addr,mask,gateway" stands in for
the phone's Wi-Fi details (the gateway of a hotspot client is the Android
phone). Run:  sh cpp/tests/run.sh
"""

import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
NATIVE = os.path.dirname(HERE)
ROOT = os.path.dirname(NATIVE)
sys.path.insert(0, os.path.join(ROOT, "pc"))

import retrosyncd  # noqa: E402

CLI = os.environ.get("RSSYNC_CLI", os.path.join(NATIVE, "build", "rssync_cli"))
KEY = "0123456789abcdef0123456789abcdef"
OTHER_KEY = "fedcba9876543210fedcba9876543210"
DEVICE = "test-phone-1"


def free_port(kind=socket.SOCK_STREAM):
    s = socket.socket(socket.AF_INET, kind)
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def run_cli(args, env=None, timeout=120):
    e = dict(os.environ)
    e.pop("RS_FAKE_NET", None)
    if env:
        e.update(env)
    t0 = time.time()
    p = subprocess.run([CLI] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       timeout=timeout, env=e)
    return p.returncode, p.stdout.decode("utf-8", "surrogateescape"), time.time() - t0


class Server(object):
    """retrosyncd on 127.0.0.1, optionally answering discovery."""

    def __init__(self, tmp, name="test-pc", key=KEY, discovery_port=None):
        self.root = os.path.join(tmp, name, "photos")
        os.makedirs(self.root)
        cfg = retrosyncd.Config(None)
        cfg.name = name
        cfg.bind = "127.0.0.1"
        cfg.state_dir = os.path.join(tmp, name, "state")
        cfg.devices = {DEVICE: key}
        cfg.folders = [retrosyncd.Folder("photos", self.root, DEVICE, "twoway", [],
                                         os.path.join(cfg.state_dir, "folders", "photos"))]
        self.log = retrosyncd.Log("", echo=False)
        self.srv = retrosyncd.Server(("127.0.0.1", 0), cfg, self.log)
        self.port = self.srv.server_address[1]
        cfg.port = self.port
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.disc = None
        if discovery_port:
            cfg.discovery_port = discovery_port
            self.disc = retrosyncd.Discovery(cfg, self.log)
            self.disc.start()
            time.sleep(0.2)

    def close(self):
        if self.disc:
            self.disc.stop = True
        self.srv.shutdown()
        self.srv.server_close()


class Cutter(object):
    """A TCP relay in front of the server that cuts the first connection
    after `cut` bytes from the server (Wi-Fi dropping mid-transfer); later
    connections pass through whole."""

    def __init__(self, target_port, cut):
        self.target = target_port
        self.cut = cut
        self.conns = 0
        self.ls = socket.socket()
        self.ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.ls.bind(("127.0.0.1", 0))
        self.ls.listen(8)
        self.port = self.ls.getsockname()[1]
        self.stop = False
        threading.Thread(target=self.loop, daemon=True).start()

    def loop(self):
        while not self.stop:
            try:
                c, _ = self.ls.accept()
            except OSError:
                return
            self.conns += 1
            limit = self.cut if self.conns == 1 else None
            threading.Thread(target=self.relay, args=(c, limit), daemon=True).start()

    def relay(self, c, limit):
        s = socket.create_connection(("127.0.0.1", self.target))
        done = threading.Event()

        def pump(a, b, lim):
            n = 0
            try:
                while True:
                    d = a.recv(16384)
                    if not d:
                        break
                    if lim is not None and n + len(d) >= lim:
                        b.sendall(d[:max(0, lim - n)])
                        break
                    n += len(d)
                    b.sendall(d)
            except OSError:
                pass
            done.set()

        threading.Thread(target=pump, args=(c, s, None), daemon=True).start()
        threading.Thread(target=pump, args=(s, c, limit), daemon=True).start()
        done.wait()
        for x in (c, s):
            try:
                x.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            x.close()

    def close(self):
        self.stop = True
        self.ls.close()


class Net(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="retrosync-net-")
        self.phone = os.path.join(self.tmp, "phone", "photos")
        os.makedirs(self.phone)
        self.state = os.path.join(self.tmp, "phone", "native-data")
        self.servers = []

    def tearDown(self):
        for s in self.servers:
            s.close()
        shutil.rmtree(self.tmp, ignore_errors=True)

    def server(self, **kw):
        s = Server(self.tmp, **kw)
        self.servers.append(s)
        return s

    def sync(self, host, port, name="", dport=None, env=None, quick=3):
        args = ["sync", "--robust", "1", "--host", host, "--port", str(port), "--key", KEY,
                "--device", DEVICE, "--folder", "photos", "--local", self.phone,
                "--state", self.state, "--name", name, "--quick", str(quick),
                "--dport", str(dport or free_port(socket.SOCK_DGRAM))]
        code, out, took = run_cli(args, env=env)
        target = None
        for line in out.splitlines():
            if line.startswith("TARGET "):
                h, p, moved = line.split(" ")[1:]
                target = (h, int(p), moved == "1")
        return code, out, target, took

    def put(self, root, rel, data):
        p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)

    def read(self, root, rel):
        with open(os.path.join(root, rel), "rb") as f:
            return f.read()

    # ---- the saved address still works

    def test_saved_address_is_used_as_is(self):
        srv = self.server()
        self.put(srv.root, "a.jpg", b"A" * 1000)
        code, out, target, _ = self.sync("127.0.0.1", srv.port, "test-pc")
        self.assertEqual(code, 0, out)
        self.assertEqual(target, ("127.0.0.1", srv.port, False))
        self.assertEqual(self.read(self.phone, "a.jpg"), b"A" * 1000)

    # ---- the server moved

    def test_moved_server_is_found_by_discovery(self):
        dport = free_port(socket.SOCK_DGRAM)
        srv = self.server(discovery_port=dport)
        self.put(srv.root, "a.jpg", b"B" * 5000)
        dead = free_port()                      # the old address: nothing there now
        code, out, target, _ = self.sync("127.0.0.1", dead, "test-pc", dport=dport,
                                         env={"RS_FAKE_NET": "127.0.0.1,255.0.0.0,"})
        self.assertEqual(code, 0, out)
        self.assertEqual(target, ("127.0.0.1", srv.port, True))
        self.assertEqual(self.read(self.phone, "a.jpg"), b"B" * 5000)

    def test_hotspot_gateway_is_tried_when_discovery_is_blocked(self):
        # the Nokia on the Android phone's hotspot: no discovery answer, but
        # the gateway is the Android phone (here 127.0.0.1, the saved address
        # 127.0.0.2 is the router of the old Wi-Fi)
        srv = self.server()
        self.put(srv.root, "b.jpg", b"C" * 3000)
        code, out, target, _ = self.sync("127.0.0.2", srv.port, "test-pc",
                                         env={"RS_FAKE_NET": "127.0.0.9,255.255.255.0,127.0.0.1"})
        self.assertEqual(code, 0, out)
        self.assertEqual(target, ("127.0.0.1", srv.port, True))
        self.assertEqual(self.read(self.phone, "b.jpg"), b"C" * 3000)

    def test_saved_address_on_another_network_is_not_waited_for(self):
        # the 808 moved from the home Wi-Fi (saved 192.168.1.23) to the Android
        # phone's hotspot: the old address is not on this network, so the
        # phone looks for the server at once instead of waiting for the old
        # address to time out (30 s here), and finds it at the gateway
        srv = self.server()
        self.put(srv.root, "h.jpg", b"H" * 2000)
        code, out, target, took = self.sync("192.168.1.23", srv.port, "test-pc", quick=30,
                                            env={"RS_FAKE_NET": "127.0.0.9,255.255.255.0,127.0.0.1"})
        self.assertEqual(code, 0, out)
        self.assertEqual(target, ("127.0.0.1", srv.port, True))
        self.assertEqual(self.read(self.phone, "h.jpg"), b"H" * 2000)
        self.assertLess(took, 15)

    def test_a_server_with_another_key_is_not_taken(self):
        dport = free_port(socket.SOCK_DGRAM)
        decoy = self.server(name="neighbour", key=OTHER_KEY, discovery_port=dport)
        real = self.server(name="mine")
        self.put(real.root, "c.jpg", b"D" * 100)
        code, out, target, _ = self.sync("127.0.0.2", real.port, "mine", dport=dport,
                                         env={"RS_FAKE_NET": "127.0.0.9,255.255.255.0,127.0.0.1"})
        self.assertEqual(code, 0, out)
        self.assertEqual(target[:2], ("127.0.0.1", real.port))
        self.assertNotEqual(target[1], decoy.port)
        self.assertEqual(self.read(self.phone, "c.jpg"), b"D" * 100)
        self.assertEqual(os.listdir(decoy.root), [])

    def test_only_another_server_says_why(self):
        dport = free_port(socket.SOCK_DGRAM)
        self.server(name="neighbour", key=OTHER_KEY, discovery_port=dport)
        code, out, target, _ = self.sync("127.0.0.1", free_port(), "mine", dport=dport,
                                         env={"RS_FAKE_NET": "127.0.0.1,255.0.0.0,"})
        self.assertEqual(code, 2, out)
        self.assertIn("cannot find mine on this network", out)
        self.assertIn("said", out)
        self.assertFalse(target[2])

    def test_nothing_found_fails_quickly_and_keeps_the_address(self):
        dead = free_port()
        code, out, target, took = self.sync("127.0.0.1", dead, "mine",
                                            env={"RS_FAKE_NET": "127.0.0.1,255.0.0.0,"})
        self.assertEqual(code, 2, out)
        self.assertIn("cannot find mine on this network", out)
        self.assertEqual(target, ("127.0.0.1", dead, False))
        self.assertLess(took, 20)

    def test_locate_prefers_the_saved_name(self):
        dport = free_port(socket.SOCK_DGRAM)
        a = self.server(name="alpha", discovery_port=dport)
        code, out, _ = run_cli(["locate", "--host", "127.0.0.2", "--port", "1", "--key", KEY,
                                "--device", DEVICE, "--folder", "photos", "--name", "alpha",
                                "--dport", str(dport)],
                               env={"RS_FAKE_NET": "127.0.0.1,255.0.0.0,"})
        self.assertEqual(code, 0, out)
        self.assertEqual(out.split()[:3], ["FOUND", "127.0.0.1", str(a.port)])
        self.assertIn("alpha", out)

    # ---- the connection drops part way

    def test_dropped_connection_is_resumed_in_the_same_sync(self):
        srv = self.server()
        big = os.urandom(600 * 1024)
        self.put(srv.root, "video.mp4", big)
        self.put(srv.root, "z.txt", b"after the big one")
        cut = Cutter(srv.port, 250 * 1024)
        try:
            code, out, target, _ = self.sync("127.0.0.1", cut.port, "test-pc")
        finally:
            cut.close()
        self.assertEqual(code, 0, out)
        self.assertGreaterEqual(cut.conns, 2, "no second connection")
        self.assertEqual(self.read(self.phone, "video.mp4"), big)
        self.assertEqual(self.read(self.phone, "z.txt"), b"after the big one")
        self.assertIn("STATS 0 2 ", out)          # both files counted once, over both runs
        self.assertFalse(target[2])


class Bcast(unittest.TestCase):
    def test_broadcast_addresses(self):
        code, out, _ = run_cli(["bcast", "192.168.43.17", "255.255.255.0",
                                "10.1.2.3", "255.255.0.0",
                                "172.20.10.2", "255.255.255.240",
                                "192.168.1.5", "255.0.255.0",
                                "192.168.1.5", "",
                                "1.2.3", "255.255.255.0",
                                "192.168.1.5", "255.255.255.255"])
        self.assertEqual(out.splitlines(), ["192.168.43.255", "10.1.255.255", "172.20.10.15",
                                            "-", "-", "-", "-"])


class SavedWifi(unittest.TestCase):
    """The phone keeps every Wi-Fi access point that worked (home, the
    Android phone's hotspot, a friend's), the last used first, and tries
    them all before it asks."""

    def roundtrip(self, text, *use):
        tmp = tempfile.mkdtemp()
        try:
            a = os.path.join(tmp, "a.txt")
            b = os.path.join(tmp, "b.txt")
            with open(a, "w") as f:
                f.write("server = 192.168.1.23\nport = 8388\ndevice = n808\nname = n808\n"
                        "key = %s\n%s\n[folder:photos]\nlocal = E:\\Images\n"
                        "mode = twoway\nignores = \n" % (KEY, text))
            code, out, _ = run_cli(["config", a, b] + [str(x) for x in use])
            self.assertEqual(code, 0, out)
            with open(b) as f:
                saved = f.read()
            code, again, _ = run_cli(["config", b, os.path.join(tmp, "c.txt")])
            self.assertEqual(code, 0, again)
            return out, saved, again
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    def test_old_single_access_point_is_kept(self):
        out, saved, _ = self.roundtrip("iap = 7")
        self.assertIn("iaps=7\n", out)
        self.assertIn("iap = 7\n", saved)
        self.assertNotIn("iaps", saved)

    def test_new_network_goes_first_and_old_ones_stay(self):
        out, saved, again = self.roundtrip("iap = 7", 12, 3, 12)
        self.assertIn("iap=12\niaps=12,3,7\n", out)
        self.assertIn("iap = 12\niaps = 12,3,7\n", saved)
        self.assertIn("iaps=12,3,7\n", again)

    def test_list_is_capped_and_bad_entries_dropped(self):
        out, _, _ = self.roundtrip("iaps = 1, 2,x,2,-4, 3", 4, 5, 6, 7)
        self.assertIn("iaps=7,6,5,4,1,2\n", out)

    def test_forget(self):
        out, saved, _ = self.roundtrip("iaps = 1,2", "forget")
        self.assertNotIn("iap", saved)
        self.assertNotIn("iaps=", out)


if __name__ == "__main__":
    unittest.main()
