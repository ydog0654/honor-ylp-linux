# SPDX-License-Identifier: GPL-2.0-only
"""Check the bound T174, then wait for actual input registration and streaming."""
import os
from pathlib import Path
import select

NODE = 'sys/firmware/devicetree/base/soc@0/geniqup@ac0000/spi@a88000/touchscreen@0'
DRIVER = 'ylp-t174-input'
NAME = 'Honor YLP-W00 T174 Touchscreen'


def ready(root, poll=select.poll):
    devices = [d for d in (root/'sys/bus/spi/devices').glob('spi*.0')
               if (d/'of_node').resolve() == root/NODE]
    if len(devices) != 1 or (devices[0]/'driver').resolve().name != DRIVER:
        raise RuntimeError('T174 not bound, a later SPI bind can retry the check')
    spi, = devices
    with (spi/'rearm_status').open('rb', buffering=0) as status:
        changes = poll()
        changes.register(status, select.POLLPRI)
        while True:
            status.seek(0)
            data = status.read(4096).decode('ascii').strip()
            fields = dict(item.split('=', 1) for item in data.split())
            if fields['fault'] != '0' or fields['stopped'] != '0':
                raise RuntimeError('T174 startup failed ' + data)
            if (fields['streaming'] == '1' and fields['pending'] == '0'
                    and fields['suspended'] == '0'):
                inputs = [p for p in (spi/'input').glob('input*/name')
                          if p.read_text().strip() == NAME]
                if len(inputs) != 1 or not os.path.samestat(os.fstat(status.fileno()),
                                                            (spi/'rearm_status').stat()):
                    raise RuntimeError('T174 input registration missing or device changed')
                return data
            print('Waiting for first T174 stream ' + data, flush=True)
            changes.poll()


if __name__ == '__main__':
    print('T174 registered and streaming', ready(Path('/')))
