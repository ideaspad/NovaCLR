"""Exercise explicit integer graphs with unsigned switch keys and wide merges.

python -B tests/aot/resolver/switch_graph.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Use an x64 MSVC shell, or add --wasm --packs "C:/Program Files/dotnet/packs" for Node.
"""

from pathlib import Path

import group
import integer_graph
import verify


ROOTS = ("Route", "Wide", "Local", "Guard", "Choose")
ALL = {"Left": ("Map", "Mix", "Ratio"), "Right": ("Map", "Mix", "Ratio"),
       "Common": ("Pick", "Mix", "Ratio"), "Tail": ("Step", "Shift", "Divide")}
PROFILES = {"switch-all": ALL,
            "switch-mixed": {"Left": ("Mix", "Ratio"), "Right": ("Map",),
                             "Common": ("Pick", "Mix"), "Tail": ("Shift", "Divide")},
            "switch-none": {owner: () for owner in ALL}}


def fixture(out):
    integer_graph.fixture(out, Path(__file__).resolve().parent / "SwitchGraph")


def emit(out, compiler, target, profiles=PROFILES):
    ids = integer_graph.tokens(out)
    app = integer_graph.files(out)[0]

    def deps(profile, reverse=False):
        args = []
        for name in sorted(profile, reverse=reverse):
            args.extend(("--dependency", app.with_name(f"{name}.dll")))
            args.extend(ids[name][method] for method in sorted(profile[name], reverse=reverse))
        return args

    def deny(name, options, scope="--integer-graph", status=5):
        verify.reject(out, compiler, app, target, [scope, ids["Root"][name], *options], status)

    inputs = deps(PROFILES["switch-none"])
    integer_graph.narrow_helper(out, compiler, target, ids, "BadByte", "Byte")
    integer_graph.narrow_helper(out, compiler, target, ids, "BadWide", "Small")
    deny("Unsigned", inputs, status=1)
    deny("Hidden", inputs, status=1)
    deny("Route", inputs, "--wide-chain")
    deny("Wide", inputs, "--wide-chain")
    deny("Local", inputs, "--wide-chain")
    deny("Guard", inputs, "--wide-chain")
    deny("Route", inputs[:-2])
    # An unreachable method and a MethodDef outside the Tail image.
    deny("Route", deps({**PROFILES["switch-none"], "Right": ("Mix",)}))
    deny("Route", [*inputs, ids["Left"]["Byte"]])

    roots = [ids["Root"][name] for name in ROOTS]
    for mode, selection in profiles.items():
        dest = out / f"{mode}-{target}.cpp"
        verify.run(out, compiler, app, dest, target, "--integer-graph", *roots, *deps(selection))
        verify.run(out, compiler, app, "reverse.cpp", target, "--integer-graph",
                   *reversed(roots), *deps(selection, reverse=True))
        if dest.read_bytes() != (out / "reverse.cpp").read_bytes():
            raise ValueError("order-dependent helper selection")
        code = dest.read_text(encoding="utf-8")
        if code.count("static int32_t helper_") != sum(map(len, selection.values())):
            raise ValueError("incorrect switch helper selection")


if __name__ == "__main__":
    group.suite(__doc__, "integer_graph", PROFILES, fixture, emit, integer_graph.files)
