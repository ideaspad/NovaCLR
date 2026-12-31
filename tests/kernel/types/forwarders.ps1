# Compile-only inputs for binding_test.cpp. The client is built against the
# original Facade declaration, then resolved against its forwarding replacement.
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$sdk = Split-Path -Parent $exe
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$reference = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll'
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName

function Build-BindingInput([string]$file, [string]$source, [string]$dependency) {
    $options = @('-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+',
        '-deterministic+', '-warnaserror+', '-target:library', "-r:$reference", "-out:$file")
    if ($dependency) { $options += "-r:$dependency" }
    & $exe $csc @options $source
    if ($LASTEXITCODE) { throw "Compilation failed for $file" }
}

Push-Location -LiteralPath $work
try {
    foreach ($name in 'contract', 'cycle', 'changed') {
        New-Item -ItemType Directory -Path $name | Out-Null
    }
    @'
namespace Domain;
public class Base {}
public class Owner : Base {
    public class Inner {}
    public static Inner Stored;
    public static int Pick(uint x) => 1;
    public static int Pick(int x) => 2;
    public static Inner Echo(Inner value) => value;
}
'@ | Set-Content -LiteralPath Definitions.cs -Encoding utf8NoBOM
    @'
using Domain;
public static class Client {
    public static int Call(int x) => Owner.Pick(x);
    public static Owner.Inner Forward(Owner.Inner x) => Owner.Echo(x);
    public static Owner.Inner Retrieve() => Owner.Stored;
}
'@ | Set-Content -LiteralPath Client.cs -Encoding utf8NoBOM
    @'
[assembly: System.Runtime.CompilerServices.TypeForwardedTo(typeof(Domain.Owner))]
public static class Bridge {
    public static int Read(int x) => Domain.Owner.Pick(x);
    public static Domain.Owner.Inner Get(Domain.Owner.Inner x) => Domain.Owner.Echo(x);
}
'@ | Set-Content -LiteralPath Forward.cs -Encoding utf8NoBOM
    ('[assembly: System.Reflection.AssemblyVersion("2.0.0.0")]' + [Environment]::NewLine +
        (Get-Content -Raw -LiteralPath Definitions.cs)) | Set-Content -LiteralPath Changed.cs -Encoding utf8NoBOM
    Build-BindingInput contract/Facade.dll Definitions.cs
    Build-BindingInput Client.dll Client.cs contract/Facade.dll
    Build-BindingInput Destination.dll Definitions.cs
    Build-BindingInput Facade.dll Forward.cs Destination.dll
    Build-BindingInput cycle/Destination.dll Forward.cs contract/Facade.dll
    Build-BindingInput changed/Destination.dll Changed.cs
} finally {
    Pop-Location
}
