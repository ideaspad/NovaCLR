"""Compare .NET defaults to the observed win-x64 resource file, read strictly as data."""
from collections import Counter
import hashlib
from pathlib import Path
import struct
import sys


def check(condition, reason):
    if not condition:
        raise ValueError(reason)


def read_resources(path):
    data = path.read_bytes()
    check(hashlib.sha256(data).hexdigest() == "9eb4ec98c78e698e0c25e9088a5670eaad1e12ab4df066eb3803c495dc0031ce",
          "unrecognized resource snapshot")
    read = lambda offset: struct.unpack_from("<I", data, offset)[0]
    pe = read(60)
    optional = pe + 24
    check(data[pe:pe+4] == b"PE\0\0" and struct.unpack_from("<H", data, optional)[0] == 0x20b
          and read(optional+16) == 0, "expected PE32+ data file")
    directory = read(optional+112+16)
    first = optional + struct.unpack_from("<H", data, pe+20)[0]
    sections = [struct.unpack_from("<8sIIII", data, first+40*i)
                for i in range(struct.unpack_from("<H", data, pe+6)[0])]
    rva, raw = [(s[2], s[4]) for s in sections if s[0].rstrip(b"\0") == b".rsrc"][0]
    base = raw + directory - rva

    def children(offset):
        named, count = struct.unpack_from("<HH", data, offset+12)
        return dict(struct.unpack_from("<II", data, offset+16+8*i) for i in range(named, named+count))

    def folder(value):
        check(value & 0x80000000, "expected resource directory")
        return children(base+(value & 0x7fffffff))

    # dotnet/runtime v10.0.14 src/coreclr/dlls/mscorrc/resource.h
    # THREAD_ABORT, THREAD_INTERRUPTED and OUT_OF_MEMORY occupy one RT_STRING block.
    ids = (0x1aa4, 0x1aa5, 0x1aa6)
    group = folder(children(base)[6])
    languages = folder(group[(ids[0] >> 4)+1])
    check(len(languages) == 1, "ambiguous resource language")
    language, offset = next(iter(languages.items()))
    check(not offset & 0x80000000, "expected resource leaf")
    start, size = struct.unpack_from("<II", data, base+offset)
    content = data[raw+start-rva:raw+start-rva+size]
    index = 0
    result = {}
    for pos in range(16):
        units, = struct.unpack_from("<H", content, index)
        index += 2
        if pos + (ids[0] & ~15) in ids:
            result[pos+(ids[0] & ~15)] = content[index:index+2*units]
        index += 2*units
    check(index <= len(content) and all(result.values()), "truncated resource")
    print("RT_STRING language", language, "UTF-16 units", {hex(k): len(v)//2 for k,v in result.items()})
    return result


def lines(path):
    return [line.split("\t") for line in Path(path).read_text(encoding="utf-8-sig").splitlines()]


resources = read_resources(Path(sys.argv[1]))
profile, *rows = lines("oracle.tsv")
print("Runtime, culture, UI culture", profile)
kinds = {"System.OutOfMemoryException": 0x1aa6, "System.InsufficientMemoryException": 0x1aa6,
         "System.Threading.ThreadInterruptedException": 0x1aa5}
check(len(rows) == 21, "wrong oracle size")
results = {}
for key, state, code, units in rows:
    check(code == results.setdefault(key,code), "HResult varies by overload")
    value = bytes.fromhex(units)
    requested = state.split("-")[0]
    expected = {"null": resources[kinds[key]], "default": resources[kinds[key]],
                "empty": b"", "custom": "深度\0π".encode("utf-16le")}[requested]
    check(value == expected, f"{key} {state} does not match")
print("Microsoft reference only", len(rows), "HResults", results)
for evidence in ("actual.tsv", "trio.tsv"):
    counts = Counter()
    for expected, observed in zip(lines("expected.tsv"), lines(evidence), strict=True):
        name, arg, answer = expected
        s = observed
        check(len(s) == 15 and s[:3] == ["InitialMessage.Cases::"+name,arg,"invoke"], "wrong request")
        if s[3] == "0":
            check(s[4] == answer, f"{name} wrong result")
            counts["MATCH"] += 1
            continue
        check(s[5] == "8" and s[9:13] == ["0","0","1","1"], f"{name} unsafe refusal")
        if name in ("Interrupted","InterruptedLength") and evidence == "trio.tsv":
            check(s[3] == "6" and s[14] == "Messages.dll" and s[13] == "Assembly identity not found",
                  "unresolved dependency changed")
            counts["missing Thread"] += 1
        else:
            check(name not in ("Arithmetic","ExplicitMemory","EmptyMemory") and s[3] == "8" and
                  int(s[6]) == 0x060005a4 and int(s[7]) == 5 and s[14] == "System.Private.CoreLib.dll",
                  f"{name} unexpected first refusal {s[13:]}")
            counts["carrier blocked"] += 1
    check(sum(counts.values()) == 18, "wrong request count")
    print(evidence, dict(counts))
