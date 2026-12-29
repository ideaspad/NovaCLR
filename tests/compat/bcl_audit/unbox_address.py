"""Typed unbox addresses. Emit IL into Roslyn-generated methods with matching signatures."""
import argparse
from pathlib import Path
import json
import shutil
import subprocess

from sum_il import SDK, PATCH, IMAGES, check_files

TYPES = {"Byte": "byte", "SByte": "sbyte", "Char": "char", "Int16": "short", "UInt16": "ushort",
         "Int32": "int", "UInt32": "uint", "Int64": "long", "UInt64": "ulong",
         "IntPtr": "nint", "UIntPtr": "nuint", "Single": "float", "Double": "double", "Half": "Half"}
INDIRECT = {"Int16": (0x48, 0x53), "UInt32": (0x4b, 0x54), "Int64": (0x4c, 0x55),
            "IntPtr": (0x4d, 0xdf), "Single": (0x4e, 0x56), "Double": (0x4f, 0x57)}


def fixture():
    code = ["""using System;
using System.Reflection;
using System.Runtime.CompilerServices;
public static class BoxProbe
{
    public static int Bad(int x)
    {
        try { return (int)Read<uint>(x); }
        catch (InvalidCastException) { return -31; }
    }
    public static int BadHalf(int x)
    {
        try { return BitConverter.HalfToUInt16Bits(Read<Half>((ushort)x)); }
        catch (InvalidCastException) { return -32; }
    }
    public static int Missing(int x)
    {
        try { return (int)Read<long>(null); }
        catch (NullReferenceException) { return -33; }
    }"""]
    calls = "GC.Collect(); " * 9
    code += [f"    static T Read<T>(object o) {{ {calls}return (T)o; }}",
             f"    static T Alias<T>(T x, T y) {{ object o = x; {calls}return (T)o; }}",
             "    static T Local<T>(T x, T y) { ref T p = ref x; "
             "for (int i = 0; i < 3; i++) { GC.Collect(); p = y; } "
             "object o = p; GC.Collect(); return (T)o; }"]
    tests = ["Bad", "BadHalf", "Missing"]
    for kind, tag in TYPES.items():
        value = f"unchecked(({tag})x)"
        body = "unchecked((int)@)"
        seed = f"({tag})42"
        if kind == "Half":
            value = "BitConverter.UInt16BitsToHalf((ushort)x)"
            seed = "BitConverter.UInt16BitsToHalf(42)"
            body = "BitConverter.HalfToUInt16Bits(@)"
        if kind in ("Int64", "UInt64", "IntPtr", "UIntPtr"):
            value = f"unchecked(({tag})((long)x << 32))"
            body = "(int)((long)@ >> 32)"
        if kind == "Single":
            value = "BitConverter.Int32BitsToSingle(x)"
            body = "BitConverter.SingleToInt32Bits(@)"
        if kind in INDIRECT:
            code.append(f"    static {tag} Raw{kind}({tag} x, {tag} y) "
                        f"{{ object o = x; {calls}return ({tag})o; }}")
        for prefix in ["Alias", "Local"] + (["Raw"] if kind in INDIRECT else []):
            name = ("Check" if prefix == "Raw" else prefix) + kind
            fn = prefix + kind if prefix == "Raw" else prefix + f"<{tag}>"
            result = body.replace("@", f"{fn}({seed}, {value})")
            code.append(f"    public static int {name}(int x) => {result};")
            tests.append(name)
    code += ["""    public static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            foreach (var m in typeof(BoxProbe).GetMethods(BindingFlags.NonPublic | BindingFlags.Static))
            {
                var b = m.GetMethodBody();
                Console.WriteLine($"{m.Name} {Convert.ToHexString(b.GetILAsByteArray())} {b.LocalVariables.Count}");
            }
            return;
        }"""]
    for name in tests:
        cells = "\\t".join(f"{{{name}({x})}}" for x in ("0", "1", "-1", "int.MinValue", "int.MaxValue"))
        code.append(f'        Console.WriteLine($"BoxProbe\\t{name}\\t{cells}");')
    code += ["    }", "}"]
    return ("\n".join(code) + "\n").encode("ascii"), tests


def emit(data, dotnet, source):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    (data / "BoxProbe.cs").write_bytes(source)
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (data / "BoxProbe.runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig", "-optimize+",
                    "-warnaserror+", "-deterministic+", "-out:BoxProbe.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], "BoxProbe.cs"],
                   cwd=data, check=True, timeout=100)
    layout = subprocess.check_output([dotnet, "BoxProbe.dll", "inspect"], cwd=data, timeout=30)
    (data / "layout.txt").write_bytes(layout)
    return layout.decode().splitlines()



def rewrite(data, layout):
    dll = data / "BoxProbe.dll"
    image = dll.read_bytes()
    methods = {k: (bytes.fromhex(v), int(locals_)) for k, v, locals_ in (line.split() for line in layout)}
    gc = methods["Read"][0][:5]
    if gc[0] != 0x28 or gc[-1] != 0x0a or set(methods) != {"Alias", "Local", "Read", *["Raw" + k for k in INDIRECT]}:
        raise ValueError("unexpected Roslyn method set")
    listing = []
    for name, (old, locals_) in methods.items():
        tag = old[-5:-1]
        if old[-6] != 0xa5 or old[-1] != 0x2a or image.count(old) != 1:
            raise ValueError(f"ambiguous IL template {name}")
        unbox = b"\x79" + tag
        load, store = b"\x71" + tag, b"\x81" + tag
        if name.startswith("Raw"):
            get, put = INDIRECT[name[3:]]
            load, store = bytes([get]), bytes([put])
        if name == "Read":
            body = b"\x02" + unbox + load
        else:
            # No reference to the original object survives either collection.
            body = b"\x02\x8c" + tag + unbox
            if name == "Local":
                if locals_ != 2 or old[:3] != b"\x0f\x00\x0a":
                    raise ValueError("expected a local spilling ref T")
                body += b"\x0a" + gc + b"\x06\x03" + store + gc + b"\x06" + load
            else:
                body += b"\x25" + gc + b"\x03" + store + gc + load
        if len(body) >= len(old):
            raise ValueError("short IL template")
        code = body.ljust(len(old) - 1, b"\0") + b"\x2a"
        image = image.replace(old, code)
        listing.append(f"{name} {code.hex()}")
    dll.write_bytes(image)
    (data / "rewritten.txt").write_text("\n".join(listing) + "\n", encoding="ascii")


def variants(out, host, dotnet, runtime, data, records):
    # A second observer reads the original box via unbox.any, not through
    # the address used for the write. Reuse the same instantiations as Alias.
    templates = {k: bytes.fromhex(row) for k, row in
                 (line.split() for line in (data / "rewritten.txt").read_text().splitlines())}
    image = (data / "BoxProbe.dll").read_bytes()
    alias = templates["Alias"]
    tag = alias[2:6]
    short = templates["RawInt16"][2:6]
    box = alias[:6]
    borrow = alias[:11]
    collect = alias[12:17]
    by_name = {row[1]: "\t".join(row) + "\n" for row in records}
    cases = [
        ("writeback", "Alias", box + b"\x25\x79" + tag + b"\x03\x81" + tag + collect + b"\xa5" + tag,
         [k for k in by_name if k.startswith("Alias")], None),
        ("pointee", "Alias", borrow + b"\x03\x81" + short + b"\x02", ["AliasUInt16"], "mismatched box access"),
        ("native", "Alias", borrow + b"\x4c", ["AliasIntPtr"], "mismatched box access"),
        ("unassigned", "Local", b"\x06\x71" + tag, ["LocalHalf"], "use of uninitialized variable"),
        ("escape", "Alias", borrow, ["AliasHalf"], "operand type mismatch"),
    ]
    for name, method, new, selected, reason in cases:
        old = templates[method]
        if image.count(old) != 1 or len(new) >= len(old):
            raise ValueError("unexpected IL template")
        code = new.ljust(len(old) - 1, b"\0") + b"\x2a"
        dll = out / (name + ".dll")
        dll.write_bytes(image.replace(old, code))
        if reason is None:
            oracle = subprocess.check_output(
                [dotnet, "exec", "--runtimeconfig", data / "BoxProbe.runtimeconfig.json", dll], timeout=90)
            (out / "writeback-coreclr.tsv").write_bytes(oracle)
            if [line.split("\t") for line in oracle.decode().splitlines()] != records:
                raise ValueError("direct writeback disagrees with address reads")
        tsv = out / (name + ".tsv")
        tsv.write_text("".join(by_name[k] for k in selected), encoding="ascii")
        proc = subprocess.run([host, "--load", runtime / "System.Runtime.dll",
                               "--load", runtime / "System.Private.CoreLib.dll", dll, tsv],
                              capture_output=True, timeout=90)
        log = proc.stdout + proc.stderr
        (out / (name + ".log")).write_bytes(log)
        if reason is None:
            ok = not proc.returncode and f"rows={5 * len(selected)} exceptions=0".encode() in log
        else:
            ok = proc.returncode == 1 and log.count(b"status=3") == 5 and log.count(reason.encode()) == 5
        if not ok:
            raise ValueError(f"{name} mismatch {log[:360]}")
        print(name, "PASS", 5 * len(selected), "reject" if reason is not None else "rows")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--replay", type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, {"System.Private.CoreLib.dll": IMAGES["System.Private.CoreLib.dll"]})
    data = args.replay.resolve() if args.replay else out
    code, tests = fixture()
    if not args.replay:
        rewrite(data, emit(data, dotnet, code))
        with (data / "oracle.tsv").open("xb") as stream:
            subprocess.run([dotnet, "BoxProbe.dll"], cwd=data, stdout=stream, timeout=90, check=True)
    if (data / "BoxProbe.cs").read_bytes() != code:
        raise ValueError("stale C# source")
    oracle = data / "oracle.tsv"
    records = [line.split("\t") for line in oracle.read_text().splitlines()]
    if [row[1] for row in records] != tests or any(len(row) != 7 for row in records):
        raise ValueError("incomplete oracle")
    proc = subprocess.run([args.host.resolve(), "--load", runtime / "System.Runtime.dll",
                           "--load", runtime / "System.Private.CoreLib.dll", data / "BoxProbe.dll",
                           oracle], capture_output=True, timeout=120)
    log = proc.stdout + proc.stderr
    (out / "host.log").write_bytes(log)
    print(log.decode(errors="replace")[-360:])
    if proc.returncode or f"methods={len(tests)} rows={len(tests) * 5} exceptions=0".encode() not in log:
        raise ValueError("NovaCLR mismatch")
    variants(out, args.host.resolve(), dotnet, runtime, data, records)


if __name__ == "__main__":
    main()

