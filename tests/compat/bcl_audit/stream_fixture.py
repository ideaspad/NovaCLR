"""Select the caller for a stream audit, using the pinned SDK for source inputs."""
from pathlib import Path

from decimal_cases import PROJECT
from external_cases import build


def caller_arguments(parser, name):
    inputs = parser.add_mutually_exclusive_group()
    inputs.add_argument("--caller", type=Path, help="reuse a trusted executable DLL")
    inputs.add_argument("--source", type=Path, default=Path(__file__).with_name(name + ".cs.in"),
                        help="use a replacement C# fixture (default: %(default)s)")


def compile_caller(out, name, source):
    if source is None:
        source = Path(__file__).with_name(name + ".cs.in")
    (out / "global.json").write_text(
        '{"sdk":{"version":"10.0.403","rollForward":"disable"}}\n', encoding="ascii")
    (out / "NuGet.Config").write_text(
        "<configuration><packageSources><clear/></packageSources></configuration>", encoding="ascii")
    project = ("<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation>"
               "<OutputPath>bin/Release/</OutputPath>" + PROJECT)
    return build(out / "caller", name, source.read_text(encoding="utf-8"), project)
