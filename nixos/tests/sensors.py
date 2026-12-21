# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the sensor readiness loop on simulated sysfs events."""
import shutil
import runpy
import tempfile
from pathlib import Path

assert __debug__
ns = runpy.run_path(str(Path(__file__).resolve().parents[1]/'readiness/sensor-ready.py'))


class Waiting(Exception):
    pass


def check(root, case):
    dsp = root/'sys/class/remoteproc/remoteproc8'
    rp = root/'sys/bus/rpmsg/devices/late'
    real = root/'sys/devices/mock/rpmsg0/fast'
    cb = real/'compute-cb@3'
    (root/'sys/kernel').mkdir(parents=True)
    (root/'sys/kernel/uevent_seqnum').write_text('40')
    dsp.mkdir(parents=True)
    (dsp/'firmware').write_text(ns['FW'])
    (dsp/'state').write_text('offline')
    rp.parent.mkdir(parents=True)
    rp.symlink_to(real)
    def channel():
        cb.mkdir(parents=True)
        (real/'name').write_text(ns['NAME'])
        (real/'of_node').symlink_to(root/('sys/firmware/devicetree/base'+ns['CHANNEL']))
        (cb/'driver').symlink_to(root/'sys/bus/platform/drivers/qcom,fastrpc-cb')
    channel()
    bind = dict(ACTION='bind', SUBSYSTEM='platform', DRIVER='qcom,fastrpc-cb',
                OF_FULLNAME=ns['CHANNEL']+'/compute-cb@3',SEQNUM='45',
                DEVPATH='/devices/mock/rpmsg0/fast/compute-cb@3')
    calls, inserts = [], []
    def step(t):
        calls.append(t)
        n = len(calls)
        if n > 10:
            raise Waiting()
        if n == 1:
            (dsp/'state').write_text('running')
        if n == 2:
            if case == 'gone':
                shutil.rmtree(real)
                return {}
            if case == 'replaced':
                real.rename(real.with_name('older'))
                channel()
                return bind
            if case == 'stale':
                return dict(bind, SEQNUM='37')
            if case == 'parent':
                return dict(bind, DEVPATH='/devices/other/compute-cb@3')
            return dict(bind,ACTION='add')
        if n == 3:
            return dict(bind,OF_FULLNAME='/wrong/compute-cb@3')
        if n == 4:
            return bind
        if n == 5 and case == 'lost-node':
            (dsp/'state').write_text('offline')
        return {}
    try:
        ns['wait_ready'](root,step,lambda:inserts.append(len(calls)),
                         lambda:case in ('replaced','stale','parent') or case=='ok' and len(calls)==5)
        outcome = 'started'
    except Waiting:
        outcome = 'stuck'
    except RuntimeError:
        outcome = 'gone'
    assert inserts==[1]
    if case in ('gone','lost-node'):
        assert outcome=='gone', (case,outcome)
    elif case=='replaced':
        assert outcome=='gone'
    else:
        assert outcome=='started'
        assert len(calls)==(5 if case=='ok' else 4), (case,calls)


with tempfile.TemporaryDirectory() as tmp:
    for case in ('ok','gone','lost-node','replaced','stale','parent'):
        check(Path(tmp)/case,case)
print('PASS sensors, late bind, withdrawal, replaced channel and stale events')


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    check(root, 'ok')
    channel = ns['active_channel'](root)
    bank = channel/'compute-cb@3'
    (root/'sys/module/fastrpc').mkdir(parents=True)
    (bank/'of_node').symlink_to(root/('sys/firmware/devicetree/base'+ns['CHANNEL']+'/compute-cb@3'))
    ns['reuse_ready'](root, lambda: True)
    for missing in ('secure', 'bank', 'channel'):
        if missing == 'bank':
            (bank/'driver').unlink()
        if missing == 'channel':
            (bank/'driver').symlink_to(root/'sys/bus/platform/drivers/qcom,fastrpc-cb')
            (root/'sys/class/remoteproc/remoteproc8/state').write_text('offline')
        try:
            ns['reuse_ready'](root, lambda: missing != 'secure')
        except RuntimeError:
            continue
        raise AssertionError(missing)
print('PASS resident channel reuse after clean shutdown and missing supplier checks')
