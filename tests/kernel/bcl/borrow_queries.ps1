#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Prefix,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet',
    [Parameter(Mandatory)][string]$OutDir
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Choose a fresh evidence directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application).Source
$cl = (Get-Command cl.exe -CommandType Application).Source
$sdk = Split-Path -Parent $dn
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$root = (Get-Item -LiteralPath $Prefix).FullName
foreach ($file in 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll') {
    Copy-Item -LiteralPath "$fx/$file" -Destination $work
}
$cs = @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll",'-nologo','-noconfig','-nostdlib+',
    '-deterministic+','-optimize+','-langversion:14','-warnaserror+','-r:System.Private.CoreLib.dll')
Invoke-FrameworkProcess $work 'library' $dn ($cs + @('-target:library','-out:Novel.dll',
    "$PSScriptRoot/BorrowQueries.cs"))
Invoke-FrameworkProcess $work 'oracle' $dn ($cs + @('-target:exe','-out:Reference.dll',
    '-r:Novel.dll','-r:System.Runtime.dll',"-r:$fx/System.Console.dll","$PSScriptRoot/BorrowReference.cs"))
'{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
    Set-Content -LiteralPath "$work/Reference.runtimeconfig.json" -Encoding utf8
Invoke-FrameworkProcess $work 'reference' $dn @('./Reference.dll')
$mode = if ($Configuration -eq 'Debug') { '/MDd' } else { '/MD' }
Invoke-FrameworkProcess $work 'client' $cl @('/nologo','/TC','/W4','/WX','/std:c11','/utf-8',$mode,
    "/I$root/include","$PSScriptRoot/../novel/novel.c",'/Fe:borrow.exe','/link',
    "$root/lib/novaclr.lib",'bcrypt.lib')
$reference = Import-Csv -LiteralPath "$work/reference.stdout"
$results = foreach ($method in 'Null','Local','Cell','Same','Conditional','Object','Exchange','Bad') {
    $failed = $false
    try {
        Invoke-FrameworkProcess $work $method "$work/borrow.exe" @($method,'13','-9')
    } catch { $failed = $true }
    $run = Get-Content -LiteralPath "$work/commands.jsonl" -Tail 1 | ConvertFrom-Json
    $actual = @(Get-Content -LiteralPath "$work/$method.stdout")
    $err = @(Get-Content -LiteralPath "$work/$method.stderr")
    if ($method -eq 'Bad') {
        $fault = @($reference | Where-Object method -eq $method)
        $pass = $failed -and !$run.TimedOut -and $run.ExitCode -eq 1 -and
            $actual.Count -eq 1 -and $actual[0] -ceq 'method,input,result' -and
            $fault.Count -eq 2 -and $fault[0].input -eq '13' -and $fault[0].result -ceq 'NullReferenceException' -and
            ($err -cmatch '^status=12 stage=9 effects=1 token=06[0-9a-f]{6} il=00000005 file=ffffffff steps=2$') -and
            $err -ccontains 'unhandled managed exception'
    } else {
        $expected = @('method,input,result') +
            @($reference | Where-Object method -eq $method | ForEach-Object { "$($_.method),$($_.input),$($_.result)" })
        $pass = !$failed -and $expected.Count -eq 3 -and (($actual -join '|') -ceq ($expected -join '|'))
    }
    [pscustomobject]@{ Method = $method; Pass = [bool]$pass; ExitCode = $run.ExitCode }
}
$results | Export-Csv -LiteralPath "$work/results.csv"
if ($results.Pass -contains $false) { throw 'Borrow query mismatch' }
$results
