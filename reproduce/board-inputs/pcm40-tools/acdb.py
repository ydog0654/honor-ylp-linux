# SPDX-License-Identifier: GPL-2.0-only
"""Read only the FF2 indices used by this pinned YLP profile, never export tuning."""
if not __debug__:
    raise RuntimeError('assertions required')
import struct


class Graphs:
    def __init__(self, data):
        assert data[:12] == b'ACDB\0\0\0\0FF2\0'
        p = 12
        self.tables = {}
        while p < len(data):
            tag, size = struct.unpack_from('<4sI', data, p)
            assert p + 8 + size <= len(data)
            self.tables[tag.decode()] = data[p+8:p+8+size]
            p += 8 + size

        # Single-key GKVT entries point to GKVL value and POOL reference pairs.
        self.index = {}
        count, rows = self.words('GKVT', 0, 2)
        assert count == 8 and rows == 1
        n = self.word('GKVT', 8)
        for i in range(n):
            key, offset = self.words('GKVT', 12 + i*8, 2)
            width, size = self.words('GKVL', offset, 2)
            assert width == 1
            for j in range(size):
                value, sg, definition = self.words('GKVL', offset + 8 + j*12, 3)
                self.index[key, value] = sg, definition

        self.instances = {}
        p = 4
        for _ in range(self.word('SGIT', 0)):
            sg, groups = self.words('SGIT', p, 2)
            p += 8
            modules = {}
            for _ in range(groups):
                size = self.word('SGIT', p)
                w = self.words('SGIT', p+4, size//4)
                assert size == 8 + w[1]*8
                for mod, instance in zip(w[2::2], w[3::2]):
                    assert instance not in modules
                    modules[instance] = mod
                p += 4 + size
            self.instances[sg] = modules
        assert p == len(self.tables['SGIT'])

        # Only retain hardware endpoint media format. The data and offset
        # tables have different row counts and must be joined through CDLU.
        self.formats = {}
        p = 0
        while p < len(self.tables['CDLU']):
            keys, rows = self.words('CDLU', p, 2)
            p += 8
            for _ in range(rows):
                de, do, _info = self.words('CDLU', p+keys*4, 3)
                p += (keys+3)*4
                if de == 0xffffffff or do == 0xffffffff:
                    continue
                n = self.word('CDDE', de)
                assert n == self.word('CDDO', do)
                for j in range(n):
                    instance, param = self.words('CDDE', de+4+8*j, 2)
                    if param == 0x08001017:  # param_id_hw_ep_mf in audioreach.h
                        offset = self.word('CDDO', do+4+4*j)
                        size, hz, bits, channels, fmt = struct.unpack_from(
                            '<IIHHI', self.tables['POOL'], offset)
                        assert size == 12
                        self.formats.setdefault(instance, set()).add((hz, bits, channels, fmt))
        assert p == len(self.tables['CDLU'])

    def words(self, tag, p, count):
        return struct.unpack_from(f'<{count}I', self.tables[tag], p)

    def word(self, tag, p):
        return self.words(tag, p, 1)[0]

    def lookup(self, key, value):
        addr, definition = self.index[key, value]
        size, count, sg = self.words('POOL', addr, 3)
        assert (size, count) == (12, 1)
        assert self.words('POOL', definition+4, 2) == (1, sg)
        modules = self.instances[sg]
        formats = [{'instance': hex(mi), 'module': f'0x{modules[mi]:08x}',
                    'hz': hz, 'bits': bits, 'channels': ch, 'format': fmt}
                   for mi in modules for hz, bits, ch, fmt in sorted(self.formats.get(mi, ()))]
        return {'kv': [hex(key), hex(value)], 'subgraph': hex(sg),
                'modules': [f'0x{m:08x}' for m in modules.values()], 'hw_ep': formats}
