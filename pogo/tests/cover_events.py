# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the exact packaged modules without a bus, session or device."""
import os
import sys
from pathlib import Path

assert __debug__
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import auto
import cover
from lifecycle import SLEEP
from session import Session, status
from wire import ACK, frame


def desktop(props='', verified=True, change=False):
    calls = []
    seats = iter(['2', '4' if change else '2'])

    def call(*args):
        calls.append(args)
        if args[0] == 'show-seat':
            return next(seats)
        if args[0] == 'show-session':
            if len(args) > 2:
                return 'yes' if verified else 'no'
            return 'User=1234\nType=wayland\nSeat=seat0\nRemote=no\nActive=yes\nClass=user\nLockedHint=no\n'+props
        assert args == ('lock-session', '2')

    result = cover.lock(call, lambda _: None)
    return result, calls.count(('lock-session', '2'))


os.environ['YLP_SEAT_UID'] = '1234'
assert desktop() == ('LOCK_CONFIRMED', 1)
assert desktop(verified=False) == ('LOCK_UNCONFIRMED', 1)
assert desktop(change=True) == ('SEAT_CHANGED', 0)
for prop in ('Remote=yes', 'User=0', 'Class=greeter', 'Type=tty', 'Active=no', 'Seat=seat1', 'LockedHint=yes'):
    assert desktop(prop)[1] == 0
called = []
last = None
for state in (False, True, True, True, False, False, True):
    last = cover.transition(last, state, lambda: called.append(1))
assert len(called) == 2
def failed_lock():
    raise OSError()


assert cover.transition(False, True, failed_lock)
print('PASS mocked loginctl, session selection, lock confirmation, no unlock and edge deduplication')


def fresh():
    s = Session(lambda _: None)
    s.connected = s.interactive = s.require_pose = s.verified = True
    s.closed = False
    s.monitor.beat = 500
    return s


def ack(s, seq, peer):
    s.feed(frame(ACK, 0x41, seq, peer))


for delay in (5, 40, None):
    s = fresh()
    packets = []
    s.hall(1)
    assert s.transmit(packets.append, lambda: 0)
    assert s.closed and not s.accepts_input and s.pending[2] == 23
    if delay != 5:
        assert not s.transmit(packets.append, lambda: 23) and s.pending[2] == 69
    if delay is None:
        ack(s, 42, 1)
        assert s.pending and not s.transmit(packets.append, lambda: 69)
    else:
        ack(s, 0, 1)
    assert len(packets) == 1 and not s.pending and not s.monitor.irq_requested
    s.screen(False)
    assert s.transmit(packets.append, lambda: 70)
    ack(s, 0, 2)
    assert s.pending and not s.monitor.asleep
    ack(s, 1, 3)
    assert s.transmit(packets.append, lambda: 72) and s.monitor.inflight == SLEEP
    assert not s.monitor.irq_requested
    ack(s, 2, 4)
    assert s.monitor.irq_requested and s.monitor.asleep
    counts = dict(powered=1, level=1, stock=1, unplug=1, edges=9)
    assert not auto.Inputs(None, None).update(s, counts, 74)
    s.screen(True)
    assert s.transmit(packets.append, lambda: 75)
    assert not s.monitor.irq_requested
print('PASS close ACK on time, late and absent, stale echo, screen off, sleep ACK, unplug and wake')

for body in [status(10, True), status(10, False), status(11, False), SLEEP, status(6, True)]:
    s = fresh()
    if body == status(10, True):
        s.verified = False
    s.queue.append(body)
    packets = []
    assert s.transmit(packets.append, lambda: 0)
    if body in (status(11, False), SLEEP):
        for t in (23, 46):
            assert s.transmit(packets.append, lambda: t)
            assert not s.monitor.irq_requested
        assert packets == packets[:1] * 3
        assert not s.transmit(packets.append, lambda: 69)
        assert s.pending is None and s.monitor.irq_requested == (body == SLEEP)
        continue
    try:
        s.transmit(lambda _: None, lambda: 23)
    except TimeoutError as exc:
        assert str(exc) == 'missing peer ACK' and not s.monitor.irq_requested
    else:
        raise AssertionError('unexpected deadline exemption')
print('PASS daily display/sleep retry budget, strict unverified close, open and key lock')
