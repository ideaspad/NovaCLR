"""Time an incremental BM-401 build with an existing matching MSVC /MT x64 runtime."""

import argparse
import hashlib
import pathlib
import struct
import subprocess
import time


def text_bytes(path):
    data = path.read_bytes()
    pe, = struct.unpack_from("<I", data, 60)
    assert_pe = data[pe:pe + 4] == b"PE\0\0"
    if not assert_pe or struct.unpack_from("<H", data, pe + 4)[0] != 0x8664:
        raise ValueError("expected x64 PE")
    sections, = struct.unpack_from("<H", data, pe + 6)
    size, = struct.unpack_from("<H", data, pe + 20)
    for i in range(sections):
        start = pe + 24 + size + i * 40
        if data[start:start + 8].rstrip(b"\0") == b".text":
            return struct.unpack_from("<I", data, start + 8)[0]
    raise ValueError("missing .text")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("aotc", type=pathlib.Path)
    parser.add_argument("dll", type=pathlib.Path)
    parser.add_argument("out", type=pathlib.Path)
    parser.add_argument("libraries", type=pathlib.Path, nargs="+")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    source = pathlib.Path(__file__).resolve()
    flags = ["cl", "/std:c++17", "/O2", "/MT", "/DNDEBUG", "/EHsc", "/W4", "/WX",
             "/utf-8", "/c", f"/I{source.parents[3] / 'src'}"]
    with (args.out / "build.txt").open("x", encoding="utf-8") as log:
        def record(line):
            print(line, file=log, flush=True)
            print(line)

        def time_command(label, command):
            start = time.perf_counter_ns()
            subprocess.run(command, cwd=args.out, check=True, timeout=180)
            record(f"{label}_ns {time.perf_counter_ns() - start}")

        def identify(path):
            data = path.read_bytes()
            record(f"{path.name} {len(data)} {hashlib.sha256(data).hexdigest()}")

        for path in [args.aotc, args.dll, *args.libraries, source, source.with_name("driver.cpp")]:
            identify(path)
        time_command("driver", [*flags, source.with_name("driver.cpp")])
        # Keep Mix in both binaries, isolating the added three-method chain
        # (including its package records) with the same driver and link flags.
        for name, tokens in [("mix", ["06000004"]), ("full", [])]:
            time_command(name + "_emit", [args.aotc.resolve(), args.dll.resolve(),
                                          name + ".cpp", "native", *tokens])
            time_command(name + "_compile", [*flags, name + ".cpp"])
            time_command(name + "_link", ["link", "/OPT:REF", "/OPT:ICF", "/INCREMENTAL:NO",
                                          "/OUT:" + name + ".exe", "driver.obj", name + ".obj",
                                          *(path.resolve() for path in args.libraries)])
            for suffix in [".cpp", ".obj", ".exe"]:
                identify(args.out / (name + suffix))
            record(f"{name}_text_bytes {text_bytes(args.out / (name + '.exe'))}")
        subprocess.run([args.out / "full.exe", args.dll], check=True, timeout=30)


if __name__ == "__main__":
    main()
