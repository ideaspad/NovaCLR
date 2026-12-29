"""Check the supplementary BCL fixtures without changing the frozen priority project."""
import argparse
from collections import Counter
from pathlib import Path
import shutil
import sys
import tempfile

HERE = Path(__file__).resolve().parent
BASE = HERE.parent
sys.path.insert(0, str(BASE))
import verify


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    hosts = [p.resolve(strict=True) for p in (args.native, args.plain)]
    if hosts[0].samefile(hosts[1]):
        raise ValueError("expected two distinct hosts")
    if args.output:
        folder = args.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="novaclr-expansion31-")).resolve()
        print("Test directory", folder, flush=True)

    project = folder / "project"
    project.mkdir()
    for source in sorted(BASE.glob("*31.cs")):
        shutil.copyfile(source, project / source.name)
    shutil.copyfile(BASE / "Runtime30.cs", project / "Runtime30.cs")
    shutil.copyfile(BASE / "Priority.csproj", project / "Priority.csproj")
    shutil.copytree(BASE / "oracle", project / "oracle",
                    ignore=shutil.ignore_patterns("bin", "obj", "__pycache__"))
    verify.HERE = project
    work = folder / "results"
    work.mkdir()
    verify.verify(work, *hosts)
    rows = (work / "cases.tsv").read_text(encoding="utf-8").splitlines()
    counts = Counter(row.split("\t", 1)[0] for row in rows)
    expected = {
        "Arrays31Cases": 3,
        "Collections31Cases": 7,
        "Color31Cases": 7,
        "Data31Cases": 8,
        "Diagnostic31Cases": 4,
        "Exceptions31Cases": 4,
        "Geometry31Cases": 6,
        "IO31Cases": 5,
        "Interop31Cases": 6,
        "Math31Cases": 6,
        "Network31Cases": 6,
        "Reflection31Cases": 9,
        "Runtime30Cases": 8,
        "Task31Cases": 7,
        "Text31Cases": 3,
        "Thread31Cases": 4,
        "Time31Cases": 2,
        "Vector31Cases": 16,
        "Xml31Cases": 5,
    }
    if counts != expected:
        raise ValueError(f"unexpected coverage by fixture: {counts}")
    if not args.output:
        shutil.rmtree(folder)


if __name__ == "__main__":
    main()
