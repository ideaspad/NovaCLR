# Binding-only input for instantiation_test --cross Host.dll Library.dll
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet'
)

$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $exe
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll'
$options = @('-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+',
             '-deterministic+', '-warnaserror+', '-target:library', "-r:$ref")
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Push-Location -LiteralPath $work
try {
    @'
public static class State<A, B>
{
    public static A First;
    public static B Second;
    public static int Counter;
    static State() { Counter = 42; }
    public static A Match<U>(A x, U y) => x;
    public static A Match<U>(int x, U y) => default;
    public static int Count<U>(int n) => n <= 0 ? 0 : State<B, Box<U>>.Count<A>(n - 1) + 1;
}

public class Box<T> {}
public class Utility
{
    public static int Unchanged<T>(int n) where T : class => n;
}
'@ | Set-Content -LiteralPath Library.cs -Encoding utf8NoBOM
    @'
public static class Host
{
    public static int Entry(int n) => State<int, uint>.Count<uint>(n);
    public static int Pick(int n) => State<int, uint>.Match<uint>(n, 12u);
    public static int Constraint(int n) => Utility.Unchanged<string>(n);
}
'@ | Set-Content -LiteralPath Host.cs -Encoding utf8NoBOM
    & $exe $csc @options '-out:Library.dll' 'Library.cs'
    if ($LASTEXITCODE) { throw 'Library compilation failed' }
    & $exe $csc @options '-r:Library.dll' '-out:Host.dll' 'Host.cs'
    if ($LASTEXITCODE) { throw 'Host compilation failed' }
} finally {
    Pop-Location
}
