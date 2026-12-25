#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""YLP development controller. Closing the fd returns ownership to manual brightness."""
import argparse
import errno
import json
import math
import os
import signal
import struct
import sys
from dataclasses import dataclass

DEVICE = "/dev/ylp-cabl"
SAMPLE = struct.Struct("<Q4I256I4I")
COMMAND = struct.Struct("<Q4I256H")
FLOORS = {"Low": 972, "Medium": 870, "High": 716}
HALF = 1600 * 2136


@dataclass
class Frame:
    ns: int
    hz: int
    pixels: tuple
    bins: tuple
    request: int
    actual: int
    scale: int
    vlut: int

    @classmethod
    def read(cls, fd):
        ns, version, hz, left, right, *data = SAMPLE.unpack(os.read(fd, SAMPLE.size))
        if version != 1 or not ns or hz not in (120, 165):
            raise ValueError("unsupported CABL sample")
        return cls(ns, hz, (left, right), tuple(data[:256]), *data[256:])


def minimum(request, floor):
    level = request * 1024 // 4095
    return min(1024, max(floor, math.ceil(124 * 1024 / level))) if level else 1024


def target(frame, mode):
    floor = minimum(frame.request, FLOORS.get(mode, 972))
    if mode == "Identity":
        return 1024
    if mode == "Mild":
        return max(floor, 1000)
    # Preserve the 99th percentile in linear light. A white page stays neutral.
    tail = 0
    for i in range(255, -1, -1):
        tail += frame.bins[i]
        if tail * 100 > 2 * HALF:
            return max(floor, math.ceil(1024 * (i / 255) ** 2.2))
    raise ValueError("empty histogram")


def curve(scale):
    # C1 shoulder: join the gain line at 78% output, pin white exactly.
    gain = (1024 / scale) ** (1 / 2.2)
    knee = .78 / gain
    exponent = gain * (1 - knee) / .22
    for i in range(256):
        x = i / 255
        y = gain * x if x <= knee else 1 - .22 * ((1 - x) / (1 - knee)) ** exponent
        yield round(1023 * y)


class Policy:
    def __init__(self, mode):
        self.mode = mode
        self.last = 0

    def step(self, frame):
        if frame.pixels != (HALF, HALF) or sum(frame.bins) != 2 * HALF:
            raise ValueError(f"invalid half-frame counts: {frame.pixels}")
        goal = target(frame, self.mode)
        dt = min(.15, (frame.ns - self.last) / 1e9) if self.last else .065
        self.last = frame.ns
        if dt <= 0:
            raise ValueError("out-of-order histogram")
        scale = frame.scale
        gap = goal - scale
        if self.mode not in FLOORS or abs(gap) <= 3:
            scale = goal
        else:
            tau = .085 if gap > 0 else .24
            scale += round(gap * -math.expm1(-dt / tau))
            scale = max(scale, minimum(frame.request, FLOORS[self.mode]))
        enable = scale < 1024 or self.mode == "Identity"
        if (abs(scale - frame.scale) < 3 and bool(frame.vlut) == enable
                and scale != 1024 and abs(gap) <= 2):
            return None, False
        if scale == frame.scale and bool(frame.vlut) == enable:
            return None, False
        floor = FLOORS.get(self.mode, 972) if enable else 0
        packet = COMMAND.pack(frame.ns, 1, frame.request, scale, floor, *curve(scale))
        return packet, scale != goal


def serve(mode, verbose):
    from gi.repository import Gio, GLib
    bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
    loop = GLib.MainLoop()
    login = "org.freedesktop.login1"
    root = "/org/freedesktop/login1"
    fd = source = None
    policy = Policy(mode)
    error = None

    def close():
        nonlocal fd, source
        if source is not None:
            GLib.source_remove(source)
            source = None
        if fd is not None:
            os.close(fd)
            fd = None

    def fail(exc):
        nonlocal error
        close()
        error = exc
        loop.quit()

    def ready(_fd, condition):
        nonlocal source
        source = None
        if condition & (GLib.IO_HUP | GLib.IO_ERR):
            fail(RuntimeError("CABL device stopped"))
        else:
            source = GLib.timeout_add(65, sample)
        return False

    def sample():
        nonlocal source
        source = None
        again = False
        try:
            frame = Frame.read(fd)
            packet, again = policy.step(frame)
            if packet:
                if os.write(fd, packet) != len(packet):
                    raise OSError("short CABL write")
            if verbose:
                print(frame.ns, frame.hz, frame.request, frame.actual, frame.scale,
                      "next", COMMAND.unpack(packet)[3] if packet else "-", flush=True)
        except OSError as exc:
            if exc.errno == errno.ESTALE:
                again = True
            elif exc.errno != errno.EAGAIN:
                fail(exc)
                return False
        except Exception as exc:
            fail(exc)
            return False
        if again:
            source = GLib.timeout_add(65, sample)
        else:
            # Level-triggered: even a flip during read/write is remembered.
            source = GLib.io_add_watch(fd, GLib.PRIORITY_DEFAULT,
                                       GLib.IO_IN | GLib.IO_ERR | GLib.IO_HUP, ready)
        return False

    def properties(path, interface):
        return bus.call_sync(login, path, "org.freedesktop.DBus.Properties", "GetAll",
                             GLib.Variant("(s)", (login + "." + interface,)),
                             None, Gio.DBusCallFlags.NONE, 1500, None).unpack()[0]

    def refresh(*_):
        nonlocal fd, source, policy
        try:
            _, path = properties(root + "/seat/seat0", "Seat")["ActiveSession"]
            session = properties(path, "Session") if path != "/" else {}
            if (not session.get("Active") or session.get("LockedHint", True)
                    or session.get("Class") != "user"
                    or session.get("Type") not in ("wayland", "x11")
                    or properties(root, "Manager")["PreparingForSleep"]):
                close()
            elif fd is None:
                fd = os.open(DEVICE, os.O_RDWR | os.O_CLOEXEC)
                policy = Policy(mode)
                source = GLib.idle_add(sample)
        except Exception as exc:
            fail(exc)

    def sleep_signal(_bus, _sender, _path, _iface, _signal, params):
        close() if params.unpack()[0] else refresh()

    def session_change(_bus, _sender, _path, _iface, _signal, params):
        _, updated, invalid = params.unpack()
        if {"ActiveSession", "Active", "LockedHint"} & (set(updated) | set(invalid)):
            refresh()

    bus.signal_subscribe(login, "org.freedesktop.DBus.Properties", "PropertiesChanged",
                         None, None, Gio.DBusSignalFlags.NONE, session_change)
    bus.signal_subscribe(login, login + ".Manager", "PrepareForSleep",
                         root, None, Gio.DBusSignalFlags.NONE, sleep_signal)
    GLib.unix_signal_add(GLib.PRIORITY_HIGH, signal.SIGTERM, loop.quit)
    try:
        refresh()
        if error is None:
            loop.run()
    finally:
        close()
    if error:
        raise error


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=["Sample", "Identity", "Mild", *FLOORS])
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    if args.mode == "Sample":
        with open(DEVICE, "rb", buffering=0) as device:
            frame = Frame.read(device.fileno())
            print(json.dumps(vars(frame)))
            if frame.pixels != (HALF, HALF):
                sys.exit("invalid half-frame counts")
    else:
        serve(args.mode, args.verbose)
