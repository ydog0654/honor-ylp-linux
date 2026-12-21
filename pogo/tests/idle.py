# SPDX-License-Identifier: GPL-2.0-only
"""Replay cold insert, quiet time, wake, debounce races and withdrawal."""
from pathlib import Path
import select
import sys
import tempfile
from unittest.mock import patch

assert __debug__
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import auto
import cover


with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    auto.PORT=root
    counts=root/'counts'
    hall=root/'observation'
    def state(start=0,fall=0,fault=0,gen=1):
        counts.write_text(f'oem=1 startup={start} falling={fall} generation={gen} fault={fault} '
                          'opened=0 powered=0 attempted=0 level=0 blocked=0\n')
    def lid(value):
        hall.write_text(f'1 1 1 0 {value} 0 0\n')

    class Poll:
        def __init__(self):
            self.watches=set()
        def register(self,watch,events):
            assert events==select.POLLPRI and not watch.tell()
            self.watches.add(watch)
        def unregister(self,watch):
            self.watches.remove(watch)
        def poll(self):
            assert self.watches and all(w.tell() for w in self.watches)
            events.pop(0)(sorted(Path(w.name).name for w in self.watches))
            return [(0,select.POLLPRI|select.POLLERR)]

    def edge(files):
        assert files==['counts']
        state(fall=2)
    def opened(files):
        assert files==['counts','observation']
        lid(0)
    def fault(files):
        state(fault=-5)

    with patch.object(select,'poll',Poll),patch('time.sleep') as sleep, \
         patch.object(auto,'read_counts',wraps=auto.read_counts) as reads:
        state()
        lid(0)
        events=[edge]
        assert auto.wait_request(hall)['falling']==2
        assert reads.call_count==3 and not events
        sleep.assert_called_once_with(.1)
        # The same request persists while closed. Opening cannot skip debounce.
        sleep.reset_mock()
        state(start=1)
        lid(1)
        events=[opened]
        assert auto.wait_request(hall)['startup']==1
        assert sleep.call_count==2 and not events
        # Generation changes during the second sample.
        sleep.reset_mock()
        def change(seconds):
            assert seconds==.1
            state(fall=3,gen=2)
        sleep.side_effect=change
        assert auto.wait_request(hall)['generation']==2 and sleep.call_count==2
        sleep.side_effect=None
        # A real edge with the cover closed still cancels the request.
        lid(1)
        def cancel(name):
            assert name=='cancel'
            state()
        events=[fault]
        with patch.object(auto,'confirm_event',side_effect=cancel) as confirm:
            try:
                auto.wait_request(hall)
            except OSError as exc:
                assert str(exc)=='relay fault'
            else:
                raise AssertionError('missed removal/fault')
            confirm.assert_called_once_with('cancel')
        # The independent cover watcher receives the initial and changed state.
        states=[]
        lid(0)
        def close(files):
            assert files==['observation']
            lid(1)
        def exit_loop(files):
            raise EOFError
        events=[close,exit_loop]
        (root/'name').write_text('ylp-qsh-hall\n')
        with patch.object(Path,'glob',return_value=[root/'name']), \
             patch.object(cover,'transition',side_effect=lambda p,c:states.append(c) or c):
            try:
                cover.run()
            except EOFError:
                pass
        assert states==[False,True] and not events
print('idle: one snapshot before event, edge + debounce, cover release, new generation, cancel and fault')
