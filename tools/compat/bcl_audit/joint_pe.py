"""Read selected metadata and IL from the pinned .NET 10.0.14 / Priority PE files.

Offline evidence reader for these images only. Table widths follow ECMA-335 II.24.
Verify each digest before parsing. This reader never loads code from the images.
"""
from bisect import bisect_right
from dataclasses import dataclass
from functools import lru_cache
from hashlib import sha256
from mmap import ACCESS_READ, mmap
from struct import unpack_from
from uuid import UUID


def check(condition, message):
    if not condition:
        raise ValueError(message)


# Heap and table indexes. Coded-index widths use all possible tag targets.
SCHEMAS = (
    '2 S G G G', 'Resolution S S', '4 S S Type #4 #6', '#4', '2 S B', '#6',
    '4 2 2 S B #8', '#8', '2 2 S', '#2 Type', 'Parent S B', '2 Constant B',
    'Attribute Constructor B', 'Marshal B', '2 Security B', '2 4 #2', '4 #4', 'B',
    '#2 #20', '#20', '2 S Type', '#2 #23', '#23', '2 S B', '2 #6 Semantic',
    '#2 Method Method', 'S', 'B', '2 Forward S #26', '4 #4', '4 4', '4',
    '4 2 2 2 2 4 B S S', '4', '4 4 4', '2 2 2 2 4 B S S B', '4 #35',
    '4 4 4 #35', '4 S B', '4 4 S S Impl', '4 4 S Impl', '#2 #2',
    '2 2 Owner S', 'Method B', '#42 Type',
)
CODED = {
    'Type': (2, 2, 1, 27), 'Constant': (2, 4, 8, 23),
    'Attribute': (5, 6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43),
    'Marshal': (1, 4, 8), 'Security': (2, 2, 6, 32), 'Parent': (3, 2, 1, 26, 6, 27),
    'Semantic': (1, 20, 23), 'Method': (1, 6, 10), 'Forward': (1, 4, 6),
    'Impl': (2, 38, 35, 39), 'Constructor': (3, 6, 10), 'Resolution': (2, 0, 26, 35, 1),
    'Owner': (1, 2, 6),
}


@dataclass(frozen=True)
class Method:
    owner: str
    name: str
    signature: bytes
    impl: int
    flags: int
    rva: int
    code: bytes

    @property
    def full_name(self):
        return self.owner + "::" + self.name

    def ordinary_il(self):
        # MethodImpl CodeTypeMask, Unmanaged and InternalCall. Exclude
        # PInvokeImpl, Abstract, Runtime and missing bodies separately.
        return bool(self.code and not (self.impl & 0x1007 or self.flags & 0x2400))


class Image:
    def __init__(self, path, expected):
        with path.open('rb') as source:
            self.data = mmap(source.fileno(), 0, access=ACCESS_READ)
        try:
            self._load(path, expected)
        except BaseException:
            self.data.close()
            raise

    def _load(self, path, expected):
        self.sha = sha256(self.data).hexdigest()
        check(self.sha == expected, f'wrong {path.name} digest')
        pe = self.u32(60)
        check(self.block(pe, 4) == b'PE\0\0', 'missing PE')
        opt = pe + 24
        directory = opt + {0x10b: 96, 0x20b: 112}[self.u16(opt)]
        start = opt + self.u16(pe + 20)
        self.sections = [start + 40 * i for i in range(self.u16(pe + 6))]
        cli = self.offset(self.u32(directory + 14 * 8))
        md = self.offset(self.u32(cli + 8))
        check(self.block(md, 4) == b'BSJB', 'missing CLI metadata')
        pos = md + 16 + self.u32(md + 12)
        count = self.u16(pos + 2)
        pos += 4
        streams = {}
        for _ in range(count):
            end = self.data.find(b'\0', pos + 8, pos + 40)
            name = self.block(pos + 8, end - pos - 8).decode('ascii')
            streams[name] = md + self.u32(pos), self.u32(pos + 4)
            pos = (end + 4) & ~3
        self.streams = streams
        tables, capacity = streams['#~']
        self.heaps = self.data[tables + 6]
        mask = unpack_from('<Q', self.data, tables + 8)[0]
        self.counts = [0] * 64
        pos = tables + 24
        for i in range(64):
            if mask >> i & 1:
                self.counts[i] = self.u32(pos)
                pos += 4
        check(not any(self.counts[45:]) and not self.counts[5], 'unexpected table')
        self.tables = {}
        for i, schema in enumerate(SCHEMAS):
            widths = [self.width(item) for item in schema.split()]
            self.tables[i] = pos, sum(widths), widths
            pos += sum(widths) * self.counts[i]
        check(pos <= tables + capacity, 'truncated tables')
        _, file_name, guid, _, _ = self.row(0, 1)
        self.file = self.string(file_name)
        check(self.file == path.name and guid and guid * 16 <= streams['#GUID'][1], 'bad module')
        self.mvid = str(UUID(bytes_le=self.block(streams['#GUID'][0] + (guid - 1) * 16, 16)))
        asm = self.row(32, 1)
        self.assembly = self.string(asm[7])
        self.version = '.'.join(map(str, asm[1:5]))
        self.nested = dict(self.row(41, i + 1) for i in range(self.counts[41]))
        self.first = [self.row(2, i + 1)[5] for i in range(self.counts[2])]
        check(self.first == sorted(self.first), 'bad owner ordering')

    def close(self):
        self.method.cache_clear()
        self.site.cache_clear()
        self.reference.cache_clear()
        self.data.close()

    def block(self, pos, size):
        check(pos >= 0 and size >= 0 and pos + size <= len(self.data), 'out of image')
        return self.data[pos:pos + size]

    def u16(self, pos):
        return unpack_from('<H', self.data, pos)[0]

    def u32(self, pos):
        return unpack_from('<I', self.data, pos)[0]

    def offset(self, rva):
        for section in self.sections:
            delta = rva - self.u32(section + 12)
            if 0 <= delta < self.u32(section + 16):
                return self.u32(section + 20) + delta
        raise ValueError(f'unmapped RVA {rva:x}')

    def width(self, item):
        if item in ('2', '4'):
            return int(item)
        if item in ('S', 'G', 'B'):
            return 4 if self.heaps & (1 << 'SGB'.index(item)) else 2
        if item.startswith('#'):
            return 4 if self.counts[int(item[1:])] >= 65536 else 2
        bits, *tables = CODED[item]
        return 4 if max(self.counts[x] for x in tables) >= 1 << (16 - bits) else 2

    def row(self, table, rid):
        check(0 < rid <= self.counts[table], f'invalid row {table}:{rid}')
        start, stride, widths = self.tables[table]
        pos = start + (rid - 1) * stride
        cells = []
        for width in widths:
            cells.append(self.u16(pos) if width == 2 else self.u32(pos))
            pos += width
        return tuple(cells)

    def string(self, index):
        base, size = self.streams['#Strings']
        check(0 <= index < size, 'bad string')
        end = self.data.find(b'\0', base + index, base + size)
        return self.block(base + index, end - base - index).decode('utf8')

    def blob(self, index):
        base, size = self.streams['#Blob']
        check(0 <= index < size, 'bad blob')
        pos = base + index
        first = self.data[pos]
        check(first < 224, 'bad compressed integer')
        width = 1 if first < 128 else 2 if first < 192 else 4
        length = int.from_bytes(self.block(pos, width), 'big') & {1: 127, 2: 0x3fff, 4: 0x1fffffff}[width]
        check(index + width + length <= size, 'truncated blob')
        return self.block(pos + width, length)

    def type_name(self, rid):
        check(0 < rid <= self.counts[2], 'invalid TypeDef')
        row = self.row(2, rid)
        namespace = self.string(row[2])
        owner = self.type_name(self.nested[rid]) + '+' if rid in self.nested else namespace + '.' if namespace else ''
        return owner + self.string(row[1])

    @lru_cache(maxsize=4096)
    def method(self, token):
        check(token.startswith('06') and len(token) == 8, 'expected MethodDef')
        rid = int(token[2:], 16)
        rva, impl, flags, name, signature, _ = self.row(6, rid)
        owner = self.type_name(bisect_right(self.first, rid))
        il = b''
        if rva and not impl & 3:
            pos = self.offset(rva)
            head = self.data[pos]
            if head & 3 == 2:
                start, size = pos + 1, head >> 2
            else:
                check(head & 3 == 3, 'invalid IL header')
                start, size = pos + 4 * (self.u16(pos) >> 12), self.u32(pos + 4)
            il = self.block(start, size)
        return Method(owner, self.string(name), self.blob(signature), impl, flags, rva, il)

    @lru_cache(maxsize=4096)
    def reference(self, token):
        table = int(token[:2], 16)
        rid = int(token[2:], 16)
        closed = ''
        if table == 43:
            coded, blob = self.row(43, rid)
            closed = self.blob(blob).hex()
            table, rid = (6, 10)[coded & 1], coded >> 1
        if table == 10:
            parent, name, sig = self.row(10, rid)
            return self.string(name), self.blob(sig).hex(), closed
        check(table == 6, 'invalid method operand')
        method = self.method(f'06{rid:06X}')
        return method.name, method.signature.hex(), closed

    @lru_cache(maxsize=4096)
    def site(self, caller, label, operand):
        il = self.method(caller).code
        pos = int(label[3:], 16)
        check(label.startswith('IL_') and 0 <= pos < len(il), 'site outside method')
        start = pos
        if il[pos:pos + 2] == b'\xfe\x16':
            check(pos + 6 <= len(il), 'truncated constrained prefix')
            constraint = int.from_bytes(il[pos + 2:pos + 6], 'little')
            table = constraint >> 24
            check(table in (1, 2, 27) and 0 < constraint & 0xffffff <= self.counts[table],
                  'bad constrained type')
            pos += 6
        check(pos + 5 <= len(il) and il[pos] in (0x28, 0x6f, 0x73) and
              int.from_bytes(il[pos + 1:pos + 5], 'little') == int(operand, 16),
              f'mismatched IL {caller} {label} {operand} bytes={il[start:pos+6].hex()}')
        return il[start:pos + 5].hex(), self.reference(operand)
