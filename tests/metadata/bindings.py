"""python -B tests/metadata/bindings.py OUT prepares C02 Rules.dll variants.

Requires .NET SDK 10. Only compiles the source. Any build or copy error exits
nonzero. Run the native binding_test with OUT to exercise the NovaCLR backend.
"""

import argparse
from hashlib import sha256
from pathlib import Path
import shutil
import tempfile

from fixtures import build_projects


RULES = Path(__file__).resolve().parents[2] / "docs/examples/DheStudy/Variant"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    out = parser.parse_args().out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="rules-", dir=out) as temp:
        root = Path(temp)
        projects = {}
        for variant in ("BASE", "MOVE", "MULTIPLY", "REBIND"):
            folder = root / variant
            folder.mkdir()
            shutil.copyfile(RULES / "Rules.cs", folder / "Rules.cs")
            # Equivalent to DheStudy/run.py's per-project -p:Variant=<name>.
            (folder / "Directory.Build.props").write_text(
                f"<Project><PropertyGroup><Variant>{variant}</Variant></PropertyGroup></Project>",
                encoding="utf-8",
            )
            projects[variant] = RULES / "Rules.csproj"
        build_projects(root, projects)
        for variant in projects:
            target = out / variant
            target.mkdir(exist_ok=True)
            dll = root / variant / "bin/Release/net10.0/Rules.dll"
            shutil.copyfile(dll, target / "Rules.dll")
            print(variant, "SHA256=" + sha256(dll.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
