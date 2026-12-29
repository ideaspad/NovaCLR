"""Historical pre-migration ablation, or verify the migrated state when bindings are absent."""
import argparse
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[3]
TYPED = ROOT / "src/vm/typed"


def check_failure(label, code, stderr):
    site = {"Fix": "0046", "Int": "0050", "Len": "0003"}[label]
    detail = "unsupported MemberRef call" if label == "Len" else "unbound external method"
    error = f"  invoke: 0x060001F9 IL_{site}: {detail} [Priority.dll!Basic29Cases.Widthint]"
    lines = stderr.decode("ascii").splitlines()
    if code != 1 or len(lines) != 10 or lines[1::2] != [error] * 5:
        raise ValueError(f"unexpected failure site for {label}")
    for value, line in zip((0, 1, -1, -2147483648, 2147483647), lines[::2]):
        if not (line.startswith(f"Basic29Cases::Widthint input={value} expected=")
                and line.endswith(" actual=-2147483648 status=5")):
            raise ValueError(f"wrong status or modified result for {label}: {line}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--priority", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--runtime", type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    inputs = args.priority.resolve()
    source = (TYPED / "basic_value.inc").read_text(encoding="utf-8")
    patterns = (("Fix", '"Fix", Vb::Fix, 8, 8'), ("Int", '"Int", Vb::Int, 8, 8'),
                ("Len", '"Len", Vb::Length, 8, 8'))
    if all(pattern not in source for _, pattern in patterns):
        import os
        from migration import verify
        runtime = args.runtime or Path(os.environ["ProgramFiles"]) / "dotnet/shared/Microsoft.NETCore.App/10.0.14"
        print("Bindings already removed. Verifying actual external calls.")
        verify(args.build.resolve() / "tests/compat/priority", runtime.resolve(), inputs, out)
        return
    if any(source.count(pattern) != 1 for _, pattern in patterns):
        raise ValueError("partial migration or binding drift")
    out.mkdir(parents=True)
    cases = (inputs / "cases.tsv").read_text(encoding="utf-8").splitlines()
    row, = [x for x in cases if x.startswith("Basic29Cases\tWidthint\t")]
    (out / "one.tsv").write_text(row + "\n", encoding="ascii")
    shutil.copyfile(TYPED / "late_binding.cpp", out / "late_binding.cpp")
    common = ["cl", "/nologo", "/MD", "/O2", "/DNDEBUG", "/utf-8", "/I" + str(ROOT / "src"),
              "/I" + str(TYPED), "/I" + str(ROOT / "docs/contracts")]
    subprocess.run([*common, "/std:c11", "/c", ROOT / "tests/compat/priority/consumer.c"],
                   cwd=out, check=True, timeout=120)
    for label, pattern in (("control", ""), *patterns):
        lines = [line for line in source.splitlines() if not pattern or pattern not in line]
        (out / "basic_value.inc").write_text("\n".join(lines) + "\n", encoding="utf-8")
        subprocess.run([*common, "/std:c++17", "/EHsc", "late_binding.cpp", "consumer.obj",
                        args.build.resolve() / "novaclr.lib", "/Fe:" + label + ".exe"],
                       cwd=out, check=True, timeout=180)
        result = subprocess.run([out / (label + ".exe"), inputs / "Priority.dll", "one.tsv"],
                                cwd=out, capture_output=True, timeout=60)
        (out / (label + ".log")).write_bytes(result.stdout + result.stderr)
        print(label, result.returncode, result.stdout.decode().splitlines()[-1], result.stderr[:230])
        if label == "control":
            if result.returncode or b"PASS Basic29Cases::Widthint 5" not in result.stdout:
                raise ValueError("control failed")
        else:
            check_failure(label, result.returncode, result.stderr)


if __name__ == "__main__":
    main()
