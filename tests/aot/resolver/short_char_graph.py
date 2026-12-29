"""Exercise signed Int16 and Char storage across generated and interpreted methods.

python -B tests/aot/resolver/short_char_graph.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Use an x64 MSVC shell. To also run in Node, append
--wasm --dotnet32 DOTNET_X86_EXE --packs "C:/Program Files/dotnet/packs".
Both .NET hosts need Microsoft.NETCore.App 10.0.14.
"""

import checked_graph
import integer_graph
import native_switch
import verify


PROFILES = {key.replace("checked-", "shortchar-"): value for key, value in checked_graph.PROFILES.items()}


def emit(out, compiler, target):
    app, *rest = integer_graph.files(out)
    deps = [arg for dep in rest[:-1] for arg in ("--dependency", dep)]
    ids = integer_graph.tokens(out)["Root"]
    for name, status in (("ShortRoot", 1), ("CharRoot", 1),
                         ("BadFloat", 5), ("BadDouble", 5), ("BadFloatLocal", 5)):
        verify.reject(out, compiler, app, target, ["--integer-graph", ids[name], *deps], status)
    native_switch.emit(out, compiler, target, PROFILES)


if __name__ == "__main__":
    native_switch.suite(__doc__, "ShortCharGraph", PROFILES, emit, ("Choose",))
