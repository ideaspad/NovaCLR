"""Pin the Microsoft .NET 10.0.14 implementation images consumed by Priority.

The Windows client reads win-x64. Wasm32 reads the same managed dependencies
from win-x86, not the host installation. Only NovaCLR executes the DLLs.
"""

import shutil

from check_pair import require
from wasm import digest


# direct_cases relies on these three default images, including their exact
# order for six-column captures. Extra implementations are explicitly pinned.
ASSEMBLIES = ("Microsoft.VisualBasic.Core.dll", "System.Runtime.dll", "System.Private.CoreLib.dll")
PINNED = {
    "win-x64": dict(zip(ASSEMBLIES, (
        "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d",
        "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
        "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    ), strict=True)),
    "win-x86": dict(zip(ASSEMBLIES, (
        "37ebe01af2f4284c330e2f63b16394e698930a4e705f8abcb6721f13577ce43e",
        "2db2b18aff8c8f4e97a3c54b603d326e376c0e356074d8deb394cb1efadc5a5c",
        "d905ac7b156baf8de3e698f8d55ab615efe10f31945b8cb109e52c02dbc5aa9f",
    ), strict=True)),
}


# The second archived set included the migrated Utf8JsonReader methods.
JSON_IMAGES = ("System.Memory.dll", "System.Text.Encodings.Web.dll", "System.Text.Json.dll")
JSON_PRIORITY = {
    "win-x64": {**PINNED["win-x64"], **dict(zip(JSON_IMAGES, (
        "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b",
        "319eb068c30ae985653a31911086141f5ba26b99e0ce7ff083f455ad42d4c584",
        "ff440fd7d4ae3d5a6d080c1ebaaae7d5f4145ea162ab12bf8931e92b4311f469",
    ), strict=True))},
    "win-x86": {**PINNED["win-x86"], **dict(zip(JSON_IMAGES, (
        "6674d8325f9f800937e253bfc607d3d1a1d6bf741f8560d761b6a9ff86742861",
        "70c0ea099b1d7cf803fd3fc2c2256747c9a446ca975b11ae45cb1f43beb72e3a",
        "0f31bc9599ef1cbcabd41a79708bd8330ded6fbffab570f8d8379fb34dfe9853",
    ), strict=True))},
}

# Both targets use these additional implementations in the same order.
COLLECTION_IMAGES = (
    "System.Collections.dll",
)
PRIORITY = {
    "win-x64": {**JSON_PRIORITY["win-x64"], **dict(zip(COLLECTION_IMAGES, (
        "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
    ), strict=True))},
    "win-x86": {**JSON_PRIORITY["win-x86"], **dict(zip(COLLECTION_IMAGES, (
        "5558b59175ac42e17e654e91448be70b31032e5169d70e623577a7d3a55ac6eb",
    ), strict=True))},
}


def framework_files(target, assemblies=None):
    return tuple(f"{target}/{name}" for name in (PRIORITY[target] if assemblies is None else assemblies))


def verify_framework(pair, record):
    """Check both input sets, including on offline replay of a linked pair."""
    if "framework_sha256" not in record:
        # Earlier archived pairs embedded no framework. An incomplete new
        # record may never silently downgrade if either input directory exists.
        require(not any((pair / target).exists() for target in PINNED), "missing framework report")
        return ()
    # Offline replay accepts only complete earlier pairs or complete current
    # pairs. Always use the canonical load order, even for sorted JSON records.
    selected = record["framework_sha256"]
    pins = next((group for group in (PRIORITY, JSON_PRIORITY, PINNED) if selected == group), None)
    require(pins is not None, "framework identity")
    for target, expected in pins.items():
        folder = pair / target
        require(folder.is_dir() and {p.name for p in folder.iterdir()} == set(expected),
                "framework files " + target)
        for name, sha256 in expected.items():
            require((folder / name).is_file() and digest(folder / name) == sha256, target + "/" + name)
    return framework_files("win-x86", pins["win-x86"])


def prepare_framework(out, x64_root, x86_root):
    """Stage only the reviewed binaries, independently of the executable host."""
    for target, root in (("win-x64", x64_root), ("win-x86", x86_root)):
        source = root / "shared/Microsoft.NETCore.App/10.0.14"
        (out / target).mkdir()
        for name, expected in PRIORITY[target].items():
            require(digest(source / name) == expected, "framework input " + target + "/" + name)
            shutil.copyfile(source / name, out / target / name)
    verify_framework(out, {"framework_sha256": PRIORITY})
    return PRIORITY
