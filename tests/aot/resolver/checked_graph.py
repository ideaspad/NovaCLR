"""Validate checked casts, exact failing instructions and immediate retries.

python -B tests/aot/resolver/checked_graph.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Use an x64 MSVC shell. To also run in Node, append
--wasm --dotnet32 DOTNET_X86_EXE --packs "C:/Program Files/dotnet/packs".
Both .NET hosts need Microsoft.NETCore.App 10.0.14.
"""

import integer_graph
import native_switch
import verify


ALL = {"Left": ("Map", "Mix", "Ratio", "Width"), "Right": ("Map", "Mix", "Ratio", "Width"),
       "Common": ("Pick", "Mix", "Ratio", "Width"), "Tail": ("Step", "Shift", "Divide", "Pack")}
PROFILES = {"checked-all": ALL,
            "checked-mixed": {"Left": ("Mix", "Ratio", "Width"), "Right": ("Map",),
                              "Common": ("Pick", "Width"), "Tail": ("Shift", "Divide")},
            "checked-none": {owner: () for owner in ALL}}


def emit(out, compiler, target):
    app, *rest = integer_graph.files(out)
    deps = [arg for dep in rest[:-1] for arg in ("--dependency", dep)]
    signed = integer_graph.tokens(out)["Root"]["Signed"]
    verify.reject(out, compiler, app, target, ["--integer-graph", signed, *deps], 1)
    native_switch.emit(out, compiler, target, PROFILES)


if __name__ == "__main__":
    native_switch.suite(__doc__, "CheckedGraph", PROFILES, emit, ("Choose",))
