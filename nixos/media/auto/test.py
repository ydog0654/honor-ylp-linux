# SPDX-License-Identifier: MIT
"""Exercise the installed LADSPA graph with an isolated policy-only session."""
import array
from contextlib import ExitStack
import json
import math
import os
from pathlib import Path
import subprocess as sp
import tempfile
import threading
import time

RAW = "alsa_input.ylp_w00.mic3"
CAPTURE = "ylp.mic3.capture"
VOICE = "ylp.mic3.enhanced"
USB = "test.external"
AUX = ["AUX0", "AUX1", "AUX2"]


def configure(root):
    os.environ.update(HOME=str(root), XDG_CONFIG_HOME=str(root), XDG_STATE_HOME=str(root),
                      XDG_RUNTIME_DIR=str(root), PIPEWIRE_RUNTIME_DIR=str(root), PIPEWIRE_REMOTE="pipewire-0",
                      DBUS_SYSTEM_BUS_ADDRESS="unix:path=" + str(root / "no-system"),
                      LADSPA_PATH=os.environ["YLP_FILTER"] + "/lib/ladspa",
                      PULSE_SERVER="unix:" + str(root / "pulse/native"))
    raw = json.loads(os.environ["YLP_RAW"])
    assert raw["node.name"] == RAW and raw["channelmix.disable"]
    assert raw["audio.format"] == "S16LE" and raw["audio.rate"] == 48000
    assert raw["audio.channels"] == 3 and raw["audio.position"].split()[1:4] == AUX
    assert 0 < raw["session.suspend-timeout-seconds"] <= 0.5
    cfg = root / "pipewire/pipewire.conf.d"
    cfg.mkdir(parents=True)
    # Enumerate the physical source after the filter, as with an ALSA monitor.
    (cfg / "60-ylp-mic.conf").write_text(os.environ["YLP_GRAPH"])
    fixture = {
        "context.properties": {"module.rt": False, "default.clock.quantum": 480},
        "context.spa-libs": {"audiotestsrc": "audiotestsrc/libspa-audiotestsrc"},
        "context.objects": [{"factory": "adapter", "args": {
            "factory.name": "audiotestsrc", "media.class": "Audio/Source",
            "node.name": USB, "priority.session": 1000}}],
        "context.modules": [{"name": "libpipewire-module-pipe-tunnel", "args": {
            "tunnel.mode": "source", "tunnel.may-pause": False,
            "pipe.filename": str(root / "mic.fifo"), "stream.props": raw}}],
    }
    (cfg / "90-synthetic.conf").write_text(json.dumps(fixture, sort_keys=True, indent=2))


def graph():
    data = json.loads(sp.check_output(["pw-dump"], timeout=3))
    nodes = {o["id"]: o["info"] for o in data if o["type"].endswith(":Node")}
    names = {i: n["props"]["node.name"] for i, n in nodes.items()}
    states = {names[i]: n["state"] for i, n in nodes.items()}
    ports = {o["id"]: o["info"]["props"].get("audio.channel") for o in data
             if o["type"].endswith(":Port")}
    links = []
    for o in data:
        if o["type"].endswith(":Link"):
            i = o["info"]
            links.append((names.get(i["output-node-id"]), names.get(i["input-node-id"]),
                          ports.get(i["output-port-id"]), ports.get(i["input-port-id"]),
                          i["state"], i["props"].get("link.passive", False)))
    return states, links


def node_id(name):
    data = json.loads(sp.check_output(["pw-dump"], timeout=3))
    node, = [o for o in data if o["type"].endswith(":Node") and o["info"]["props"]["node.name"] == name]
    return str(node["id"])


def check(stage, clients=(), external=False, absent=False):
    start = time.monotonic()
    active = bool(clients)
    while time.monotonic() - start < 4:
        states, links = graph()
        state = "running" if active else "suspended"
        inputs = [l for l in links if l[0] == RAW or l[1] == CAPTURE]
        expected = [(RAW, CAPTURE, ch, ch, "active" if active else "paused", True) for ch in AUX]
        if ((RAW not in states if absent else states.get(RAW) == state)
                and states.get(VOICE) == state
                and states.get(CAPTURE) in (["running"] if active else ["idle", "suspended"])
                and sorted(inputs, key=str) == ([] if absent else expected)
                and sorted(l[1] for l in links if l[0] == VOICE and l[2] == "MONO"
                           and l[4] == "active") == sorted(clients)
                and (not external or any(l[:2] == (USB, "pw-cat") and l[4] == "active" for l in links))
                and all(l[1] != CAPTURE for l in links if l[0] == USB)):
            print(stage, "clients", len(clients), "internal", states.get(RAW, "absent"),
                  "voice", states[VOICE], "elapsed_ms", round((time.monotonic() - start) * 1000),
                  flush=True)
            return
        time.sleep(0.03)
    raise AssertionError((stage, states, links))


def stop(proc):
    if proc.poll() is None:
        proc.terminate()
        proc.wait(timeout=3)


def run(root, stack):
    def launch(*args, output=None):
        out = stack.enter_context(output.open("wb")) if output else sp.DEVNULL
        proc = sp.Popen(args, stdout=out)
        stack.callback(stop, proc)
        return proc

    def wait_for(path):
        for _ in range(200):
            if path.exists():
                return
            time.sleep(0.02)
        raise RuntimeError(path.name)

    def native(*extra):
        return launch("pw-cat", "--record", "--raw", "--rate", "48000", "--channels", "1",
                      "--format", "s16", *extra, "-", output=root / "native.pcm")

    def pulse(*extra):
        return launch("parec", "--raw", "--rate=16000", "--channels=1", "--format=s16le", "--latency-msec=60",
                      *extra, output=root / "pulse.pcm")

    # Three different tones, no physical devices or recorded speech.
    data = array.array("h", [int(8000 * math.sin(2 * math.pi * hz * i / 48000))
                              for i in range(480) for hz in (400, 500, 600)]).tobytes()

    def feed():
        deadline = time.monotonic()
        while not done.is_set():
            try:
                written = os.write(fd, data)
                assert written == len(data)
            except BlockingIOError:
                pass
            except BrokenPipeError:
                return
            deadline += 0.010
            done.wait(max(0, deadline - time.monotonic()))

    def signal(name):
        dst = root / name
        for _ in range(120):
            time.sleep(0.01)
            if dst.stat().st_size > 12000:
                samples = array.array("h", dst.read_bytes())
                if max(samples) > 20 and min(samples) < -20:
                    print(name, "nonzero synthetic audio", flush=True)
                    return
        raise AssertionError("missing signal in " + name)

    launch("pipewire")
    wait_for(root / "mic.fifo")
    fd = os.open(root / "mic.fifo", os.O_WRONLY | os.O_NONBLOCK)
    stack.callback(os.close, fd)
    done = threading.Event()
    producer = threading.Thread(target=feed)
    producer.start()
    stack.callback(producer.join)
    stack.callback(done.set)
    launch("wireplumber", "--profile", "policy")
    launch("pipewire-pulse")
    wait_for(root / "pulse/native")
    check("no application")
    p = native()
    check("default PipeWire", ["pw-cat"])
    signal("native.pcm")
    q = pulse("--device=" + RAW)
    check("saved Pulse source", ["pw-cat", "parec"])
    stop(p)
    check("one remains", ["parec"])
    signal("pulse.pcm")
    stop(q)
    check("last closed")
    q = pulse()
    check("default Pulse reopens", ["parec"])
    stop(q)
    check("second close")
    p = native("--target", USB)
    check("external only", external=True)
    stop(p)
    p = native("--target", RAW)
    check("saved native source", ["pw-cat"])
    stop(p)
    check("all closed")
    # A disappearing internal source must never cause its passive stream
    # to start capturing the remaining microphone.
    sp.run(["pw-cli", "destroy", node_id(RAW)], check=True, timeout=3)
    check("internal removed", absent=True)
    p = native()
    check("remaining default", external=True, absent=True)
    stop(p)
    print("PASS passive AUX0/1/2 to MONO, concurrent clients, suspend, reopen and external routing")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir="/tmp", prefix="ylp-mic-") as tmp, ExitStack() as cleanup:
        print(sp.check_output(["pipewire", "--version"], text=True).strip())
        print(sp.check_output(["wireplumber", "--version"], text=True).strip())
        configure(Path(tmp))
        run(Path(tmp), cleanup)
