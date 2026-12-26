# SPDX-License-Identifier: MIT
"""Launch a private native protocol server with only the dummy clock driver."""
import json
import os
from pathlib import Path
import signal
import struct
import subprocess as sp
import sys
import tempfile
import time

base = """
context.spa-libs = {
    audio.convert.* = audioconvert/libspa-audioconvert
    support.* = support/libspa-support
}
context.modules = [
    { name = libpipewire-module-protocol-native }
    { name = libpipewire-module-client-node }
    { name = libpipewire-module-adapter }
    { name = libpipewire-module-metadata }
"""
daemon = base + """
    { name = libpipewire-module-spa-node-factory }
    { name = libpipewire-module-access }
    { name = libpipewire-module-link-factory }
]
context.properties = {
    core.daemon = true
    core.name = pipewire-0
    support.dbus = false
    default.clock.rate = 48000
    default.clock.quantum = 512
}
context.objects = [
    { factory = spa-node-factory args = {
        factory.name = support.node.driver
        node.name = Dummy-Driver
        priority.driver = 200000
    } }
]
"""


def until(probe):
    for _ in range(250):
        value = probe()
        if value:
            return value
        time.sleep(0.02)
    raise RuntimeError(f"timeout awaiting {probe}")


def dump():
    # pw-dump 1.6.11 also queries optional ProcessLatency on unlinked nodes.
    result = sp.run(['pw-dump'], env=env, timeout=3, check=True, capture_output=True)
    for line in result.stderr.splitlines():
        assert b'res:-2 ' in line and b'(Spa:Enum:ParamId:ProcessLatency) failed' in line, line
    return json.loads(result.stdout)


def ports(name):
    graph = dump()
    nodes = [item for item in graph if item['type'].endswith(':Node') and
             item['info']['props'].get('node.name') == name]
    if not nodes:
        return None
    node, = nodes
    props = node['info']['props']
    if name.startswith('ylp.'):
        assert props['media.class'] == 'Audio/Source' and not props.get('node.autoconnect')
    found = {item['info']['props']['audio.channel']: item['id'] for item in graph
             if item['type'].endswith(':Port') and item['info']['props']['node.id'] == node['id']}
    return found


def test(mode, labels, sample):
    name = 'ylp.mic3.' + mode
    with sp.Popen([*sys.argv[1:], mode], stdin=sp.PIPE, stderr=sp.PIPE, env=env) as src:
        try:
            out = until(lambda: ports(name))
            assert set(out) == set(labels), out
            # Exceed both kernel pipe capacity and source FIFO with no listener.
            src.stdin.write(bytes(1920 * 2 * len(labels)) * 80)
            src.stdin.flush()
            props = ('node.name=check stream.dont-remix=true channelmix.disable=true '
                     'adapter.auto-port-config={ mode=dsp position=preserve }')
            args = ['pw-cat', '-r', '--raw', '--format', 's16', '--rate', '48000',
                    '--channels', str(len(labels)), '--channel-map', ','.join(labels),
                    '--target', '0', '-P', props, '-']
            with tempfile.TemporaryFile() as sink, sp.Popen(args, stdout=sink, env=env) as rec:
                try:
                    inputs = until(lambda: ports('check'))
                    assert not any(item['type'].endswith(':Link') for item in dump())
                    for label in labels:
                        sp.run(['pw-link', str(out[label]), str(inputs[label])],
                               check=True, env=env, timeout=3)
                    frame = struct.pack('<' + 'h' * len(labels), *sample)
                    start = time.monotonic()
                    for i in range(20):
                        src.stdin.write(frame * 1920)
                        src.stdin.flush()
                        time.sleep(max(0, start + (i + 1) * .04 - time.monotonic()))
                    assert rec.poll() is None and src.poll() is None
                    if mode == 'voice':
                        # Keep the pipe open without PCM. Do not replay old audio.
                        assert src.wait(timeout=3) == 1
                        assert b'live FIFO underrun' in src.stderr.read()
                finally:
                    rec.terminate()
                    rec.wait(timeout=3)
                sink.seek(0)
                frames = list(struct.iter_unpack('<' + 'h' * len(labels), sink.read()))
                matches = sum(all(abs(a-b) < 4 for a,b in zip(f,sample)) for f in frames)
                assert matches > 12000, (len(frames), matches, frames[-3:])
            src.stdin.close()
            if mode == 'raw':
                assert src.wait(timeout=3) == 0, src.stderr.read()
        finally:
            if src.poll() is None:
                src.kill()
    until(lambda: not ports(name))
    print(mode, labels, 'no automatic links, unlinked drain, connected data,',
          'EOF' if mode == 'raw' else 'underrun stop', 'and teardown OK')


def timeout(*_):
    raise TimeoutError("isolated PipeWire test")


signal.signal(signal.SIGALRM, timeout)
with tempfile.TemporaryDirectory() as home:
    signal.alarm(35)
    root = Path(home)
    env = dict(PATH=os.environ['PATH'], HOME=home, XDG_RUNTIME_DIR=home,
               PIPEWIRE_RUNTIME_DIR=home, PIPEWIRE_CONFIG_DIR=home,
               PIPEWIRE_REMOTE='pipewire-0')
    (root/'client.conf').write_text(base + ']\ncontext.properties = { support.dbus = false }')
    (root/'pipewire.conf').write_text(daemon)
    with sp.Popen(['pipewire'], env=env) as server:
        try:
            until(lambda: (root/'pipewire-0').exists())
            test('raw', ['AUX0', 'AUX1', 'AUX2'], [1024, -2048, 4096])
            test('voice', ['MONO'], [8192])
            bad = sp.run([*sys.argv[1:], 'raw'], input=b'\x01', env=env,
                         stderr=sp.PIPE, timeout=3)
            assert bad.returncode == 1 and b'partial PCM frame' in bad.stderr
            with sp.Popen([*sys.argv[1:], 'voice'], stdin=sp.PIPE, env=env) as src:
                try:
                    until(lambda: ports('ylp.mic3.voice'))
                    src.terminate()
                    assert src.wait(timeout=3) == 0
                finally:
                    if src.poll() is None:
                        src.kill()
            print('partial frame rejected and SIGTERM stopped the source')
        finally:
            server.terminate()
            server.wait(timeout=3)
