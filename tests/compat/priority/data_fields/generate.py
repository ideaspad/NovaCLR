"""Regenerate or verify .NET 10.0.14 schema field values and direct field-load tests."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[4]
VERSION = "10.0.14"
PROJECT = """<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <UseAppHost>false</UseAppHost>
  </PropertyGroup>
</Project>
"""
PROBE = """
using System;
using System.Data.Common;
using System.Linq;
using System.Reflection;
using System.Text.Json;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var types = new[] {typeof(DbMetaDataCollectionNames), typeof(DbMetaDataColumnNames),
                   typeof(SchemaTableColumn), typeof(SchemaTableOptionalColumn)};
foreach (var type in types)
{
    if (type.Assembly.FullName != "System.Data.Common, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a")
        throw new InvalidOperationException();
    var fields = type.GetFields(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly);
    foreach (var field in fields.OrderBy(f => f.Name, StringComparer.Ordinal))
    {
        if (!field.IsInitOnly || field.IsLiteral || field.FieldType != typeof(string) ||
            field.GetValue(null) is not string value || !ReferenceEquals(value, string.IsInterned(value)))
            throw new InvalidOperationException(field.Name);
        Console.WriteLine(JsonSerializer.Serialize(new[] {type.Name, field.Name, value}));
    }
}
"""


def inventory():
    with tempfile.TemporaryDirectory() as temp:
        out = Path(temp)
        (out / "Schema.csproj").write_text(PROJECT, encoding="utf-8")
        (out / "Program.cs").write_text(PROBE, encoding="utf-8")
        env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
        subprocess.run(["dotnet", "build", "-c", "Release", "-m:1", "--nologo",
                        "-p:NuGetAudit=false"], cwd=out, env=env, check=True)
        raw = subprocess.check_output(["dotnet", "--fx-version", VERSION, "bin/Release/net10.0/Schema.dll"],
                                      cwd=out, env=env)
    result = {}
    for line in raw.splitlines():
        owner, name, value = json.loads(line)
        if not all(re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", s) for s in (owner, name, value)):
            raise ValueError(line)
        result.setdefault(owner, []).append((name, value))
    if [len(fields) for fields in result.values()] != [5, 43, 17, 14]:
        raise ValueError("Unexpected .NET schema field inventory")
    return result


def generate(groups):
    header = "// Generated from .NET 10.0.14 by tests/compat/priority/data_fields/generate.py."
    table = [header]
    cases = [header, "using System.Data.Common;", "", "public static class Data27Cases", "{",
             "    private static int Mix(int h, string name)", "    {",
             "        for (int i = 0; i < name.Length; ++i) h = unchecked(h * 31 + name[i]);",
             "        return unchecked(h * 31 + name.Length);", "    }"]
    for owner, fields in groups.items():
        for name, value in fields:
            table.append(f'    {{"{owner}", "{name}", u"{value}"}},')
        for start in range(0, len(fields), 8):
            cases += ["", f"    public static int {owner}{start // 8}(int x)", "    {", "        int h = x;"]
            for name, _ in fields[start:start + 8]:
                cases.append(f"        h = Mix(h, {owner}.{name});")
            cases += ["        return h;", "    }"]
    cases += ["", "    public static int RepeatedLoads(int x)", "    {",
              "        string a = SchemaTableColumn.ColumnName;",
              "        string b = x < 0 ? SchemaTableColumn.ColumnName : \"ColumnName\";",
              "        return object.ReferenceEquals(a, b) ? x : ~x;", "    }", "}"]
    return {ROOT / "src/vm/typed/data_strings.inc": table, ROOT / "tests/compat/priority/Data27.cs": cases}


if __name__ == "__main__":
    options = argparse.ArgumentParser(description=__doc__)
    options.add_argument("--write", action="store_true")
    args = options.parse_args()
    for path, lines in generate(inventory()).items():
        data = "\n".join(lines) + "\n"
        if args.write:
            path.write_bytes(data.encode("ascii"))
        elif path.read_text(encoding="ascii") != data:
            raise ValueError(f"Unexpected content in {path}")
        print(path)
