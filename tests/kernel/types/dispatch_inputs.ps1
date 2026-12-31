# Independent Microsoft comparison for the interface dispatch fixtures.
# Only the original consumer is compiled against the old interface contracts.
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Cases = (Join-Path $PSScriptRoot 'DispatchCases.cs')
)
$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $exe
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$core = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14/System.Private.CoreLib.dll'
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$flags = @('-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+',
           '-deterministic+', '-warnaserror+', "-r:$core")

function Invoke-DispatchCompiler {
    & $exe $csc @flags @args
    if ($LASTEXITCODE) { throw "Compilation failed for $args" }
}

$casesPath = (Resolve-Path -LiteralPath $Cases).Path
Push-Location -LiteralPath $work
try {
    New-Item -ItemType Directory -Path original | Out-Null
    Invoke-DispatchCompiler '-target:library' '-out:DispatchEntry.dll' $casesPath "$PSScriptRoot/DispatchEntry.cs"
    @'
namespace Evolution;
public interface IRoot { int Read(int value) => value + 1; }
public interface IFirst : IRoot { int IRoot.Read(int value) => value + 2; }
public interface ISecond : IRoot {
#if REVISED
    int IRoot.Read(int value) => value + 3;
#endif
}
public interface IRemoved : IRoot {
#if REVISED
    abstract int IRoot.Read(int value);
#endif
}
'@ | Set-Content -LiteralPath Interfaces.cs -Encoding utf8NoBOM
    @'
namespace Evolution;
public class Left : IFirst, ISecond {}
public class Right : ISecond, IFirst {}
public class Lost : IRemoved {}
public static class Client {
    public static int Marker;
    public static int Forward(int x) { Marker = 1; return ((IRoot)new Left()).Read(x); }
    public static int Reverse(int x) { Marker = 2; return ((IRoot)new Right()).Read(x); }
    public static int Removed(int x) { Marker = 3; return ((IRoot)new Lost()).Read(x); }
}
'@ | Set-Content -LiteralPath Consumer.cs -Encoding utf8NoBOM
    Invoke-DispatchCompiler '-target:library' '-out:original/Interfaces.dll' Interfaces.cs
    Invoke-DispatchCompiler '-target:library' '-out:Consumer.dll' '-r:original/Interfaces.dll' Consumer.cs
    Invoke-DispatchCompiler '-target:library' '-out:Interfaces.dll' '-define:REVISED' Interfaces.cs
    @'
using DispatchCases;
using Evolution;
using System.Runtime;
public static class Compare {
    public static int Main() {
        if (Entry.Literal(7) != 85 || Entry.Pair(7) != 18 || Entry.Explicit(7) != 9 ||
            Entry.Boxed(7) != 7 || Entry.Constrained(7) != 7 || Entry.Separate(7) != 8 ||
            Entry.Null(7) != 8 || Entry.Pair(-2) != 0 || Entry.Explicit(-2) != 0 ||
            Entry.Constrained(-2) != -2 || Entry.Default(7) != 7 ||
            Entry.Join(7) != 28 || Entry.PriorWins(7) != 39 || Entry.Generic(7) != 4847 ||
            Entry.DefaultCopy(7) != 21 || Entry.Numeric(6) != -1 ||
            Entry.Numeric(7) != 0 || Entry.Numeric(8) != 1 || Entry.Single(7) != 10) return 1;
        if (Entry.BoxAlias(7) != 1421 || Entry.CloneLiteral(7) != 7 ||
            Entry.WriterOnly(7) != 12 || Entry.AlternateWrite(7) != 1207 ||
            Entry.AlternateRead(7) != 712 || Entry.AlternateRead(-2) != -197 ||
            Entry.AlternateWrite(-2) != 298) return 9;
        if (Sources.ThroughStatic(7) != 10 || Sources.ThroughFactory(7) != 18 ||
            Sources.ThroughArray(7) != 7 || Sources.ThroughMutable(7) != 8 ||
            Sources.ThroughMutable(-2) != 1 || Sources.ThroughChoice(7) != 8 ||
            Sources.ThroughChoice(-2) != 1) return 10;
        if (Sources.First(7) != 8 || Sources.Both(7) != 9 || Sources.Reentry(7) != 13) return 11;
        if (RuntimeSources.Compare(7) != 11 || RuntimeSources.Compare(-2) != 12 ||
            RuntimeSources.Missing(7) != 17 || RuntimeSources.EqualsExplicitly(7) != 31 ||
            RuntimeSources.EqualsExplicitly(-2) != 32 || RuntimeSources.Hidden(7) != 7) return 12;
        if (Capture.Early(7) != 17 || Capture.Early(-2) != 18 ||
            Capture.Late(7) != 17 || Capture.Late(-2) != 18 ||
            Capture.SaveOnly(7) != 7 || Capture.Growing(7) != 1) return 13;
        if (Broadcast.Save(7) != 7) return 14;
        Broadcast.Current = Broadcast.First + Broadcast.Middle + Broadcast.First;
        if (Broadcast.Run(2) != 121004 || Broadcast.Run(-1) != 11993 || Broadcast.Run(3) != 121009) return 15;
        if (Repeater.Delayed(7) != 3) return 16;
        if (Exits.Select(1) != 4 || Exits.Select(2) != 5 || Exits.Select(3) != 103 ||
            Exits.Select(4) != 104 || Exits.Select(5) != 8 || Exits.Alternate(0) != 1 ||
            Exits.Alternate(-1) != -101 || Exits.Alternate(2) != 5) return 17;
        if (Exits.Apply(1) != 1001 || Exits.Save(11) != 11 || Exits.Apply(3) != 16 ||
            Exits.Apply(4) != 23 || Exits.Save(-1) != -1 || Exits.Apply(7) != 1004 ||
            Exits.Save(20) != 20 || Exits.Apply(1) != 26) return 18;
        if (Exits.Swap(7) != 1007 || Exits.Swap(-2) != -199) return 19;
        if (Exits.Empty(7) != 8 || Exits.Either(-2) != 1 || Exits.Either(7) != 17) return 20;
        if (Exits.Save(-1) != -1 || Exits.TextMiss(4) != 7 || Exits.TypedMiss(4) != 10 ||
            Exits.Both(7) != 17 || Exits.Both(-2) != 1 || Exits.Retained(4) != 8 ||
            Exits.TypedMiss(1) != 7 || Exits.Retained(3) != 11 || Exits.Both(5) != 16 ||
            Exits.Save(-1) != -1 || Exits.Retained(7) != 14) return 21;
#if REVISED
        try { Client.Forward(7); return 2; }
        catch (AmbiguousImplementationException) { if (Client.Marker != 1) return 3; }
        try { Client.Reverse(7); return 4; }
        catch (AmbiguousImplementationException) { if (Client.Marker != 2) return 5; }
        try { Client.Removed(7); return 6; }
        catch (System.EntryPointNotFoundException) { if (Client.Marker != 3) return 7; }
#else
        if (Client.Forward(7) != 9 || Client.Reverse(7) != 9 || Client.Removed(7) != 8) return 8;
#endif
        return 0;
    }
}
'@ | Set-Content -LiteralPath Compare.cs -Encoding utf8NoBOM
    Copy-Item -LiteralPath DispatchEntry.dll, Consumer.dll -Destination original
    foreach ($variant in 'original', '.') {
        $defines = if ($variant -eq '.') { '-define:REVISED' } else { '-define:BASELINE' }
        Invoke-DispatchCompiler '-target:exe' "-out:$variant/Compare.dll" '-r:DispatchEntry.dll' '-r:Consumer.dll' $defines Compare.cs
        '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
            Set-Content -LiteralPath "$variant/Compare.runtimeconfig.json" -Encoding utf8NoBOM
        & $exe "$variant/Compare.dll"
        if ($LASTEXITCODE) { throw "Microsoft dispatch comparison failed for $variant with $LASTEXITCODE" }
    }
    Write-Output 'Microsoft dispatch comparisons OK'
} finally {
    Pop-Location
}
