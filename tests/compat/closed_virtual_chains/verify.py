"""Imported closed virtual ancestry, hidden slots, covariant overrides and retained targets."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NAMES = ("Control", "Inherit", "Replace", "Hidden", "Groups", "Save", "Restore",
         "Covariant", "Narrow", "SaveLabel", "RestoreLabel", "NotesCall", "SaveDetail",
         "RestoreDetail", "Other")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def reference(work, folder):
    env = {k: v for k, v in os.environ.items() if k.casefold() not in {"lib", "platform"}}

    def call(*args):
        return subprocess.check_output(args, cwd=work, env=env, timeout=300).decode("utf-8").splitlines()

    (work / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="utf-8")
    require(call("dotnet", "--version") == ["10.0.403"], "SDK changed")
    if folder is None:
        call("dotnet", "build", HERE / "ChainApp.csproj", "-m:1", "--artifacts-path", work, "-c", "Release")
        folder = work / "bin/ChainApp/release"
    app = folder / "ChainApp.dll"
    cmd = ("dotnet", "--fx-version", "10.0.14", app)
    rows = call(*cmd)
    require(rows[0] == "10.0.14" and len(rows) == len(NAMES) + 1, "incomplete .NET 10 reference")
    for name, line in zip(NAMES, rows[1:], strict=True):
        parts = line.split("\t")
        require(len(parts) == 7 and parts[:2] == ["ChainApp", name], f"bad reference row {line}")
    listing = call(*cmd, "sites")
    (work / "oracle.tsv").write_text("\n".join(rows[1:]) + "\n", encoding="utf-8")
    (work / "sites.txt").write_text("\n".join(listing) + "\n", encoding="utf-8")
    return app, dict(zip(NAMES, rows[1:], strict=True)), listing


def variants(image, listing):
    methods, specs, maps = {}, {}, {}
    for line in listing:
        tag, key, *fields = line.split()
        if tag == "METHOD":
            token, position, flags, signature, body = fields
            methods[key] = (int(token, 16), int(position), int(flags, 16), signature, bytes.fromhex(body))
        elif tag == "SPEC":
            specs[int(key, 16)] = (int(fields[0], 16), fields[1])
        elif tag == "MAP":
            maps[key] = (int(fields[0]), int(fields[1], 16), int(fields[2], 16))
        else:
            raise ValueError(line)

    def alter(offset, before, after):
        require(before != after and len(before) == len(after), "invalid mutation")
        require(image[offset:offset + len(before)] == before, "unexpected original bytes")
        return image[:offset] + after + image[offset + len(before):]

    def u16(value):
        return value.to_bytes(2, "little")

    def site(name):
        body = methods["ChainApp." + name][-1]
        # Both methods end in callvirt MethodSpec and ret. An ldstr token
        # earlier in the method can contain 0x6f as a byte of its offset.
        require(image.count(body) == 1 and body[-6] == 0x6f and body[-2:] == b"\x2b\x2a", "callvirt site")
        offset = len(body) - 5
        operand = body[offset:offset + 4]
        member, arg = specs[int.from_bytes(operand, "little")]
        require(arg == "0A0108" and member >> 24 == 10, "expected imported int MethodSpec")
        return image.index(body) + offset, operand, member

    at, original, first = site("Inherit")
    _, alternate, second = site("Other")
    require(first != second, "two closed owners coalesced")
    yield "closure", alter(at, original, alternate), "Inherit", 3, "operand type mismatch"

    _, addr, flags, _, _ = methods["Middle.Take"]
    require(flags & 0x160 == 0x40, "expected open override")
    yield "final", alter(addr, u16(flags), u16(flags | 0x20)), "Replace", 3, "override of final imported slot"

    mapped, target, declaration = maps["Named"]
    token, addr, flags, sig, _ = methods["Named.Read"]
    require(target == token and sig == "3001030E0E0E1E00" and flags & 0x140 == 0x140, "covariant slot shape")
    yield "newslot", alter(addr, u16(flags), u16(flags & ~0x100)), "Narrow", 3, "invalid imported covariant override"

    def coded(value):
        return u16(((value & 0xffffff) << 1) | int(value >> 24 == 10))

    changed = alter(mapped + 4, coded(declaration), coded(second))
    yield "parent", changed, "Covariant", 3, "wrong imported MethodImpl owner"
    changed = alter(mapped + 2, coded(target), coded(methods["NamedChild.Read"][0]))
    yield "body", changed, "Narrow", 3, "invalid imported MethodImpl body"
    marker = b"PreserveBaseOverridesAttribute\0"
    require(image.count(marker) == 1, "missing PreserveBaseOverrides marker")
    changed = alter(image.index(marker), marker, b"X" + marker[1:])
    yield "marker", changed, "SaveLabel", 5, "unmarked class MethodImpl"

    upper = methods["Notes.Read"]
    lower = methods["Details.Read"]
    impl, local, parent = maps["Details"]
    require(local == lower[0] and parent == upper[0], "expected a local covariant predecessor")
    changed = alter(impl + 4, coded(parent), coded(token))
    yield "predecessor", changed, "SaveDetail", 3, "wrong imported MethodImpl predecessor"

    before, after = bytes.fromhex(lower[3]), bytes.fromhex(upper[3])
    require(before[:4] == after[:4] == b"\x30\x01\x03\x12" and before[5:] == after[5:] == b"\x0e\x0e\x1e\x00",
            "expected a class return followed by the same parameters")
    require(image.count(before) == image.count(after) == 1, "expected unique local signatures")
    changed = alter(image.index(before), before, after)
    yield "result", changed, "SaveDetail", 3, "invalid imported covariant result"
    changed = alter(image.index(after), after, after[:5] + b"\x1c" + after[6:])
    yield "parameter", changed, "NotesCall", 3, "imported MethodImpl parameter mismatch"


def check(work, host, app, lib, rows, names, rejection=None):
    work.mkdir()
    cases = work / "cases.tsv"
    cases.write_text("".join(rows[name] + "\n" for name in names), encoding="utf-8", newline="\n")
    trace = work / "trace.tsv"
    proc = subprocess.run([host, "--load", lib, app, cases, trace], cwd=work, timeout=180,
                          capture_output=True, encoding="utf-8", errors="replace")
    (work / "host.log").write_text(proc.stdout + proc.stderr, encoding="utf-8")
    ok = [f"PASS ChainApp::{name} 5" for name in names[int(bool(rejection)):]]
    ok.append(f"NovaCLR priority methods={len(names)} rows={5 * len(names)} exceptions=0")
    require(proc.returncode == int(bool(rejection)) and proc.stdout.splitlines() == ok,
            f"unexpected host status {work} {proc.stdout} {proc.stderr}")
    if not rejection:
        require(not proc.stderr, proc.stderr)
        return
    status, reason = rejection
    bad = names[0]
    errors = proc.stderr.splitlines()
    require(len(errors) == len(INPUTS) * 2, "failure count")
    for index, (x, expected) in enumerate(zip(INPUTS, rows[bad].split("\t")[2:], strict=True)):
        sentinel = 2147483647 if int(expected) == -2147483648 else -2147483648
        label = f"ChainApp::{bad} input={x} expected={expected} actual={sentinel} status={status}"
        require(errors[2 * index] == label and reason in errors[2 * index + 1] and
                "IL_" in errors[2 * index + 1], f"unexpected rejection {errors[:2]}")
    lines = trace.read_text(encoding="utf-8-sig").splitlines()
    require(all(line.split("\t")[4] != "ChainApp::" + bad for line in lines), "rejection reached dispatch")


def verify(work, opts):
    app, rows, listing = reference(work, opts.images.resolve() if opts.images else None)
    lib = app.with_name("Chain.dll")
    host = opts.plain.resolve()
    check(work / "valid", host, app, lib, rows, NAMES)
    count = 0
    for name, image, entry, status, reason in variants(app.read_bytes(), listing):
        folder = work / name
        folder.mkdir()
        changed = folder / app.name
        changed.write_bytes(image)
        check(folder / "run", host, changed, lib, rows, (entry, "Other"), (status, reason))
        count += 1
    print(f"PASS {len(NAMES) * 5} comparisons, {count * 5} rejections, {count * 5} recoveries")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--images", type=Path)
    parser.add_argument("--out", type=Path)
    opts = parser.parse_args()
    if opts.out:
        opts.out.mkdir(parents=True)
        verify(opts.out.resolve(), opts)
    else:
        with tempfile.TemporaryDirectory(prefix="closed-chains-") as folder:
            verify(Path(folder), opts)


if __name__ == "__main__":
    main()
