"""TASK-054 paired sign/bit differential for the managed Single and Double methods.

python -B tests/compat/bcl_audit/signed_patterns.py --hosts HOSTS --runtime FX --out NEW
Use Windows x64, SDK 10.0.403, .NET 10.0.14 and matching plain and audit hosts.
Exit 0 requires both hosts to pass the reference, report every deliberately wrong
expectation with ABI status 0, and match all bit patterns and managed call sites.
"""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from float_bits import check_patterns
from math_cases import cast, choose
from migration import require
from scalar_cases import framework
from signed_cases import SETUP, SIGNED, int32, witness


SEED = 0x4E6F7661434C5208
PER_WIDTH = 640
MASK32 = (1 << 32) - 1
# The caller includes every input literal. A compiler or corpus change needs a fresh IL review.
CALLER = "6bc7f8aa4ac991251149532e14cec9bf498402c15a2b05a3aea4481f9c945d81"
COLUMNS = {32: ("SignS", "RawS"), 64: ("SignD", "RawLo", "RawHi")}


def magnitudes(width):
    """Fixed SplitMix64 stream, paired with each sign after selecting the magnitude."""
    mask = (1 << 64) - 1
    state = SEED ^ width
    while True:
        state = (state + 0x9E3779B97F4A7C15) & mask
        z = state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & mask
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & mask
        yield (z ^ (z >> 31)) & ((1 << (width - 1)) - 1)


def vectors(width):
    minimum = 1 << (23 if width == 32 else 52)
    quiet = minimum >> 1
    infinity = (1 << (width - 1)) - minimum
    one = infinity // 2 - quiet
    edges = [0, 1, 2, 3, quiet - 1, quiet, quiet + 1, minimum - 2, minimum - 1, minimum, minimum + 1,
             one - 1, one, one + 1, infinity - 2, infinity - 1, infinity, infinity + 1, infinity + 2,
             infinity + quiet - 1, infinity + quiet, infinity + quiet + 1, infinity + minimum - 2,
             infinity + minimum - 1]
    if width == 64:
        edges.extend([MASK32, 1 << 32, infinity + (1 << 32), infinity + (1 << 31),
                      infinity + quiet + (1 << 32), infinity + 0xDEADBEEF])
    samples = dict.fromkeys(edges, "edge")
    source = magnitudes(width)
    for kind in ("sNaN", "qNaN", "subnormal", "normal"):
        stop = PER_WIDTH // 2 if kind == "normal" else len(samples) + 40
        while len(samples) < stop:
            x = next(source)
            if kind == "sNaN":
                x = infinity | ((x & (quiet - 1)) or 1)
            elif kind == "qNaN":
                x = infinity | quiet | (x & (quiet - 1))
            elif kind == "subnormal":
                x = (x & (minimum - 1)) or 1
            elif not minimum <= x < infinity:
                continue
            samples.setdefault(x, kind)
    for x, family in samples.items():
        if x <= infinity:
            category = "inf" if x == infinity else "normal" if x >= minimum else "subnormal" if x else "zero"
        else:
            category = "qNaN" if x & quiet else "sNaN"
        for sign in (0, 1):
            yield x | (sign << (width - 1)), family, category


def entries(width, patterns):
    tag, integer = ("S", "int") if width == 32 else ("D", "long")
    setup = "Input" + tag
    load = SETUP[setup][1].replace("::", ".")
    for start in range(0, PER_WIDTH, len(INPUTS)):
        samples = patterns[start:start + len(INPUTS)]
        raw = choose([cast(integer, f"0x{p:0{width // 4}X}UL") for p in samples])
        for column in COLUMNS[width]:
            sign = column.startswith("Sign")
            key = ("Negative" if sign else "Bits") + tag
            value = f"System.{SIGNED[key][2]}({load}({raw}))"
            if sign:
                value = f"({value} ? 1 : 0)"
            elif column == "RawHi":
                value = f"((ulong){value} >> 32)"
            shift = width - 1 if sign else 32 if column == "RawHi" else 0
            name = f"{column}_{start // len(INPUTS):03d}"
            yield name, cast("int", value), (setup, key), [int32(p >> shift) for p in samples]


ORACLE = r"""
    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception("runtime");
        var core = typeof(object).Module;
        Console.Error.WriteLine(core.FullyQualifiedName);
        Console.Error.WriteLine(core.ModuleVersionId);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var m in typeof(Entry).GetMethods(System.Reflection.BindingFlags.Public |
            System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.DeclaredOnly))
        {
            if (m.Name == "Main") continue;
            var convert = m.CreateDelegate<Converter<int,int>>();
            Console.WriteLine("Entry\t" + m.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, convert)));
            var il = m.GetMethodBody().GetILAsByteArray();
            // Scan the generated scalar selector, rejecting any instruction outside the reviewed recipe.
            for (int i = 0; i < il.Length; )
            {
                int site = i, op = il[i++];
                if (op == 0xFE && il[i] is >= 1 and <= 5) {
                    i++;
                    continue;
                }
                if (op == 0x28)
                {
                    int raw = BitConverter.ToInt32(il, i);
                    var target = m.Module.ResolveMethod(raw);
                    if (!target.IsStatic || target.Module != core) throw new Exception("target");
                    Console.Error.WriteLine($"{m.Name}\t{m.MetadataToken:X8}\tIL_{site:X4}\t{raw:X8}\t" +
                        $"{target.MetadataToken:X8}\t{target.DeclaringType.FullName}::{target.Name}\t" +
                        Convert.ToHexString(m.Module.ResolveSignature(raw)));
                }
                i += op switch {
                    0x02 or 0x15 or 0x16 or 0x17 or 0x18 or 0x19 or 0x1A or 0x1B or 0x1C or 0x1D or 0x1E
                        or 0x2A or 0x64 or 0x65 or 0x69 or 0x6A or 0x6D or 0x6E => 0,
                    0x1F or (>= 0x2B and <= 0x37) => 1,
                    0x20 or 0x28 or (>= 0x38 and <= 0x44) => 4,
                    0x21 => 8,
                    _ => throw new Exception($"{m.Name} unexpected opcode {op:X2}")
                };
                if (i > il.Length) throw new Exception("truncated");
            }
        }
    }
}
"""

def prepare(out, vectors_by_width):
    code = ["using System;", "public static class Entry", "{"]
    order, predicted = {}, {}
    table = ["width\tindex\tuword_hex\tcategory\tgenerator"]
    for width, cases in vectors_by_width.items():
        patterns = [p for p, _, _ in cases]
        check_patterns(width, patterns, PER_WIDTH)
        table.extend(f"{width}\t{i}\t{p:0{width // 4}X}\t{kind}\t{family}"
                     for i, (p, family, kind) in enumerate(cases))
        for name, value, calls, words in entries(width, patterns):
            code.append(f"    public static int {name}(int x) => {value};")
            order[name], predicted[name] = calls, words
    (out / "patterns.tsv").write_text("\n".join(table) + "\n", encoding="ascii")
    caller = build(out / "caller", "SignedRandom", "\n".join([*code, ORACLE]), "<OutputType>Exe</OutputType>" + PROJECT)
    require(digest(caller) == CALLER, "caller drift, review SDK, selectors and input patterns")
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=180, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    image, _, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(image)) == CORE, "reference CoreLib drift")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="utf8")
    sites = defaultdict(list)
    for line in metadata:
        name, *site = line.split("\t")
        sites[name].append(site)
    require(len(order) == 640 and set(sites) == set(order), "method inventory")
    reference, dispatch, events = {}, [], []
    for index, (name, row) in enumerate(zip(order, proc.stdout.decode("ascii").splitlines(), strict=True), 1):
        owner, method, *values = row.split("\t")
        require((owner, method) == ("Entry", name), "oracle order " + name)
        reference[name] = list(map(int, values))
        require(reference[name] == predicted[name], "reference vs integer bits " + name)
        setup, target = order[name]
        _, _, api, token, signature, _ = SIGNED[target]
        wanted = [SETUP[setup][:3], (token, "System." + api.replace(".", "::"), signature)]
        for site, expected in zip(sites[name], wanted, strict=True):
            require(site[0] == f"{0x06000000 + index:08X}" and site[2].startswith("0A")
                    and tuple(site[3:]) == expected, "wrong overload or caller " + name)
        pairs, frames = witness(name, order[name], sites, CALLER, None, "managed")
        dispatch.extend(pairs)
        events.extend(frames)
    return caller, reference, dispatch, events


def reconstruct(vectors_by_width, actual):
    lines = ["bits\tindex\tcategory\tinput_hex\tobserved_hex\tnegative"]
    for width, cases in vectors_by_width.items():
        for index, (pattern, _, kind) in enumerate(cases):
            batch, offset = divmod(index, len(INPUTS))
            words = [actual[f"{c}_{batch:03d}", INPUTS[offset]][0] for c in COLUMNS[width]]
            raw = sum((word & MASK32) << (32 * i) for i, word in enumerate(words[1:]))
            require(raw == pattern, f"wrong payload {width}/{index}")
            require(words[0] == raw >> (width - 1), f"wrong sign {width}/{index}")
            lines.append(f"{width}\t{index}\t{kind}\t{pattern:0{width // 4}X}\t{raw:0{width // 4}X}\t{words[0]}")
    return "\n".join(lines) + "\n"


def check_trace(dispatch, events, pairs, frames):
    require(dispatch == pairs, "wrong dispatch")
    require(events == frames, "wrong managed trace")


def negative_controls(cases, actual, dispatch, events):
    """Flip a sign, quiet bit, low payload and high word, then falsify isolated trace copies."""
    rejected = []

    def reject(label, reason, check):
        try:
            check()
        except ValueError as error:
            require(str(error).startswith(reason), "unexpected rejection " + label)
            rejected.append(label)
            return
        raise ValueError("accepted " + label)

    for width, column, kind, bit in ((32, "SignS", "zero", 0), (64, "SignD", "zero", 0),
                                     (32, "RawS", "sNaN", 22), (64, "RawLo", "qNaN", 7),
                                     (64, "RawHi", "sNaN", 19), (64, "RawHi", "subnormal", 7)):
        index = next(i for i, (p, _, c) in enumerate(cases[width]) if c == kind and p >> (width - 1))
        batch, offset = divmod(index, len(INPUTS))
        key = f"{column}_{batch:03d}", INPUTS[offset]
        changed = {**actual, key: (actual[key][0] ^ (1 << bit), 0)}
        reason = "wrong sign" if column.startswith("Sign") else "wrong payload"
        reject(column + "-" + kind, reason, lambda: reconstruct(cases, changed))
    pair = next(i for i, row in enumerate(dispatch) if row[2] == "20000")
    alias = dispatch.copy()
    alias[pair] = [*dispatch[pair][:2], "100E5", *dispatch[pair][3:]]
    reject("native alias", "wrong dispatch", lambda: check_trace(dispatch, events, alias, events))
    service = next(i for i, row in enumerate(events) if row[-1] == "service")
    swapped = events.copy()
    swapped[service] = [*events[service][:4], "2B000235", *events[service][5:]]
    reject("wrong BitCast", "wrong managed trace", lambda: check_trace(dispatch, events, dispatch, swapped))
    reject("missing return", "wrong managed trace", lambda: check_trace(dispatch, events, dispatch, events[:-1]))
    return rejected


def verify(hosts, runtime, out):
    images = framework(runtime)
    out.mkdir(parents=True)
    cases = {width: list(vectors(width)) for width in COLUMNS}
    caller, reference, pairs, frames = prepare(out, cases)
    inputs = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *images, caller,
              out / "patterns.tsv", out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {path: digest(path) for path in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {path.name}\n" for path, h in hashes.items()), encoding="ascii")
    total = f"NovaCLR priority methods={len(reference)} rows={len(reference) * len(INPUTS)} exceptions=0"
    for label, flip in (("normal", 0), ("flipped", 1)):
        selected = {k: [word ^ flip for word in words] for k, words in reference.items()}
        actual, dispatch, managed = invoke(hosts, out, label, images, caller, selected)
        events = [row.split("\t") for row in managed.read_text(encoding="ascii").splitlines()]
        check_trace(dispatch, events, pairs, frames)
        # invoke() already requires identical logs and exits. A wrong expectation forces
        # a real ABI result for every input, including normally silent successful calls.
        log = (out / f"{label}.priority_plain.log").read_text(encoding="utf8").splitlines()
        if flip:
            expected = [f"Entry::{name} input={x} expected={v ^ 1} actual={v} status=0"
                        for name, words in reference.items() for x, v in zip(INPUTS, words, strict=True)]
            require(log == [total, *expected], "missing or incorrect reported value")
        else:
            require(log == [*(f"PASS Entry::{name} 5" for name in reference), total], "normal host failure")
        print(f"PASS {label} {total}", flush=True)

    observed = reconstruct(cases, actual)
    (out / "observed.tsv").write_text(observed, encoding="ascii", newline="\n")
    rejected = negative_controls(cases, actual, dispatch, events)
    require(all(digest(path) == h for path, h in hashes.items()), "inputs changed during execution")
    summary = {"seed": hex(SEED), "patterns": sum(map(len, cases.values())), "methods": len(reference),
               "rows": len(actual), "host_negative_controls": len(expected), "rejected": rejected,
               "dispatch": len(dispatch), "events": Counter(r[-1] for r in events),
               "enters": Counter(r[6] for r in events if r[-1] == "enter"),
               "bitcasts": Counter(r[4] for r in events if r[-1] == "service"),
               "actual_sha256": digest(out / "observed.tsv")}
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="ascii")
    print("PASS", json.dumps(summary))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())
