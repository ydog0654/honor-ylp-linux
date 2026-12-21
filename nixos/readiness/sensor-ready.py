# SPDX-License-Identifier: GPL-2.0-only
"""Wait for the sensor channel using the integrator's event and loader callbacks."""
import os

ADSP = '/soc@0/remoteproc@6800000'
CHANNEL = ADSP + '/glink-edge/fastrpc'
FW = 'qcom/kaanapali/ylp/adsp.mdt'
NAME = 'fastrpcglink-apps-dsp'
BANKS = {f'{CHANNEL}/compute-cb@{i}' for i in range(3, 8)}


def value(path):
    try:
        return path.read_text().strip()
    except FileNotFoundError:
        return ''


def active_channel(root):
    processors = [p for p in (root/'sys/class/remoteproc').glob('remoteproc*')
                  if value(p/'firmware') == FW]
    if len(processors) != 1 or value(processors[0]/'state') != 'running':
        return None
    channels = [p.resolve() for p in (root/'sys/bus/rpmsg/devices').glob('*')
                if value(p/'name') == NAME and
                (p/'of_node').resolve() == root/('sys/firmware/devicetree/base' + CHANNEL)]
    return channels[0] if len(channels) == 1 else None


def reuse_ready(root, secure):
    """A loaded channel has no new bind event. Recheck its actual suppliers."""
    channel = active_channel(root)
    if channel is None or not (root/'sys/module/fastrpc').is_dir():
        raise RuntimeError('no resident ADSP channel')
    original = channel.stat()
    driver = root/'sys/bus/platform/drivers/qcom,fastrpc-cb'
    nodes = root/'sys/firmware/devicetree/base'
    banks = [p for p in channel.iterdir() if (p/'driver').is_symlink()
             and (p/'driver').resolve() == driver
             and (p/'of_node').resolve() in {nodes/name[1:] for name in BANKS}]
    if not banks or not secure() or active_channel(root) != channel or not os.path.samestat(original, channel.stat()):
        raise RuntimeError('resident FastRPC suppliers unavailable')
    print('YLP FastRPC resident secure channel bound', len(banks), flush=True)


def wait_ready(root, event, insert, secure):
    # A remoteproc state change need not emit a uevent.
    timeout = 0.05
    while (channel := active_channel(root)) is None:
        event(timeout)
        timeout = min(2., timeout * 2)

    # Hold the original directory identity even if its name is reused.
    fd = os.open(channel, os.O_DIRECTORY | os.O_CLOEXEC)
    try:
        start = os.fstat(fd)
        seq = int(value(root/'sys/kernel/uevent_seqnum') or '0')
        print('YLP ADSP running, RPMSG channel present', flush=True)
        insert()
        banks = set()

        def require_channel():
            if active_channel(root) != channel or not os.path.samestat(start, channel.stat()):
                raise RuntimeError('ADSP channel disappeared during FastRPC setup')

        while True:
            require_channel()
            # The driver link alone can precede probe. Require the bind
            # event and keep checking the bank while waiting for the node.
            if any((bank/'driver').is_symlink() for bank in banks) and secure():
                require_channel()
                break
            e = event(2.)
            if (e.get('SUBSYSTEM') != 'platform' or not e.get('DEVPATH')
                    or int(e.get('SEQNUM', '0')) <= seq):
                continue
            bank = root/('sys' + e['DEVPATH'])
            if bank.parent != channel:
                continue
            if e.get('ACTION') in ('remove', 'unbind'):
                banks.discard(bank)
            elif (e.get('ACTION') == 'bind' and e.get('DRIVER') == 'qcom,fastrpc-cb'
                  and e.get('OF_FULLNAME') in BANKS):
                banks.add(bank)
    finally:
        os.close(fd)
    print('YLP FastRPC secure channel bound', flush=True)
