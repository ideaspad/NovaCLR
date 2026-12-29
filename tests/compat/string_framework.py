"""Pin the .NET 10 images for standalone tests that exercise managed String calls."""

import hashlib
from pathlib import Path
import shutil


def framework():
    # Pass implementation images explicitly. The standalone SDK client
    # receives the same files from its recorded fixture directory.
    home = Path(shutil.which("dotnet")).resolve(strict=True).parent
    runtime = home / "shared/Microsoft.NETCore.App/10.0.14"
    expected = {
        "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
        "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    }
    for name, pin in expected.items():
        if hashlib.sha256((runtime / name).read_bytes()).hexdigest() != pin:
            raise ValueError("wrong string implementation " + name)
    return tuple(runtime / name for name in expected)


def framework_args():
    return [arg for image in framework() for arg in ("--load", image)]
