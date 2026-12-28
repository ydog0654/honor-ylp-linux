# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the finalizer exclusively on fresh synthetic ordinary ext4 files."""
from hashlib import sha256
import json
from pathlib import Path
import subprocess as sp
import struct
import tempfile
import unittest

import finalize as f


class OfflineRoot(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.base = self.root/"base.ext4"
        self.top = "/nix/store/" + "0"*32 + "-nixos-system-ylp-w00-test"
        tree = self.root/"tree"
        for name in ["etc/nixos", "dev", "proc", "run", "sys", "var/lib/ylp",
                     "nix/var/nix/profiles", self.top[1:],
                     "usr/local/lib/systemd/system-generators", "usr/local/lib/systemd/system"]:
            (tree/name).mkdir(parents=True)
        (tree/"var/lib/ylp").chmod(0o700)
        (tree/"etc/NIXOS").touch()
        (tree/"etc/nixos/settings.json").write_text(json.dumps({
            "profile": "minimal", "network": "offline", "password": True, "ssh_key": None}))
        for name in ("system",f.DAILY):
            (tree/"nix/var/nix/profiles"/(name+"-1-link")).symlink_to(self.top)
            (tree/"nix/var/nix/profiles"/name).symlink_to(name+"-1-link")
        for name in f.MASKS:
            (tree/f.UNIT_DIR[1:]/name).symlink_to("/dev/null")
        init = tree/self.top[1:]/"init"
        init.write_bytes(b"fixture")
        init.chmod(0o555)
        systemd = "/nix/store/"+"1"*32+"-systemd-262"
        (tree/self.top[1:]/"systemd").symlink_to(systemd)
        binary = tree/systemd[1:]/"lib/systemd/systemd"
        binary.parent.mkdir(parents=True)
        binary.write_bytes(b"\x7fELF\x02\x01"+bytes(12)+b"\xb7\0")
        self.base.touch()
        sp.run(["mke2fs","-q","-F","-t","ext4","-b4096","-L","YLP-ROOTFS",
                "-d",tree,self.base,"8192"], check=True)
        for path in (self.top+"/init", "/var", "/var/lib","/var/lib/ylp"):
            f.run("debugfs","-w","-R","set_inode_field "+path+" uid 0",self.base)
            f.run("debugfs","-w","-R","set_inode_field "+path+" gid 0",self.base)
        self.out = self.root/"new"
        self.capacity = 128 << 20

    def dummy(self):
        # This is not an actual password or hash from any person.
        return b"$6$fixture$"+b"."*86+b"\n"

    def test_private_copy_and_pairing(self):
        before = sha256(self.base.read_bytes()).hexdigest()
        f.finalize(self.base, self.out, self.capacity, 16, password_prompt=self.dummy)
        pair = f.inspect(self.out/"rootfs.ext4", self.capacity)
        self.assertEqual(pair["ylp-system"], self.top)
        self.assertEqual(pair["ylp-blocks"], "12288")
        self.assertEqual(pair["ylp-root.sha256"], sha256(b"fixture").hexdigest()+"  "+self.top[1:]+"/init")
        self.assertEqual(f.debug(self.out/"rootfs.ext4","cat",f.PASSWORD), self.dummy())
        for name,data in pair.items():
            self.assertEqual((self.out/name).read_text(), data+"\n")
            self.assertEqual((self.out/name).stat().st_mode & 0o777, 0o600)
        self.assertEqual(sha256(self.base.read_bytes()).hexdigest(), before)
        self.assertFalse(f.debug(self.base,"stat",f.PASSWORD))
        with self.assertRaisesRegex(ValueError,"new path"):
            f.finalize(self.base,self.out,self.capacity,0,password_prompt=self.dummy)

    def test_daily_requires_local_inputs(self):
        path = self.root/"daily-settings.json"
        path.write_text(json.dumps({"profile": "gnome", "network": "dhcp",
                                    "password": True, "ssh_key": None,
                                    "components": ["daily"]}))
        f.run("debugfs", "-w", "-R", "rm /etc/nixos/settings.json", self.base)
        f.run("debugfs", "-w", "-R", f"write {path} /etc/nixos/settings.json", self.base)
        with self.assertRaisesRegex(ValueError, "sensor snapshot"):
            f.finalize(self.base, self.out, self.capacity, 0, password_prompt=self.dummy)
        entries = {b"/proc/device-tree/honor_sensor_info/product_name":b"YLP\0",
                   b"/vendor/etc/sensors/sns_reg_config":b"x",
                   b"/vendor/etc/sensors/config/json.lst":b"x",
                   b"/mnt/vendor/persist/sensors/registry/parsed_file_list.csv":b"x"}
        sensor = b"YLPSPD3\0"+struct.pack("<I", len(entries))+b"".join(
            struct.pack("<III",len(k),len(v),0)+k+v for k,v in entries.items())
        with self.assertRaisesRegex(ValueError, "MACBT"):
            f.finalize(self.base, self.out, self.capacity, 0, sensor=sensor, password_prompt=self.dummy)
        self.assertFalse(self.out.exists())

    def test_invalid_and_too_small(self):
        with self.assertRaisesRegex(ValueError,"exceed"):
            f.finalize(self.base,self.out,self.capacity,128,password_prompt=self.dummy)
        alias=self.root/"alias"
        alias.symlink_to(self.base)
        with self.assertRaisesRegex(ValueError,"ordinary"):
            f.finalize(alias,self.out,self.capacity,0,password_prompt=self.dummy)
        with self.assertRaisesRegex(ValueError,"ordinary"):
            f.finalize(Path("/dev/null"),self.out,self.capacity,0,password_prompt=self.dummy)
        with self.assertRaisesRegex(ValueError,"snapshot"):
            f.finalize(self.base,self.out,self.capacity,0,sensor=b"bad",password_prompt=self.dummy)
        self.assertFalse(self.out.exists())


if __name__=="__main__":
    unittest.main()
