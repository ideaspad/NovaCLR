"""Differential gate for TASK-028 nullable Int16/UInt16, SByte/Byte or Char/Boolean. Exit 1 for any mismatch."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--hosts", required=True, type=Path)
parser.add_argument("--out", required=True, type=Path)
parser.add_argument("--edges", action="store_true", help="also check overflow, wrong boxes and fallbacks")
width = parser.add_mutually_exclusive_group()
width.add_argument("--bytes", action="store_true", help="exercise byte? and sbyte? instead of ushort? and short?")
width.add_argument("--char-bool", action="store_true", help="check char? and bool? with same-width box controls")
width.add_argument("--compound", action="store_true", help="check nullable local aliases, updates and exact boxes")
args = parser.parse_args()
if (args.char_bool or args.compound) and args.edges:
    parser.error("this mode already includes edge cases")
here = args.out.resolve()
hosts = args.hosts.resolve()
here.mkdir(parents=True)
if subprocess.check_output(["dotnet", "--version"], text=True).strip() != "10.0.403":
    raise RuntimeError("Expected .NET 10.0.403 SDK")
os.chdir(here)
os.environ["TEMP"] = os.environ["TMP"] = str(here)
os.environ.pop("PLATFORM", None)
sign_bit = 128 if args.bytes else 32768
pairs = [('U', 'byte', 'sbyte'), ('S', 'sbyte', 'byte')] if args.bytes else [
    ('U', 'ushort', 'short'), ('S', 'short', 'ushort')]
src = ['using System;', 'public static class Narrow {',
       f'static int Bits(int x) => x == int.MinValue ? {sign_bit} : x == int.MaxValue ? {sign_bit - 1} : x;',
       'static int Choose(int? v) => v ?? -987654;',
       'static object Opaque(object x) => x;']
methods = []
controls = []

def add(name, body, control=False):
    methods.append(name)
    if control:
        controls.append(name)
    src.append(f'public static int {name}(int x) {{ {body} }}')

add("ExistingUInt", "uint? a = x == 0 ? null : (uint)x; return (int)((uint?)Opaque(a) ?? 99u);", True)
add("ExistingInt", "int? a = x == 0 ? null : Bits(x); return Choose(a + 1);", True)
if args.compound:
    pairs = []
    compound_types = [('byte', 'sbyte'), ('sbyte', 'byte'), ('short', 'ushort'),
                    ('ushort', 'char'), ('char', 'ushort'), ('bool', 'byte'),
                    ('int', 'uint'), ('uint', 'int')]
    for t, peer in compound_types:
        tag = t.capitalize()
        raw = 'x > 0' if t == 'bool' else f'({t})Bits(x)'
        other = 'false' if t == 'bool' else f'({t})7'
        seed = 'true' if t == 'bool' else f'({t})1'
        src.append(f'static int Decode{tag}({t}? value) => !value.HasValue ? -70001 : '
                   + ('value.Value ? 1 : 0;' if t == 'bool' else '(int)value.Value;'))
        start = f'{t}? a = x == 0 ? null : {raw}; {t}? b = x == 1 ? null : {other}; '
        alias = start + f'ref {t}? cell = ref (x <= 0 ? ref a : ref b); '
        both = f'return Decode{tag}(a) * 31 + Decode{tag}(b);'
        box = f'return Decode{tag}(({t}?)Opaque(cell));'
        update = 'cell = !cell; ' if t == 'bool' else 'cell++; '
        add(tag+'ValueControl', start + f'a ??= b; return Decode{tag}(({t}?)Opaque(a));', True)
        add(tag+'Read', alias + box)
        add(tag+'Reset', alias + 'cell = null; ' + both)
        add(tag+'Assign', alias + f'cell = {seed}; ' + both)
        add(tag+'Update', alias + update + both)
        add(tag+'Coalesce', alias + f'cell ??= {seed}; ' + both)
        add(tag+'Copy', alias + f'{t}? copy = cell; cell = {seed}; return Decode{tag}(copy) * 7 + Decode{tag}(cell);')
        add(tag+'BoxBefore', alias + 'object old = Opaque(cell); ' + update
            + f'return Decode{tag}(({t}?)old) * 7 + Decode{tag}(({t}?)Opaque(cell));')
        add(tag+'WrongBox', alias + f'try {{ cell = ({t}?)Opaque(({peer})x); }} '
            'catch (InvalidCastException) { ' + both + ' } return 1234;')
        add(tag+'Rebind', alias + f'cell = {seed}; cell = ref b; ' + update + both)
        if t != 'bool':
            add(tag+'Checked', alias + 'try { checked { cell++; } } catch (OverflowException) { '
                + f'return Decode{tag}(cell) ^ 0x123456; }} ' + both)
if args.char_bool:
    pairs = []
    src.extend([
        'static int Code(bool? v) => v.HasValue ? (v.Value ? 1 : 0) : -1;',
        'static int Code(char? v) => v.HasValue ? v.Value : -1;',
        'static bool? Flag(int x) => x == 0 ? null : x > 0;',
        'static char? Unit(int x) => x == 0 ? null : (char)Bits(x);',
    ])
    for tag, t, peer, get, raw in [('C', 'char', 'ushort', 'Unit', '(char)Bits(x)'),
                                    ('B', 'bool', 'byte', 'Flag', '(x > 0)')]:
        one = f'{t}? a = x == 0 ? null : {raw}; '
        wrong = f'object v = x == 0 ? null : Opaque(({peer})Bits(x)); '
        add(tag+'Scalar', f'return ({t})Opaque({raw}) == {raw} ? 1 : 0;', True)
        add(tag+'Signature', f'return Code(({t}?)null);')
        add(tag+'Construct', f'return Code(({t}?){raw});')
        add(tag+'Return', f'return Code({get}(x));')
        add(tag+'Box', one + f'object v = Opaque(a); return v is {t} ? 1 : v is {peer} ? 2 : 0;')
        add(tag+'RoundTrip', one + f'return Code(({t}?)Opaque(a));')
        add(tag+'Unbox', f'object v = x == 0 ? null : Opaque({raw}); return Code(({t}?)v);')
        add(tag+'Is', one + f'return Opaque(a) is Nullable<{t}> ? 1 : 0;')
        add(tag+'AsMiss', wrong + f'return Code(v as {t}?);')
        add(tag+'WrongBox', wrong + f'try {{ return Code(({t}?)v); }} '
            'catch (InvalidCastException e) { return e.HResult; }')
        add(tag+'WrongPeer', one + f'try {{ return (({peer}?)Opaque(a)) ?? 17; }} '
            'catch (InvalidCastException e) { return e.HResult; }')
        add(tag+'EmptyValue', one + 'try { return Code(a.Value); } '
            'catch (InvalidOperationException e) { return e.HResult; }')
        add(tag+'Copy', one + f'{t}? copy = a; a = null; return Code(copy) + 2 * Code(a);')
    add('CFallback', 'return Unit(x).GetValueOrDefault((char)65535);')
    add('BFallback', 'return Flag(x).GetValueOrDefault(true) ? 1 : 0;')
    add('CZero', 'char? a = (char)x; return Code((char?)Opaque(a));')
    add('CUpper', 'char? a = x == 0 ? null : (char)0xd800; return Code((char?)Opaque(a));')
    add('CIncrement', 'char? a = Unit(x); a++; return Code(a);')
    add('CChecked', 'int? n = x == 0 ? null : x; try { return Code(checked((char?)n)); } '
        'catch (OverflowException e) { return e.HResult; }')
    add('BNot', 'return Code(!Flag(x));')
    add('BEquals', 'return Flag(x) == Flag(-x) ? 1 : 0;')
    for tag, op in [('And', '&'), ('Or', '|'), ('Xor', '^')]:
        add('B'+tag, f'return Code(Flag(x) {op} Flag(x + 1));')
for tag, t, other in pairs:
    one = f'{t}? a = x == 0 ? null : ({t})Bits(x); '
    both = one + f'{t}? b = x == 1 || x == 0 ? null : ({t})3; '
    src.append(f'static int Take{tag}({t}? a) => a.HasValue ? a.Value : -9;')
    src.append(f'static {t}? Give{tag}(int x) {{ {one} return a; }}')
    add(tag+'Scalar', f'return ({t})Opaque(({t})Bits(x));', True)
    add(tag+'Signature', f'return Take{tag}(null);')
    add(tag+'Construct', f'return Take{tag}(({t})Bits(x));')
    add(tag+'UnboxNoLocal', f'return Opaque(({t}?)Opaque(({t})x)) is {t} ? 1 : 0;')
    add(tag+'Return', f'Give{tag}(x); return x;')
    add(tag+'Local', one + 'return a.HasValue ? a.Value : -9;')
    add(tag+'Box', one + f'return Opaque(a) is {t} ? 1 : 0;')
    add(tag+'Unbox', f'object v = x == 0 ? null : Opaque(({t})Bits(x)); return (({t}?)v) ?? 42;')
    add(tag+'Is', f'return Opaque(({t})x) is Nullable<{t}> ? 1 : 0;')
    add(tag+'AsMiss', f'return (Opaque(({other})x) as {t}?) ?? 99;')
    add(tag+'RoundTrip',one + f'return (({t}?)Opaque(a)) ?? 43;')
    add(tag+'Widen',one + 'int? widened = a; return Choose(widened);')
    add(tag+'Narrow',f'int? n = x == 0 ? null : Bits(x); {t}? a = unchecked(({t}?)n); return a ?? 88;')
    add(tag+'Checked',one + f'long? n = a; {t}? r = checked(({t}?)n); return r ?? 87;')
    add(tag+'Compare',both+'return (a == b ? 1 : 0) | (a != b ? 2 : 0) | (a < b ? 4 : 0) | (a > b ? 8 : 0) | (a <= b ? 16 : 0) | (a >= b ? 32 : 0);')
    for op, symbol in [('Add','+'), ('Sub','-'), ('Mul','*'), ('Div','/'), ('Mod','%'),
                       ('And','&'), ('Or','|'), ('Xor','^'), ('ShiftL','<<'), ('ShiftR','>>')]:
        add(tag+op, both + f'return Choose(a {symbol} b);')
    add(tag+'Complement', one + 'return Choose(~a);')
    add(tag+'Negative', one + 'return Choose(-a);')
    add(tag+'Increment', one + 'a++; return a ?? 0;')
    add(tag+'Decrement', one + 'a--; return a ?? 0;')
    if args.bytes:
        # The host always supplies 0, 1, -1, int.MinValue and int.MaxValue.
        limits = (f'int? n = x == 0 ? null : x == 1 ? {t}.MaxValue : x == -1 ? {t}.MinValue '
                  f': x < 0 ? {t}.MinValue - 1 : {t}.MaxValue + 1; ')
        add(tag + 'CheckedLimits', limits + f'try {{ return checked(({t}?)n) ?? 41; }} '
            'catch (OverflowException e) { return e.HResult; }')
        add(tag + 'WrappingLimits', limits + f'return unchecked(({t}?)n) ?? 41;')
        add(tag + 'ReturnValue', f'return Give{tag}(x) ?? 42;')
    if args.edges:
        add(tag + 'CheckedOverflow',
            f'int? n = x == 0 ? null : x; try {{ return checked(({t}?)n) ?? 41; }} '
            'catch (OverflowException e) { return e.HResult; }')
        add(tag + 'WrongBox',
            f'object v = x == 0 ? null : Opaque(({other})x); '
            f'try {{ return (({t}?)v) ?? 17; }} catch (InvalidCastException e) {{ return e.HResult; }}')
        fallback = (255 if t == 'byte' else -128) if args.bytes else 6553
        add(tag + 'Fallback', one + f'return a.GetValueOrDefault(({t}){fallback});')
        add(tag + 'EmptyValue', one + 'try { return a.Value; } '
            'catch (InvalidOperationException e) { return e.HResult; }')
        add(tag + 'ThroughBox', one + f'object v = Opaque(a); return v is {t} ? 1 : v is {other} ? 2 : 0;')
add("Recovery", "return x;", True)
src.append("}")
Path("Narrow.cs").write_text("\n".join(src), encoding="utf8")
project = """<Project Sdk="Microsoft.NET.Sdk">
<PropertyGroup><TargetFramework>net10.0</TargetFramework><LangVersion>14</LangVersion>
<EnableDefaultCompileItems>false</EnableDefaultCompileItems><DebugType>none</DebugType>
<TreatWarningsAsErrors>true</TreatWarningsAsErrors>{output}</PropertyGroup>
<ItemGroup><Compile Include="{name}.cs"/>{ref}</ItemGroup></Project>
"""
Path("Narrow.csproj").write_text(project.format(name='Narrow', output='', ref=''))
Path("Oracle.csproj").write_text(project.format(name='Oracle', output='<OutputType>Exe</OutputType>',
                                               ref='<ProjectReference Include="Narrow.csproj"/>'))
Path("Oracle.cs").write_text(r"""
using System;
using System.IO;
using System.Reflection;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
using var il = new StreamWriter("il.tsv");
foreach (var m in typeof(Narrow).GetMethods(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static))
{
    var body = m.GetMethodBody();
    il.WriteLine($"{m.MetadataToken:X8}\t{m}\t{string.Join(",", body.LocalVariables)}\t{Convert.ToHexString(body.GetILAsByteArray())}");
    if (!m.IsPublic) continue;
    var call = m.CreateDelegate<Func<int,int>>();
    Console.Write($"Narrow\t{m.Name}");
    foreach (int x in new int[]{0, 1, -1, int.MinValue, int.MaxValue}) Console.Write($"\t{call(x)}");
    Console.WriteLine();
}
""")
subprocess.run(['dotnet','build','Oracle.csproj','-c','Release','--artifacts-path',str(here/'artifacts'),
                '-p:NuGetAudit=false','--nologo'], check=True)
out = Path("artifacts/bin/Oracle/release")
dll = out / "Narrow.dll"
rows = subprocess.check_output(['dotnet','--fx-version','10.0.14',out/'Oracle.dll'])
Path('cases.tsv').write_bytes(rows)
count = 61 + (10 if args.edges else 0) + (6 if args.bytes else 0)
if args.char_bool:
    count = 40
if args.compound:
    count = 90
if [r.split('\t')[1] for r in rows.decode().splitlines()] != methods or len(methods) != count:
    raise ValueError("reference coverage changed")
if args.bytes or args.char_bool:
    oracle = {name: list(map(int, values)) for _, name, *values in
              (row.split('\t') for row in rows.decode().splitlines())}
if args.bytes:
    for tag, minimum, maximum in [('U', 0, 255), ('S', -128, 127)]:
        overflow = -2146233066  # System.OverflowException
        expected = {
            'CheckedLimits': [41, maximum, minimum, overflow, overflow],
            'WrappingLimits': [41, maximum, minimum, maximum, minimum],
            'RoundTrip': [43, 1, 255, 128, 127] if tag == 'U' else [43, 1, -1, -128, 127],
        }
        if args.edges:
            expected['WrongBox'] = [17] + [-2147467262] * 4  # System.InvalidCastException
        for key, values in expected.items():
            if oracle[tag + key] != values:
                raise ValueError(f"reference changed: {tag}{key} {oracle[tag + key]}")
if args.char_bool:
    expected = {
        'CRoundTrip': [-1, 1, 65535, 32768, 32767],
        'BRoundTrip': [-1, 1, 0, 0, 1],
        'CZero': [0, 1, 65535, 0, 65535],
        'CUpper': [-1] + [0xd800] * 4,
    }
    for tag in ('B', 'C'):
        expected[tag + 'WrongBox'] = [-1] + [-2147467262] * 4
        expected[tag + 'WrongPeer'] = [17] + [-2147467262] * 4
    for name, values in expected.items():
        if oracle[name] != values:
            raise ValueError(f"reference changed: {name} {oracle[name]}")
print("Narrow.dll", hashlib.sha256(dll.read_bytes()).hexdigest())

def invalid_aliases():
    """Change only the compiled caller. The reference process never runs malformed IL."""
    bodies = {}
    for line in Path("il.tsv").read_text(encoding="utf8").splitlines():
        _, signature, _, body = line.split("\t")
        name = signature.split("(")[0].split()[-1]
        bodies[name] = bytes.fromhex(body)
    image = bytearray(dll.read_bytes())
    invalid = []
    for t, peer in compound_types:
        tag = t.capitalize()
        # The adjacent ldobj/box pair identifies the exact TypeSpec, independent of RID.
        def operand(prefix):
            match = re.search(rb"\x71(...\x1b)\x8c\1", bodies[prefix+'Read'], re.S)
            if not match:
                raise ValueError(f"missing typed read and box for {prefix}")
            return match[1]
        token, wrong = operand(tag), operand(peer.capitalize())
        if token == wrong:
            raise ValueError("missing closed nullable type distinction")
        # Mismatched load, mismatched store and read of an uninitialized byref local.
        for suffix, old, new in [
                ('Read', b'\x71' + token, b'\x71' + wrong),
                ('Assign', b'\x81' + token, b'\x81' + wrong),
                ('Copy', b'\x0c\x08\x71' + token, b'\x26\x08\x71' + token)]:
            name = tag + suffix
            body = bodies[name]
            if image.count(body) != 1 or body.count(old) != 1:
                raise ValueError(f"unexpected IL shape for {name}")
            pos = image.index(body) + body.index(old)
            image[pos:pos + len(old)] = new
            invalid.append(name)
    Path("invalid.dll").write_bytes(image)
    cases = {line.split("\t")[1]: line for line in rows.decode().splitlines()}
    Path("invalid.tsv").write_text(''.join(cases[name] + '\n' for name in invalid + ['Recovery']))
    return invalid


def check_rejections(host, invalid):
    result = subprocess.run([hosts / (host + ".exe"), "invalid.dll", "invalid.tsv"],
                            capture_output=True, text=True)
    Path(host + ".invalid.log").write_text(result.stdout + result.stderr, encoding="utf8")
    rejected = re.findall(r"^Narrow::(\w+) input=(-?\d+) .* status=3$", result.stderr, re.M)
    expected = [(name, str(x)) for name in invalid for x in (0, 1, -1, -2147483648, 2147483647)]
    if (result.returncode != 1 or rejected != expected or "sentinel overwritten" in result.stderr or
            "PASS Narrow::Recovery 5" not in result.stdout or
            "methods=25 rows=125 exceptions=0" not in result.stdout):
        raise ValueError(f"{host}: nullable alias rejection or recovery mismatch")
    print(host, "rejected", len(rejected), "invalid alias rows, recovery passed")


failed = False
if args.compound:
    invalid = invalid_aliases()
for host in ["priority_plain", "bcl_audit_host"]:
    run = subprocess.run([hosts / (host + ".exe"), dll, "cases.tsv"], capture_output=True, text=True)
    Path(host + ".log").write_text(run.stdout + run.stderr, encoding="utf8")
    passed = re.findall(r"^PASS Narrow::(\w+) 5$", run.stdout, re.M)
    if not set(controls).issubset(passed) or "sentinel overwritten" in run.stderr:
        raise ValueError(f"{host}: control or sentinel failure")
    if f"methods={count} rows={5 * count} exceptions=0" not in run.stdout or run.returncode not in (0, 1):
        raise ValueError(f"{host}: incomplete run")
    bad = [s for s in run.stderr.splitlines() if s.startswith("Narrow::")]
    print(host, "complete methods", len(passed), "status 5", sum(s.endswith("status=5") for s in bad))
    if bad:
        print("first mismatch", bad[0])
    if run.returncode or passed != methods or run.stderr.strip():
        failed = True
    elif args.compound:
        check_rejections(host, invalid)
raise SystemExit(int(failed))
