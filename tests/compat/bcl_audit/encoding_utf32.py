"""Run the four UTF-32 differential probes with matching .NET 10 runtime files.

python -B tests/compat/bcl_audit/encoding_utf32.py --hosts HOSTS --out NEW
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys

from decimal_cases import CORE, IMAGES, digest
from migration import require
from string_char_edges import invoke
from sum_il import PATCH, SDK, check_files

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from joint_pe import Image
sys.path.pop(0)

CASES = ["Utf32BasicAndPreamble", "Utf32BigEndianAndStrict", "GetEncodingByCodeAndName",
         "Utf32SpansAndStackalloc"]
REQUIRED = {
    "System.Text.Encoding::get_UTF32",
    "System.Text.Encoding::GetEncoding",
    "System.Text.EncodingTable::GetCodePageFromName",
    "System.Text.UTF32Encoding::GetByteCount",
    "System.Text.UTF32Encoding::GetBytes",
    "System.Text.UTF32Encoding::GetCharCount",
    "System.Text.UTF32Encoding::GetChars",
    "System.Text.UTF32Encoding::GetPreamble",
    "System.Text.UTF32Encoding::get_Preamble",
    "System.Text.EncoderExceptionFallbackBuffer::Fallback",
    "System.Text.DecoderExceptionFallbackBuffer::Fallback",
}


def prepare(dotnet, out):
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "EncodingUtf32.dll"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(Path(__file__).with_name("EncodingUtf32.cs.in"), out / "EncodingUtf32.cs")
    subprocess.run([dotnet, csc, "-nologo", "-nostdlib+", "-noconfig", "-langversion:14", "-optimize+",
                    "-warnaserror+", "-deterministic+", "-out:" + caller.name,
                    *["-r:" + str(r) for r in sorted(refs.glob("*.dll"))], "EncodingUtf32.cs"],
                   cwd=out, check=True, timeout=150)
    oracle = out / "oracle.tsv"
    with oracle.open("xb") as output:
        subprocess.run([dotnet, caller], cwd=out, stdout=output, check=True, timeout=90)
    rows = [line.split("\t") for line in oracle.read_text(encoding="ascii").splitlines()]
    require([row[1] for row in rows] == CASES and all(len(row) == 7 and row[0] == "Entry" for row in rows),
            "unexpected oracle rows")
    return caller, oracle


def check_events(app, core, files):
    # Construction and CodePage properties are separate boundaries. The
    # migrated accessors, lookups, and transcoding calls must not fall back.
    for row in files[0].read_text("utf-8").splitlines():
        entry, _, opcode, operand, *_ = row.split("\t")
        if opcode == "100E4":
            require((entry, int(operand, 16)) in {
                ("Entry::Utf32BigEndianAndStrict", 0x10C),
                ("Entry::GetEncodingByCodeAndName", 0x10D),
            }, "unexpected legacy TextCodec " + row)
    stack, entered, unwinds = [], Counter(), Counter()
    seen = set()
    for row in files[1].read_text("utf-8").splitlines():
        entry, source, caller, label, member, destination, token, symbol, event = row.split("\t")
        if not stack and not (source == app.sha and symbol.startswith(
                ("System.Text.Encoding::", "System.Text.UTF32Encoding::"))):
            continue
        require(source in (app.sha, CORE) and destination == CORE, "image mismatch")
        owner = app if source == app.sha else core
        owner.site(caller, label, member)
        method = core.method(token)
        require(symbol == method.full_name, "wrong managed target " + symbol)
        key = (entry, source, caller, label, member, token)
        if event in ("enter", "service"):
            if source == CORE:
                require(stack and stack[-1][-1] == caller, "broken managed stack")
            else:
                require(not stack and event == "enter", "unexpected root")
                seen.add(entry)
            if event == "enter":
                require(method.ordinary_il(), "managed target has no IL " + symbol)
                stack.append(key)
                entered[symbol] += 1
        else:
            require(event in ("return", "unwind") and stack and stack.pop() == key, "unbalanced " + symbol)
            if event == "unwind":
                unwinds[entry] += 1
    require(not stack and seen == {"Entry::" + name for name in CASES}, "missing caller or unclosed event")
    require(not REQUIRED.difference(entered), "missing IL " + str(sorted(REQUIRED.difference(entered))))
    require(unwinds["Entry::Utf32BigEndianAndStrict"] >= 10, "missing strict fallback unwind")
    require(unwinds["Entry::GetEncodingByCodeAndName"] >= 20, "missing lookup unwind")
    return entered


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    out, hosts = args.out.resolve(), args.hosts.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, IMAGES)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    caller, oracle = prepare(dotnet, out)
    app, core = Image(caller, digest(caller)), Image(images[1], CORE)
    try:
        for label, deps in (("forward", images), ("reverse", images[::-1])):
            rc, stdout, stderr, files = invoke(hosts, out, caller, deps, label, oracle)
            require(rc == 0 and not stderr and b"methods=4 rows=20 exceptions=0" in stdout, label + " differential")
            entered = check_events(app, core, files)
            print(label, "UTF-32 4 methods 20 rows", sum(entered.values()), "CoreLib IL entries")
    finally:
        core.close()
        app.close()
    single = out / "single.tsv"
    single.write_bytes(oracle.read_bytes().splitlines(True)[0])
    for label, deps in (("missing", images[:1]), ("duplicate", images + images[1:]), ("no_facade", images[1:])):
        rc, stdout, stderr, files = invoke(hosts, out, caller, deps, label, single)
        require(rc == 1 and b"PASS " not in stdout and stderr.count(b"actual=-2147483648 status=5") == 5
                and b"sentinel overwritten" not in stderr and all(f.stat().st_size == 0 for f in files),
                label + " refusal")
    rc, stdout, stderr, _ = invoke(hosts, out, caller, [], "bare", single)
    require(rc == 0 and not stderr and b"PASS Entry::Utf32BasicAndPreamble 5" in stdout, "bare load")


if __name__ == "__main__":
    main()
