import os
import pathlib
import subprocess
import sys

stage, hosts, fx, out_root = map(pathlib.Path, sys.argv[1:])
out_root.mkdir(parents=True)

def run_cs_suite(name: str, cs_path: pathlib.Path, type_name: str):
    w = out_root / f"cs_{name}"
    w.mkdir(parents=True, exist_ok=True)
    lib = w / "lib"
    lib.mkdir()
    (lib / f"{name}.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk">\n'
        "  <PropertyGroup>\n"
        "    <OutputType>Library</OutputType>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "    <Configuration>Release</Configuration>\n"
        "    <Optimize>true</Optimize>\n"
        "    <Deterministic>true</Deterministic>\n"
        "    <DebugType>none</DebugType>\n"
        "  </PropertyGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    (lib / f"{name}.cs").write_text(cs_path.read_text(encoding="utf-8"), encoding="utf-8")
    subprocess.run(["dotnet", "build", "-c", "Release", "--nologo", "-v", "q", str(lib / f"{name}.csproj")], check=True)
    dll = lib / f"bin/Release/net10.0/{name}.dll"

    runner = w / "runner"
    runner.mkdir()
    (runner / "runner.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk">\n'
        "  <PropertyGroup>\n"
        "    <OutputType>Exe</OutputType>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "    <Configuration>Release</Configuration>\n"
        "  </PropertyGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    (runner / "Program.cs").write_text(
        "using System;\nusing System.Reflection;\n"
        f'var asm = Assembly.LoadFrom(@"{dll}");\n'
        f'var t = asm.GetType("{type_name}")!;\n'
        "int[] xs = { 0, 1, -1, int.MinValue, int.MaxValue };\n"
        "foreach (var m in t.GetMethods(BindingFlags.Public | BindingFlags.Static))\n"
        "{\n"
        "    var vals = new string[xs.Length];\n"
        "    for (int i = 0; i < xs.Length; i++) vals[i] = ((int)m.Invoke(null, new object[] { xs[i] })!).ToString();\n"
        f'    Console.WriteLine("{type_name}\\t" + m.Name + "\\t" + string.Join("\\t", vals));\n'
        "}\n",
        encoding="utf-8",
    )
    oracle = subprocess.run(
        ["dotnet", "run", "-c", "Release", "--nologo", "--project", str(runner / "runner.csproj")],
        check=True, capture_output=True, text=True,
    )
    tsv = w / "cases.tsv"
    tsv.write_text(oracle.stdout, encoding="utf-8")
    n_methods = len(oracle.stdout.strip().splitlines())

    for mode, deps in [
        ("bare", []),
        ("linked", [fx / "System.Private.CoreLib.dll", fx / "System.Runtime.dll", fx / "System.Threading.dll"]),
    ]:
        d_path = w / f"{mode}.dispatch.tsv"
        m_path = w / f"{mode}.managed.tsv"
        plain_cmd = [str(hosts / "priority_plain.exe")]
        audit_cmd = [str(hosts / "bcl_audit_host.exe")]
        for d in deps:
            plain_cmd += ["--load", str(d)]
            audit_cmd += ["--load", str(d)]
        plain_cmd += [str(dll), str(tsv)]
        audit_cmd += [str(dll), str(tsv), str(d_path), str(m_path)]
        p = subprocess.run(plain_cmd, capture_output=True, text=True, timeout=180)
        a = subprocess.run(audit_cmd, capture_output=True, text=True, timeout=180)
        if p.returncode != 0 or a.returncode != 0 or p.stdout != a.stdout or p.stderr != a.stderr:
            raise AssertionError(f"{name} ({mode}) failed:\nPLAIN rc={p.returncode}\n{p.stdout}\n{p.stderr}\nAUDIT rc={a.returncode}\n{a.stdout}\n{a.stderr}")
        sem_ev = sum(1 for l in m_path.read_text(encoding="utf-8").splitlines() if "SemaphoreSlim" in l) if m_path.exists() else 0
        print(f"  PASS {name} [{mode}] methods={n_methods} rows={n_methods * 5} sem_events={sem_ev}", flush=True)


print("=== Running Thread32 & ThreadState32 (bare + linked dual-host) ===", flush=True)
run_cs_suite("Thread32", stage / "tests/compat/priority/Thread32.cs", "Thread32Cases")
run_cs_suite("ThreadState32", stage / "tests/compat/priority/ThreadState32.cs", "ThreadState32Cases")

print("=== Running OtherArgument(SemaphoreSlim) refusal parity ===", flush=True)
probe_w = out_root / "other_arg"
probe_w.mkdir()
(probe_w / "OtherArg.csproj").write_text(
    '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><OutputType>Library</OutputType>'
    '<TargetFramework>net10.0</TargetFramework><Configuration>Release</Configuration>'
    '<Optimize>true</Optimize><DebugType>none</DebugType></PropertyGroup></Project>\n',
    encoding="utf-8",
)
(probe_w / "OtherArg.cs").write_text(
    "using System.Threading;\n"
    "public static class Probe {\n"
    "  static int Other(SemaphoreSlim value) => value.CurrentCount;\n"
    "  public static int OtherArgument(int key) => Other(new SemaphoreSlim(1));\n"
    "}\n",
    encoding="utf-8",
)
subprocess.run(["dotnet", "build", "-c", "Release", "--nologo", "-v", "q", str(probe_w / "OtherArg.csproj")], check=True)
other_dll = probe_w / "bin/Release/net10.0/OtherArg.dll"
other_tsv = probe_w / "cases.tsv"
other_tsv.write_text("Probe\tOtherArgument\t1\t1\t1\t1\t1\n", encoding="utf-8")
for mode, deps in [("bare", []), ("linked", [fx / "System.Private.CoreLib.dll", fx / "System.Runtime.dll", fx / "System.Threading.dll"])]:
    cmd = [str(hosts / "priority_plain.exe")]
    for d in deps:
        cmd += ["--load", str(d)]
    cmd += [str(other_dll), str(other_tsv)]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if r.returncode == 0 or r.stderr.count("status=5") != 5:
        raise AssertionError(f"OtherArgument ({mode}) expected 5x status=5:\n{r.stdout}\n{r.stderr}")
    print(f"  PASS OtherArgument [{mode}] 5/5 status=5", flush=True)

scripts = [
    ("sync_stream.py", ["--hosts", str(hosts), "--runtime", str(fx), "--out", str(out_root / "sync_stream")]),
    ("sync_flush.py", ["--hosts", str(hosts), "--runtime", str(fx), "--out", str(out_root / "sync_flush")]),
    ("sync_factory.py", ["--hosts", str(hosts), "--runtime", str(fx), "--out", str(out_root / "sync_factory")]),
    ("value_task_await_fault.py", ["--hosts", str(hosts), "--runtime", str(fx), "--out", str(out_root / "vt_fault")]),
    ("value_task_materialize.py", ["--hosts", str(hosts), "--runtime", str(fx), "--out", str(out_root / "vt_mat")]),
    ("value_task_preserve.py", ["--hosts", str(hosts), "--runtime", str(fx), "--out", str(out_root / "vt_pres")]),
]
env = dict(os.environ)
env["PYTHONPATH"] = f"{stage / 'tools/compat/bcl_audit'};{stage / 'tests/compat/bcl_audit'}"
for script, extra in scripts:
    print(f"=== Running {script} ===", flush=True)
    res = subprocess.run(
        [sys.executable, "-B", str(stage / "tests/compat/bcl_audit" / script), *extra],
        capture_output=True, text=True, env=env, timeout=300,
    )
    tail = (res.stdout.strip().splitlines() or [""])[-1]
    print(f"  rc={res.returncode} | {tail}", flush=True)
    if res.returncode != 0:
        print(res.stdout[-1000:])
        print(res.stderr[-1000:])
        raise SystemExit(1)

print("ALL REGRESSIONS PASSED!", flush=True)
