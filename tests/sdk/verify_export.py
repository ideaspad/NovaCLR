"""Check a locally built SDK can be archived, unpacked and consumed in isolation."""

import argparse
import io
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

TOOLS = Path(__file__).resolve().parents[2] / "tools/sdk"
sys.path.insert(0, str(TOOLS))
from export_zip import archive, snapshot
from local_sdk import digest, require


def verify(package, pin, core, work, *, cpp=False):
    files = snapshot(package, pin)
    data = archive(files)
    require(archive(dict(reversed(list(files.items())))) == data, "non-reproducible ZIP")
    restored = work / "restored"
    # Extract only the in-memory ZIP we just created from the fixed file list.
    with zipfile.ZipFile(io.BytesIO(data)) as zipped:
        zipped.extractall(restored)
    require(snapshot(restored, pin) == files, "unpacked files changed")
    print(f"ZIP SHA256 {digest(data)}", flush=True)
    for tool in ("local_sdk.py", "full_sdk.py"):
        shutil.copyfile(TOOLS / tool, work / tool)
    extended = "base/manifest.json" in files
    command = ["full_sdk.py" if extended else "local_sdk.py",
               "verify", restored, "--sha256", pin]
    if extended:
        require(core is not None, "missing external CoreLib")
        command.extend(["--corelib", core.resolve()])
    if cpp:
        command.append("--cpp")
    subprocess.run([sys.executable, "-B", *command], cwd=work, check=True, timeout=480)

    def reject(bad_pin, reason):
        try:
            snapshot(restored, bad_pin)
        except ValueError as error:
            require(reason in str(error), f"unexpected rejection: {error}")
            return
        raise RuntimeError(f"accepted invalid package: {reason}")

    reject("0" * 64, "manifest digest mismatch")
    base_dir = restored / "base" if extended else restored
    library = base_dir / "lib/novaclr.lib"
    library.write_bytes(b"truncated")
    reject(pin, "component digest mismatch")
    library.write_bytes(files[library.relative_to(restored).as_posix()])
    (base_dir / "System.Private.CoreLib.dll").write_bytes(b"unexpected")
    reject(pin, "unexpected")
    print("Isolated ZIP consumer and 3 rejection tests OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--corelib", type=Path)
    parser.add_argument("--cpp", action="store_true", help="also replay the extracted examples as C++17")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-zip-") as temp:
        verify(args.package.absolute(), args.sha256, args.corelib, Path(temp), cpp=args.cpp)
