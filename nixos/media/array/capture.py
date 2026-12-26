#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Own one MM3 capture for the lifetime of an explicit foreground request."""
import argparse
import contextlib
import fcntl
import json
import os
from pathlib import Path
import re
import signal
import subprocess as sp
import sys
import time

CARD = "YLPW00Mic1"
PCM = Path("/proc/asound") / CARD / "pcm2c/sub0"
ROUTES = (b"AMIC1\0MIC BIAS1\0AMIC3\0MIC BIAS3\0AMIC5\0MIC BIAS4\0"
          b"TX SWR_INPUT4\0ADC1_OUTPUT\0TX SWR_INPUT5\0ADC2_OUTPUT\0TX SWR_INPUT9\0ADC4_OUTPUT\0")
MIXER = "MultiMedia3 Mixer TX_CODEC_DMA_TX_3"
HARDWARE = {"format: S16_LE", "channels: 3", "rate: 48000 (48000/1)",
            "period_size: 1920", "buffer_size: 7680"}
cancelled = False


def controls():
    # Connect the FE last and disconnect it first. Retain the pre-session
    # values of every changed control, including the stereo analog gains.
    for dec, (amic, adc, swr) in enumerate(((3, 4, 9), (1, 1, 4), (5, 2, 5)), 1):
        yield f"TX{adc-1} MODE", "ADC_LP"
        yield f"ADC{adc} MUX", f"CH{adc}_AMIC{amic}"
        yield f"ADC{adc} Volume", "12"
        yield f"TX_DEC{dec} Volume", "84"
        yield f"ADC{adc}_MIXER Switch", "on"
        yield f"TX DEC{dec} MUX", "SWR_MIC"
        yield f"TX_AIF1_CAP Mixer DEC{dec}", "on"
        yield f"ADC{adc} Switch", "on"
        yield f"TX SMIC MUX{dec}", f"SWR_MIC{swr}"
    yield MIXER, "on"


def command(*args):
    return sp.check_output(args, text=True, timeout=5, start_new_session=True)


def get(name):
    info = command("amixer", "-c", CARD, "cget", f"name='{name}'")
    # The MM3 graph control advertises stereo, but only value[0]
    # belongs to the graph connection. The unused slot reads back off.
    pattern = r"(on|off)(?:,off)?" if name == MIXER else r"(on|off|[0-9]+)"
    match = re.search(r"^\s*: values=" + pattern + "$", info, re.M)
    if not match:
        raise RuntimeError(f"unexpected ALSA response for {name}")
    return match[1], {label: idx for idx, label in re.findall(r"; Item #(\d+) '([^']+)'", info)}


def put(name, value):
    command("amixer", "-q", "-c", CARD, "cset", f"name='{name}'", value)
    if get(name)[0] != value:
        raise RuntimeError(f"control did not latch: {name}")


def stop(signum, frame):
    global cancelled
    cancelled = True


def check_stop():
    if cancelled:
        raise InterruptedError("capture interrupted")


def closed():
    # Taking the card off HiFi also disconnects an optional DP playback PCM.
    try:
        status = (PCM.parents[1] / "pcm4p/sub0/status").read_text().strip()
    except FileNotFoundError:
        pass  # MM3-only topology
    else:
        if status != "closed":
            raise RuntimeError("MM5 is busy, stop DisplayPort playback first")
    if (PCM / "status").read_text().strip() != "closed":
        raise RuntimeError("MM3 is busy, stop capture clients first")


def profile():
    cards = json.loads(command("pactl", "--format=json", "list", "cards"))
    matches = []
    for card in cards:
        p = card["properties"]
        if p.get("alsa.id") == CARD or "YLP-W00-Mic1" in (
                p.get("api.alsa.card.name"), p.get("alsa.card_name")):
            matches.append((card["name"], card["active_profile"]))
    if len(matches) != 1 or matches[0][1] not in ("HiFi", "off"):
        raise RuntimeError("expected one YLP-W00-Mic1 card with HiFi or off profile")
    return matches[0]


@contextlib.contextmanager
def route(standalone):
    closed()
    card, previous = (None, "off") if standalone else profile()
    undo = []

    def require_idle():
        if card and profile() != (card, "off"):
            raise RuntimeError("microphone profile is not off or has changed")
        closed()

    try:
        check_stop()
        if previous != "off":
            command("pactl", "set-card-profile", card, "off")
        require_idle()
        plan = []
        for name, request in controls():
            check_stop()
            old, items = get(name)
            if request == "on" and old != "off":
                raise RuntimeError(f"unexpected live switch: {name}")
            value = items[request] if items else request
            if old != value:
                plan.append((name, old, value))
        require_idle()
        for name, old, value in plan:
            check_stop()
            closed()
            undo.append((name, old))
            put(name, value)
        require_idle()
        print("MM3 route verified, AMIC3/1/5, ADC4/1/2=12 DEC1/2/3=84", file=sys.stderr)
        yield
    finally:
        # Never retune an open PCM. Restore all independent controls on
        # failure, but do not re-enable HiFi over a partially restored route.
        if undo:
            require_idle()
            errors = []
            for name, old in reversed(undo):
                closed()
                try:
                    put(name, old)
                except (OSError, sp.SubprocessError, RuntimeError) as exc:
                    errors.append((name, str(exc)))
            if errors:
                raise RuntimeError(f"MM3 rollback failed; HiFi remains off: {errors}")
        # pactl can time out after applying the change. Check actual state
        # even when switching off raised, never issue a blind second switch.
        if previous != "off" and profile() != (card, previous):
            require_idle()
            command("pactl", "set-card-profile", card, previous)
            if profile() != (card, previous):
                raise RuntimeError("HiFi restore failed")
        if undo:
            print("MM3 closed and mixer state restored", file=sys.stderr)


def pipeline(args):
    cmds = [["arecord", "-q", "-D", f"hw:{CARD},2", "--fatal-errors", "-t", "raw",
             "-f", "S16_LE", "-r", "48000", "-c", "3", "--period-size=1920",
             "--buffer-size=7680", "-d", str(args.seconds)]]
    if args.mode == "voice":
        cmds.append(["ylp-voice", "--stream"] + (["--cal", str(args.cal)] if args.cal else []))
    if args.mode != "record":
        cmds.append(["ylp-pw-source", args.mode])
    return cmds


def capture(args, output):
    links = []
    commands = pipeline(args)
    started = time.monotonic()
    checked = False
    try:
        for idx, cmd in enumerate(commands):
            check_stop()
            prev = links[-1].stdout if idx else None
            child = sp.Popen(cmd, stdin=prev or sp.DEVNULL, start_new_session=True,
                             stdout=output if idx == len(commands)-1 else sp.PIPE)
            links.append(child)
            if prev:
                prev.close()
        while True:
            check_stop()
            codes = [child.poll() for child in links]
            if any(code for code in codes):
                raise RuntimeError(f"pipeline failed: {codes}")
            if all(code is not None for code in codes):
                break
            if not checked and (PCM / "status").read_text().startswith("state: RUNNING"):
                params = set((PCM / "hw_params").read_text().splitlines())
                if not HARDWARE <= params:
                    raise RuntimeError(f"MM3 negotiated unexpected parameters: {params}")
                checked = True
                print("RUNNING 48000 x 3 S16_LE, 1920 x 4", file=sys.stderr)
            if time.monotonic() - started > args.seconds + 5:
                raise TimeoutError("MM3 capture exceeded duration")
            time.sleep(0.05 if not checked else 0.2)
        if not checked:
            raise RuntimeError("no verified MM3 running interval")
        if args.mode == "record" and os.fstat(output.fileno()).st_size != args.seconds * 48000 * 6:
            raise RuntimeError("short raw capture")
    finally:
        for child in reversed(links):
            if child.poll() is None:
                child.terminate()
        stuck = []
        for child in links:
            try:
                child.wait(timeout=3)
            except sp.TimeoutExpired:
                child.kill()
                stuck.append(child)
        for child in stuck:
            child.wait(timeout=3)
        if stuck:
            raise TimeoutError("capture subprocess failed to stop")


@contextlib.contextmanager
def recording(path):
    if path is None:
        yield sp.DEVNULL
        return
    if path.exists():
        raise FileExistsError(path)
    # Publish only complete captures after successful route restoration.
    partial = path.with_name(path.name + ".partial")
    with partial.open("xb") as output:
        yield output
    os.link(partial, path)
    partial.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("record", "raw", "voice"))
    parser.add_argument("--out", type=Path, help="new private file for record mode")
    parser.add_argument("--seconds", type=int, required=True, help="bounded session duration")
    parser.add_argument("--cal", type=Path, help="measured voice profile")
    parser.add_argument("--standalone", action="store_true", help="ALSA only, no session manager")
    args = parser.parse_args()
    if (args.seconds < 1 or (args.mode == "record") != bool(args.out) or
            (args.mode != "voice" and args.cal) or (args.standalone and args.mode != "record")):
        parser.error("record requires --out, --standalone is record only, --cal is voice only")
    os.umask(0o077)
    os.environ["LC_ALL"] = "C"
    for sig in (signal.SIGHUP, signal.SIGINT, signal.SIGTERM):
        signal.signal(sig, stop)
    if Path("/proc/device-tree/sound/audio-routing").read_bytes() != ROUTES:
        raise RuntimeError("array DT routes missing")
    if args.mode == "voice":
        check = pipeline(args)[1]
        sp.run(check, stdin=sp.DEVNULL, stdout=sp.DEVNULL, check=True, timeout=5)
    with (Path(os.environ["XDG_RUNTIME_DIR"]) / "ylp-mic-array.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        with recording(args.out) as output:
            with route(args.standalone):
                capture(args, output)


if __name__ == "__main__":
    try:
        main()
    except (OSError, sp.SubprocessError, KeyError, ValueError, RuntimeError) as exc:
        sys.exit(f"ylp-array: {exc}")
