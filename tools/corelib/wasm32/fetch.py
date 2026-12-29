"""Materialize the pinned experimental browser-wasm CoreLib. Python 3.11+."""

import argparse
import hashlib
import io
from pathlib import Path
import tempfile
from urllib.error import URLError
from urllib.request import urlopen
import zipfile


ROOT = Path(__file__).resolve().parents[3]
PACKAGE = "runtime.browser-wasm.microsoft.dotnet.ilcompiler.llvm"
VERSION = "10.0.0-rc.1.26357.1"
FILENAME = f"{PACKAGE}.{VERSION}.nupkg"
URL = ("https://pkgs.dev.azure.com/dnceng/public/_packaging/dotnet-experimental/"
       f"nuget/v3/flat2/{PACKAGE}/{VERSION}/{FILENAME}")
MEMBER = "runtimes/browser-wasm/native-hidden/System.Private.CoreLib.dll"
NUPKG = (33_640_635, "6ac954f90dc7b79b434b8692f84be0521faaf8ba98552f2de39fc6e09cd4da2f")
DLL = (5_694_976, "5788ef75682375c2b0aae3bd0e6377086085d4d0ca385e72d0f3b7fb4ac8b1ee")


def checked(stream, expected: tuple[int, str], name: str) -> bytes:
    size, digest = expected
    data = stream.read(size + 1)
    if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"{name} length or SHA-256 mismatch")
    return data


def read_member(package: bytes) -> bytes:
    # Open the same bytes whose digest was verified. Never interpret ZIP names
    # as output paths or expand any other component of the compiler package.
    with zipfile.ZipFile(io.BytesIO(package)) as archive:
        matches = [entry for entry in archive.infolist() if entry.orig_filename == MEMBER]
        if len(matches) != 1 or matches[0].file_size != DLL[0]:
            raise ValueError("Missing, duplicate or wrong-sized CoreLib member")
        with archive.open(matches[0]) as stream:
            return checked(stream, DLL, MEMBER)


def publish(path: Path, data: bytes, expected: tuple[int, str]) -> None:
    # Publish complete files only. A concurrently created destination must
    # pass the same lock and never gets replaced, even if its content differs.
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=path.parent, prefix=".corelib-") as directory:
            staged = Path(directory) / "download"
            staged.write_bytes(data)
            try:
                path.hardlink_to(staged)
            except FileExistsError:
                pass
    with path.open("rb") as stream:
        checked(stream, expected, path.name)


def fetch(cache: Path, output: Path, offline: bool) -> None:
    package_path = (cache / FILENAME).resolve()
    output = output.resolve()
    if package_path.is_relative_to(ROOT) or output.is_relative_to(ROOT):
        raise ValueError("Keep the package cache and DLL outside the source tree")
    if package_path == output:
        raise ValueError("Package cache and DLL cannot share a file")
    if package_path.exists():
        with package_path.open("rb") as stream:
            package = checked(stream, NUPKG, FILENAME)
        source = "offline cache" if offline else "cache"
    else:
        if offline:
            raise FileNotFoundError(f"Offline cache missing {FILENAME}")
        source = "dotnet-experimental"
        with urlopen(URL, timeout=120) as response:
            if response.status != 200 or not response.url.startswith("https://"):
                raise ValueError("Expected HTTPS package response")
            package = checked(response, NUPKG, FILENAME)
    dll = read_member(package)
    if source == "dotnet-experimental":
        publish(package_path, package, NUPKG)
    publish(output, dll, DLL)
    print(f"{source}: {FILENAME} sha256={NUPKG[1]}")
    print(f"{MEMBER} sha256={DLL[1]}")
    print(f"Experimental browser-wasm input: {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, required=True, help="External NuGet cache directory")
    parser.add_argument("--output", type=Path, required=True, help="External destination DLL path")
    parser.add_argument("--offline", action="store_true", help="Fail on cache miss without networking")
    args = parser.parse_args()
    try:
        fetch(args.cache, args.output, args.offline)
    except (OSError, ValueError, URLError, zipfile.BadZipFile) as error:
        parser.exit(1, f"CoreLib fetch failed: {error}\n")
