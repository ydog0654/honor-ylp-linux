#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Personalize a *new* offline root image and emit stage1 root pairing files.

No device paths, mounts, partition writes, or edits to the source image.
Only the owner may enter a login password. Never include the personalized
root in a release or shared build cache.
"""
import argparse
from hashlib import sha256
import getpass
import json
import os
from pathlib import Path
import re
import resource
import stat
import struct
import subprocess as sp
import tempfile
import uuid
import warnings

PROFILE = "/nix/var/nix/profiles/"
DAILY = "ylp-phase1-daily-square"
UNIT_DIR = "/usr/local/lib/systemd/"
MASKS = ["system-generators/systemd-gpt-auto-generator"] + [
    f"system/{name}.{kind}" for name in ("boot", "boot-efi", "efi")
    for kind in ("mount", "automount")]
SYSTEM = r"/nix/store/[a-z0-9]{32}-nixos-system-ylp-w00-[A-Za-z0-9.+_-]+"
PASSWORD = "/var/lib/ylp/user-password.hash"
PRIVATE_DIR = "/var/lib/ylp-private"


def require(ok, why):
    if not ok:
        raise ValueError(why)


def ordinary(path):
    path = Path(path).absolute()
    require(path == path.resolve(strict=True) and path.is_file(),
            "expected an ordinary, directly named file")
    return path


def run(*args, commands=None, pass_fds=()):
    # Never emit raw debugfs output, which could contain private data.
    p = sp.run(args, capture_output=True, input=commands, pass_fds=pass_fds,
               env={**os.environ, "LC_ALL": "C"})
    require(p.returncode == 0, f"{args[0]} failed")
    return p.stdout


def debug(image, op, path):
    return run("debugfs", "-R", op + " " + path, image)


def link(image, path):
    info = debug(image, "stat", path)
    require(b"Type: symlink" in info, f"missing link: {path}")
    fast = re.search(rb'^Fast link dest: "(.*)"$', info, re.M)
    return (fast[1] if fast else debug(image, "cat", path)).decode()


def geometry(image):
    with ordinary(image).open("rb") as f:
        f.seek(1024)
        sb = f.read(1024)
    require(len(sb) == 1024 and sb[56:58] == b"\x53\xef" and
            sb[120:136].rstrip(b"\0") == b"YLP-ROOTFS", "expected ext4 YLP-ROOTFS")
    blocks, = struct.unpack_from("<I", sb, 4)
    compat, incompat = struct.unpack_from("<II", sb, 92)
    journal, external = struct.unpack_from("<II", sb, 224)
    require(sb[24:28] == b"\x02\0\0\0" and sb[336:340] == bytes(4)
            and blocks * 4096 == image.stat().st_size, "expected exact 4 KiB block count")
    require(sb[58:60] == b"\x01\0" and compat & 4 and not incompat & 4 and
            journal and not external, "need clean ext4 with internal journal")
    return blocks, str(uuid.UUID(bytes=sb[104:120]))


def inspect(image, capacity):
    blocks, fs_uuid = geometry(image)
    require(image.stat().st_size <= capacity, "image exceeds target userdata")
    run("e2fsck", "-fn", image)
    for name in ("dev", "proc", "sys", "run"):
        require(b"Type: directory" in debug(image, "stat", "/" + name), name)
    require(b"Type: regular" in debug(image, "stat", "/etc/NIXOS"), "missing /etc/NIXOS")
    require(not debug(image, "stat", PROFILE + "ylp-stage2.current"), "unexpected stage2 selector")
    for name in ("system", DAILY):
        require(link(image, PROFILE + name) == name + "-1-link", name)
    top = link(image, PROFILE + "system-1-link")
    require(re.fullmatch(SYSTEM, top) and link(image, PROFILE + DAILY + "-1-link") == top,
            "first and daily anchor must match")
    systemd = link(image, top + "/systemd")
    require(re.fullmatch(r"/nix/store/[a-z0-9]{32}-[A-Za-z0-9.+_-]+", systemd),
            "missing systemd store path")
    elf = debug(image, "cat", systemd + "/lib/systemd/systemd")
    require(elf[:6] == b"\x7fELF\x02\x01" and elf[18:20] == b"\xb7\0",
            "expected ARM64 stage2")
    for name in MASKS:
        require(link(image, UNIT_DIR + name) == "/dev/null", name)
    init = top + "/init"
    meta = debug(image, "stat", init)
    require(re.search(rb"Type: regular\s+Mode:\s+0555\b", meta)
            and re.search(rb"User:\s+0\b", meta), "expected root-owned executable init")
    data = debug(image, "cat", init)
    require(data, "empty init")
    return {"ylp-system": top, "ylp-g1": top, "ylp-blocks": str(blocks),
            "ylp-fs-uuid": fs_uuid, "ylp-root.sha256": sha256(data).hexdigest() + "  " + init[1:]}


def private_input(path, pin, limit):
    require(re.fullmatch("[0-9a-f]{64}", pin), "expected independent SHA-256")
    path = ordinary(path)
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_NOCTTY)
    with os.fdopen(fd, "rb") as f:
        meta = os.fstat(f.fileno())
        require(stat.S_ISREG(meta.st_mode) and meta.st_uid == os.getuid() and
                stat.S_IMODE(meta.st_mode) in (0o400, 0o600) and
                0 < meta.st_size <= limit, "private input must be owner-only mode 0400/0600")
        data = f.read(limit + 1)
    require(len(data) == meta.st_size and sha256(data).hexdigest() == pin,
            "private input size or digest mismatch")
    return data


def sensor_snapshot(data):
    # Mirror published stage1/pd/service.c format, do not resolve names on host.
    require(len(data) >= 12 and data[:8] == b"YLPSPD3\0", "expected YLPSPD3 snapshot")
    count, = struct.unpack_from("<I", data, 8)
    require(1 <= count <= 512, "invalid sensor entry count")
    product = b"/proc/device-tree/honor_sensor_info/product_name"
    cfg = b"/vendor/etc/sensors/"
    base = b"/mnt/vendor/persist/sensors/registry/"
    names = set()
    pos = 12
    for _ in range(count):
        require(pos + 12 <= len(data), "truncated snapshot")
        length, size, _mtime = struct.unpack_from("<III", data, pos)
        pos += 12
        end = pos + length + size
        require(0 < length < 256 and 0 < size <= 65536 and end <= len(data), "invalid snapshot entry")
        name = data[pos:pos + length]
        require(name not in names and b".." not in name and
                re.fullmatch(rb"(?:/[A-Za-z0-9_.+-]+)+", name) and b"/./" not in name and
                not name.endswith(b"/.") and (name == product or name.startswith((cfg, base))),
                "invalid sensor entry name")
        if name == product:
            require(data[pos + length:end] == b"YLP\0", "wrong sensor product")
        names.add(name)
        pos = end
    require(pos == len(data) and {product, cfg+b"sns_reg_config", cfg+b"config/json.lst",
                                   base+b"parsed_file_list.csv"} <= names, "incomplete sensor snapshot")


def radio_record(data):
    # Only check format and public key pin. The driver verifies actual CID and
    # signature on the target device; a host check does not authorize reuse.
    require(len(data) == 813 and re.fullmatch(b"[A-F0-9]{12}", data[:12]) and
            int(data[:12], 16) != 0 and not int(data[:2], 16) & 3,
            "invalid MACBT record format")
    key_sha = "c36963f2168d9a57b2056fcbcd0608fadfe2a85dee62fccb4240a9ed94ee27e3"
    require(data[396:399] == b"16\0" and sha256(data[415:]).hexdigest() == key_sha,
            "invalid MACBT envelope/key")
    require(bytes(384) < data[12:396] < data[424:808], "invalid signature field")


def mode(meta, type_, perms):
    return (re.search(rb"Type: " + type_ + rb"\s+Mode:\s+" + perms + rb"\b", meta) and
            re.search(rb"User:\s+0\s+Group:\s+0\b", meta))


def inject(image, path, data):
    require(path in (PASSWORD, PRIVATE_DIR+"/board.bin", PRIVATE_DIR+"/ylp-macbt.bin"),
            "unexpected private destination")
    info = ordinary(image).stat()
    require(info.st_uid == os.getuid() and info.st_nlink == 1 and
            stat.S_IMODE(info.st_mode) == 0o600, "use a new owner-only regular image")
    require(not debug(image, "stat", path), "private destination exists")
    parent = str(Path(path).parent)
    for directory in ("/var", "/var/lib"):
        require(mode(debug(image, "stat", directory), b"directory", rb"0[0-7][0145][0145]"),
                "expected root-owned system directories")
    meta = debug(image, "stat", parent)
    require(not meta or mode(meta, b"directory", b"0700"), "insecure private directory")
    commands = [] if meta else [f"mkdir {parent}", f"set_inode_field {parent} uid 0",
                               f"set_inode_field {parent} gid 0", f"set_inode_field {parent} mode 040700"]
    with os.fdopen(os.memfd_create("ylp-local"), "w+b") as stream:
        stream.write(data)
        stream.seek(0)
        fd = stream.fileno()
        commands += [f"write /proc/self/fd/{fd} {path}", f"set_inode_field {path} uid 0",
                     f"set_inode_field {path} gid 0", f"set_inode_field {path} mode 0100600"]
        run("debugfs", "-w", "-f", "-", image, commands=("\n".join(commands)+"\n").encode(),
            pass_fds=(fd,))
    require(mode(debug(image, "stat", parent), b"directory", b"0700") and
            mode(debug(image, "stat", path), b"regular", b"0600") and
            debug(image, "cat", path) == data, "private input readback mismatch")


def enter_password():
    # Do not permit getpass to echo or fall back to non-interactive input.
    with warnings.catch_warnings():
        warnings.simplefilter("error", getpass.GetPassWarning)
        a = getpass.getpass("Local password: ")
        b = getpass.getpass("Confirm password: ")
    raw = a.encode("utf-8")
    require(a == b and raw.strip() and len(raw) <= 256 and
            not any(x in raw for x in (b"\n", b"\r", b"\0")), "invalid or mismatched password")
    out = run("openssl", "passwd", "-6", "-stdin", commands=raw+b"\n")
    require(re.fullmatch(rb"\$6\$[./a-zA-Z0-9]{1,16}\$[./a-zA-Z0-9]{86}\n", out),
            "password hash generation failed")
    return out


def finalize(base, out, capacity, reserve_mib, sensor=None, radio=None, password_prompt=enter_password):
    base = ordinary(base)
    out = Path(out).absolute()
    require(out == out.resolve() and not os.path.lexists(out) and
            not any((p/".git").exists() for p in out.parents), "output must be a new path outside Git")
    parent = out.parent
    require(parent.is_dir() and parent.stat().st_uid == os.getuid() and
            stat.S_IMODE(parent.stat().st_mode) == 0o700, "use a private parent directory (0700)")
    require(type(capacity) is int and capacity > 0 and capacity % 4096 == 0 and
            type(reserve_mib) is int and reserve_mib >= 0, "invalid userdata capacity/reserve")
    before = inspect(base, capacity)
    expected_size = int(before["ylp-blocks"])*4096 + reserve_mib*(1 << 20)
    require(expected_size <= capacity, "root and reserve exceed target userdata")
    settings = json.loads(debug(base, "cat", "/etc/nixos/settings.json"))
    require(type(settings["password"]) is bool and
            (settings["password"] or settings["ssh_key"]) and
            (settings["profile"] != "gnome" or settings["password"]), "invalid login profile")
    require(radio is None or settings["network"] == "dhcp", "radio requested for offline profile")
    if "daily" in settings.get("components", []):
        require(sensor is not None, "daily profile requires this device's validated sensor snapshot")
        require(settings["network"] != "dhcp" or radio is not None,
                "daily DHCP profile requires this device's validated MACBT record")
    if sensor is not None:
        sensor_snapshot(sensor)
    if radio is not None:
        radio_record(radio)
    with tempfile.TemporaryDirectory(prefix=".private-", dir=parent) as tmp:
        stage = Path(tmp)
        image = stage / "rootfs.ext4"
        run("cp", "--reflink=auto", "--sparse=always", "--", base, image)
        image.chmod(0o600)
        if reserve_mib:
            with image.open("r+b") as f:
                f.truncate(expected_size)
            run("resize2fs", image)
        if settings["password"]:
            inject(image, PASSWORD, password_prompt())
        else:
            require(not debug(image, "stat", PASSWORD), "unexpected password hash")
        if sensor is not None:
            inject(image, PRIVATE_DIR+"/board.bin", sensor)
        if radio is not None:
            inject(image, PRIVATE_DIR+"/ylp-macbt.bin", radio)
        fields = inspect(image, capacity)
        require(fields["ylp-system"] == before["ylp-system"] and image.stat().st_size == expected_size,
                "root pairing changed")
        for name, content in fields.items():
            p = stage/name
            p.write_text(content+"\n")
            p.chmod(0o600)
        out.mkdir(mode=0o700)
        created = []
        try:
            for src in stage.iterdir():
                os.link(src, out/src.name)
                created.append(out/src.name)
        except OSError:
            for p in created:
                p.unlink()
            out.rmdir()
            raise
    # Do not print owner-specific paths, UUIDs, hashes, keys or other metadata.
    print("Created private root and five stage1 pairing files; keep outside Git.")


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    os.umask(0o077)
    p = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    p.add_argument("base", type=Path, help="unpersonalized regular file from Nix rootfs build")
    p.add_argument("output", type=Path, help="new output directory in an owner-only parent")
    p.add_argument("--userdata-bytes", type=int, required=True, help="verified target partition capacity")
    p.add_argument("--reserve-mib", type=int, default=1024, help="additional space in ordinary root file")
    p.add_argument("--sensor-snapshot", type=Path)
    p.add_argument("--sensor-sha256")
    p.add_argument("--radio-record", type=Path)
    p.add_argument("--radio-sha256")
    args = p.parse_args()
    for path, pin in ((args.sensor_snapshot, args.sensor_sha256), (args.radio_record, args.radio_sha256)):
        require((path is None) == (pin is None), "provide both private input and independent digest")
    sensor = private_input(args.sensor_snapshot, args.sensor_sha256, 8 << 20) if args.sensor_snapshot else None
    radio = private_input(args.radio_record, args.radio_sha256, 813) if args.radio_record else None
    finalize(args.base, args.output, args.userdata_bytes, args.reserve_mib, sensor, radio)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, EOFError, RuntimeError, getpass.GetPassWarning, KeyError,
            struct.error) as exc:
        # Errors from private data are never interpolated above.
        raise SystemExit("root preparation failed: " + (str(exc) if isinstance(exc, ValueError) else "invalid local input"))
