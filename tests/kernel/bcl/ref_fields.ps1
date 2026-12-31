#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Prefix,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [ValidateSet('+','-')][string]$Optimize = '+',
    [ValidateSet('RefFields','NullableBorrows')][string]$Suite = 'RefFields',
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
    '-deterministic+',"-optimize$Optimize",'-langversion:14','-warnaserror+','-r:System.Private.CoreLib.dll')
Invoke-FrameworkProcess $work 'library' $dn ($cs + @('-target:library','-out:Novel.dll',
    "$PSScriptRoot/$Suite.cs"))
$extra = @()
if ($Suite -eq 'NullableBorrows') {
    foreach ($side in 'Left','Right') {
        Invoke-FrameworkProcess $work "fields-$side" $dn ($cs + @('-target:library',"-out:$side.dll",
            "$PSScriptRoot/TwinFields.cs"))
    }
    Invoke-FrameworkProcess $work 'twins' $dn ($cs + @('-target:library','-out:TwinUse.dll',
        '-r:left=Left.dll','-r:right=Right.dll',"$PSScriptRoot/TwinUse.cs"))
    $extra = @('-r:TwinUse.dll')
}
Invoke-FrameworkProcess $work 'oracle' $dn ($cs + $extra + @('-target:exe','-out:Reference.dll',
    '-r:Novel.dll','-r:System.Runtime.dll',"-r:$fx/System.Console.dll","$PSScriptRoot/${Suite}Reference.cs"))
'{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
    Set-Content -LiteralPath "$work/Reference.runtimeconfig.json" -Encoding utf8
Invoke-FrameworkProcess $work 'reference' $dn @('./Reference.dll')
$mode = if ($Configuration -eq 'Debug') { '/MDd' } else { '/MD' }
Invoke-FrameworkProcess $work 'client' $cl @('/nologo','/TC','/W4','/WX','/std:c11','/utf-8',$mode,
    "/I$root/include","$PSScriptRoot/../novel/novel.c",'/Fe:borrow.exe','/link',
    "$root/lib/novaclr.lib",'bcrypt.lib')
$reference = Import-Csv -LiteralPath "$work/reference.stdout"
$methods = 'Empty','Assigned','Chosen','Rebound','Reset','Mixed','FrameAddress','StaticAddress','ObjectAddress'
$separate = @()
$arguments = @('13', '-9')
if ($Suite -eq 'NullableBorrows') {
    $arguments += '0'
    $separate = 'BadResult','WrongBranch','Stale','Sink','Different','Foreign',
        'Write','ReadItem','WriteItem','DirectWrite','Restricted',
        'FieldRead','FieldWrite','FieldObject','ExternalField','ExternalWrite',
        'AddressZero','AddressNext','AddressPass','AddressReturn','AddressLocal',
        'AddressView','AddressControlled','AddressObject','AddressNested',
        'AddressChoice','AddressReadChoice','AddressCallee','AddressRelay','Cycle','RestrictedAlias'
    $methods = @('Read','Objects','Forward','Second','Local','Immediate','FieldCatch','AddressOrder',
        'AddressStable') + $separate
}
$faults = @()
$results = foreach ($method in $methods) {
    $expected = @('method,input,result') +
        @($reference | Where-Object method -eq $method | ForEach-Object { "$($_.method),$($_.input),$($_.result)" })
    if ($method -cin $separate) {
        # A failed C11 invocation ends its process. Exercise the non-null
        # input independently even if a previous invocation threw.
        $pass = $expected.Count -eq 1 + $arguments.Count
        $lastCode = 0
        $ordinal = 0
        foreach ($argument in $arguments) {
            $name = "$method-$argument"
            $failed = $false
            try {
                Invoke-FrameworkProcess $work $name "$work/borrow.exe" @($method,$argument)
            } catch { $failed = $true }
            $run = Get-Content -LiteralPath "$work/commands.jsonl" -Tail 1 | ConvertFrom-Json
            $actual = @(Get-Content -LiteralPath "$work/$name.stdout")
            $err = @(Get-Content -LiteralPath "$work/$name.stderr")
            $lastCode = $run.ExitCode
            $ordinal++
            $pass = $pass -and !$run.TimedOut -and $run.Name -ceq $name -and
                $err -ccontains "invoke $method($argument)" -and $actual[0] -ceq $expected[0]
            if ($method -in 'Restricted','RestrictedAlias','Cycle') {
                $reason = if ($method -eq 'Cycle') { 'Unresolved direct borrow return' }
                    else { 'Unproven null borrow consumer' }
                $pass = $pass -and $failed -and $lastCode -eq 1 -and $actual.Count -eq 1 -and
                    ($err -cmatch '^status=8 stage=8 effects=0 token=06[0-9a-f]{6} il=[0-9a-f]{8} file=ffffffff steps=0$') -and
                    $err -ccontains $reason
            } elseif ($expected[$ordinal] -ceq "$method,$argument,NullReferenceException") {
                # AddressLocal initializes its local struct before the call.
                $effects = if ($method -in 'Write','FieldRead','AddressPass','AddressReturn',
                    'AddressLocal','AddressControlled','AddressReadChoice') {
                    3
                } else { 1 }
                $pass = $pass -and $failed -and $lastCode -eq 1 -and $actual.Count -eq 1 -and
                    $err[-1] -ceq 'unhandled managed exception' -and
                    $err[-2] -cmatch "^status=12 stage=9 effects=$effects token=(06[0-9a-f]{6}) il=([0-9a-f]{8}) file=ffffffff steps=([1-9][0-9]*)$"
                if ($pass) { $faults += "$method,$argument,$($Matches[1]),$($Matches[2]),$($Matches[3])" }
            } else {
                $pass = $pass -and !$failed -and $lastCode -eq 0 -and $actual.Count -eq 2 -and
                    $actual[1] -ceq $expected[$ordinal]
            }
        }
    } else {
        $failed = $false
        try {
            Invoke-FrameworkProcess $work $method "$work/borrow.exe" (@($method) + $arguments)
        } catch { $failed = $true }
        $run = Get-Content -LiteralPath "$work/commands.jsonl" -Tail 1 | ConvertFrom-Json
        $actual = @(Get-Content -LiteralPath "$work/$method.stdout")
        $lastCode = $run.ExitCode
        $pass = !$failed -and !$run.TimedOut -and $run.Name -ceq $method -and $lastCode -eq 0 -and
            $expected.Count -eq 1 + $arguments.Count -and (($actual -join '|') -ceq ($expected -join '|'))
    }
    [pscustomobject]@{ Method = $method; Pass = [bool]$pass; ExitCode = $lastCode }
}
$results | Export-Csv -LiteralPath "$work/results.csv"
if ($results.Pass -contains $false) { throw 'Managed ref field mismatch' }
if ($Suite -eq 'NullableBorrows') {
    $src = (Get-Item -LiteralPath "$PSScriptRoot/../../../src").FullName
    $flags = @('/nologo','/std:c++17','/W4','/WX','/EHsc','/utf-8',$mode,"/I$src")
    if ($Configuration -eq 'Debug') { $flags += '/D_ITERATOR_DEBUG_LEVEL=0' }
    Invoke-FrameworkProcess $work 'graph-build' $cl ($flags + @("$PSScriptRoot/null_borrows_test.cpp",
        '/Fe:graph.exe','/link',"$root/lib/novaclr.lib",'bcrypt.lib'))
    Invoke-FrameworkProcess $work 'graph' "$work/graph.exe" @()
    $stress = @(Import-Csv "$work/graph.stdout")
    $sample = @($reference | Where-Object { $_.method -notin 'Restricted','RestrictedAlias','Cycle' })
    if ($stress.Count -ne $sample.Count -or $sample.Count -ne 111 -or
        (Compare-Object $sample $stress -Property method,input,result -SyncWindow 0)) {
        throw 'Different results in null-borrow graph validation'
    }
    $origins = @(Get-Content "$work/graph.stderr" | Where-Object { $_.StartsWith('fault,') } |
        ForEach-Object { $_.Substring(6) })
    if ($faults.Count -ne 57 -or ($origins -join '|') -cne ($faults -join '|')) {
        throw 'Different public and typed managed exceptions'
    }
    Invoke-FrameworkProcess $work 'reference-twins' $dn @('./Reference.dll','twins')
    $twins = @(Import-Csv "$work/reference-twins.stdout")
    foreach ($order in 'forward','reverse') {
        Invoke-FrameworkProcess $work "graph-$order" "$work/graph.exe" @($order)
        $observed = @(Import-Csv "$work/graph-$order.stdout")
        if ($twins.Count -ne 30 -or $observed.Count -ne 30 -or
            (Compare-Object $twins $observed -Property method,input,result -SyncWindow 0)) {
            throw "Cross-assembly field mismatch ($order)"
        }
    }
}
$results
