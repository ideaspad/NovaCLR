"""Compare vector NaN payloads with .NET 10.0.14 x64 software arithmetic.

Run with --native <compat_priority.exe> --plain <priority_plain.exe> --output <new-dir>.
The x64 reference's payload choice is a differential check, not a CLI guarantee.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys


PRIORITY = Path(__file__).resolve().parents[2]


def generate():
    yield "using System.Runtime.Intrinsics;"
    yield "public static class VectorNaNCases {"
    for width in (64, 128, 256, 512):
        vector = f"Vector{width}"
        for kind, payloads in (
            ("Single", ("0x7fc12345", "0xff812345")),
            ("Double", ("0x7ff8123456789abc", "0xfff0123456789abc")),
        ):
            integer = "int" if kind == "Single" else "long"
            for op in ("Add", "Multiply", "Dot"):
                for order in (0, 1):
                    a, b = payloads[order], payloads[1 - order]
                    for word in range(1 if kind == "Single" else 2):
                        method = f"{kind}{width}{op}Order{order}Word{word}"
                        yield f"    public static int {method}(int x) {{"
                        yield f"        var a = {vector}.Create(unchecked(({integer}){a}) ^ (x & 0xff)).As{kind}();"
                        yield f"        var b = {vector}.Create(unchecked(({integer}){b}) ^ 0x55).As{kind}();"
                        result = f"{vector}.{op}(a, b)"
                        if op == "Dot":
                            result = f"{vector}.Create({result})"
                        yield f"        return {result}.AsInt32().GetElement({word});"
                        yield "    }"
    yield "}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    work = args.output.resolve()
    (work / "oracle").mkdir(parents=True)
    for name in ("Priority.csproj", "verify.py", "oracle/Oracle.csproj", "oracle/Program.cs"):
        shutil.copyfile(PRIORITY / name, work / name)
    (work / "VectorNaN.cs").write_text("\n".join(generate()) + "\n", encoding="utf-8")
    env = dict(os.environ, DOTNET_EnableHWIntrinsic="0")
    subprocess.run([sys.executable, "-B", work / "verify.py", "--native", args.native.resolve(strict=True),
                    "--plain", args.plain.resolve(strict=True), "--output", work / "run"],
                   cwd=work, env=env, check=True)


if __name__ == "__main__":
    main()
