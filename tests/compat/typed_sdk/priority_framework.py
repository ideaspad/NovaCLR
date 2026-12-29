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

# Archived host and SDK group with thread, expression and reflection dependencies.
LINKED_IMAGES = (
    "System.Threading.Thread.dll", "System.Linq.Expressions.dll", "System.Diagnostics.Tracing.dll",
    "System.Runtime.InteropServices.dll", "System.Reflection.Metadata.dll",
)
LINKED_PRIORITY = {
    "win-x64": {**JSON_PRIORITY["win-x64"], **dict(zip(LINKED_IMAGES, (
        "5e1c4834abd41d88f79872557c69d20502e2d220bde333870e31d1a1eb4eacd2",
        "eb9139d158b544c11b65cd32c6bfbbc2a11bfe5e9ec61ecc94999843afd5cd2c",
        "b8274d672ee21b7ab2b579aec0c55795cb9fb3e1f15e9b3c2ee07d90260a3fa2",
        "bde2bb33524a73e2964cd47ddf753150d685b31ebb1c4779e66ca426b2b419bf",
        "5af6e802d91f1e404a95c55e23310185e7de09adac62ffd6fd56b98a6b31b15d",
    ), strict=True))},
    "win-x86": {**JSON_PRIORITY["win-x86"], **dict(zip(LINKED_IMAGES, (
        "6c0cf4176700995ad5e35f40d4243fde10eb2d09de61913c1a7f0c0e16b975f2",
        "a8b117b189c9f41640b6ca9ade7f4a4fb31bb5fda9025f6bf90e09c47ba070d4",
        "ce4f0aad8110652ff13a650fb464444d6da1f2fe3e20af2a8e58e29bf1efe6e8",
        "456531d4f44af5aa0bf0fff2bf4e14c8acafc9a9eee5d97323431709983d617c",
        "76a5af4b8af5b281b34cf50ad5b881887b7aa0ef875ca600098cf4f688235e0a",
    ), strict=True))},
}


# Both targets use these additional implementations in the same order.
COLLECTION_IMAGES = (
    "System.Collections.dll",
    "System.Linq.dll",
    "System.Threading.dll",
)
THREAD_PRIORITY = {
    "win-x64": {**LINKED_PRIORITY["win-x64"], **dict(zip(COLLECTION_IMAGES, (
        "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
        "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1",
        "6c2137fb877e647a6c0f8909db8ca7af1e6fe95f19c6e531f6a74539fabcc6ad",
    ), strict=True))},
    "win-x86": {**LINKED_PRIORITY["win-x86"], **dict(zip(COLLECTION_IMAGES, (
        "5558b59175ac42e17e654e91448be70b31032e5169d70e623577a7d3a55ac6eb",
        "e6f89439a10a4a835f8769f92f59a4fddb405f43bd5499fdf45c8ce0737b589b",
        "02b73b4aed1a8e98107a83c6a79549b5122e11335640c6b03398936f67823300",
    ), strict=True))},
}


# The NY22 Priority capture added the BitArray facade to the JSON set.
# It shares the same .NET 10.0.14 target pins as the newer SDK capture.
COLLECTION_PRIORITY = {
    target: {**images, "System.Collections.dll": THREAD_PRIORITY[target]["System.Collections.dll"]}
    for target, images in JSON_PRIORITY.items()
}


# The LINQ Sum and Min closures require the framework vector and intrinsic facades.
VECTOR_IMAGES = ("System.Numerics.Vectors.dll", "System.Runtime.Intrinsics.dll")
PRIORITY = {
    "win-x64": {**THREAD_PRIORITY["win-x64"], **dict(zip(VECTOR_IMAGES, (
        "2025fbc96c75d61d82cee26ccacb100d773a4e393630e2697a5c7bc6c4ee5a8e",
        "61cedf60e24e672bbde2869ceaee84342d22823315aae7fb7b768e9a6e6893a2",
    ), strict=True))},
    "win-x86": {**THREAD_PRIORITY["win-x86"], **dict(zip(VECTOR_IMAGES, (
        "740287cef8ed9f823fe1570b383db3a3510ce974a531ca106c535a9cef050800",
        "b427d7f547a094b73178e581dd084e043c2d9982d20d045734464740b33c780d",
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
    groups = (PRIORITY, THREAD_PRIORITY, LINKED_PRIORITY, COLLECTION_PRIORITY, JSON_PRIORITY, PINNED)
    pins = next((group for group in groups if selected == group), None)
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
