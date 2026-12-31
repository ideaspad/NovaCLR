#requires -Version 7.2
# Independent Microsoft .NET 10 C# checks. Requires SDK 10.0.403 and the
# matching 10.0.14 reference and runtime packs. No NovaCLR binaries used.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$core = "$sdk/shared/Microsoft.NETCore.App/10.0.14/System.Private.CoreLib.dll"
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$flags = '-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+','-warnaserror+','-checked-'
$flags += if ($Configuration -eq 'Debug') { '-optimize-' } else { '-optimize+' }
Push-Location $work
try {
    $flags | Set-Content flags.txt
    "input`tsymbol`texit`tdiagnostic" | Set-Content compile.tsv
    $negative = [ordered]@{ TYPED_FIELD='CS0610'; TYPED_ARRAY='CS0611'; GENERIC_VARARGS='CS0224' }
    foreach ($symbol in $negative.Keys) {
        & $dn $csc @flags -target:library "-r:$ref/System.Runtime.dll" "-define:$symbol" `
            "-out:$symbol.dll" "$PSScriptRoot/CompileErrors.cs" 2>&1 | Set-Content "$symbol.log"
        $exit = $LASTEXITCODE
        $errors = [regex]::Matches((Get-Content -Raw "$symbol.log"), '\bCS[0-9]{4}\b')
        "CompileErrors.cs`t$symbol`t$exit`t$(($errors | ForEach-Object Value) -join ',')" | Add-Content compile.tsv
        if ($exit -ne 1 -or $errors.Count -ne 1 -or $errors[0].Value -cne $negative[$symbol] -or
            (Test-Path -LiteralPath "$symbol.dll")) {
            throw "Unexpected compiler outcome for $symbol. See $work/$symbol.log"
        }
        Write-Host "Expected compiler rejection $symbol $($negative[$symbol])"
    }
    & $dn $csc @flags -target:library "-r:$ref/System.Runtime.dll" -out:TypedCases.dll `
        "$PSScriptRoot/TypedCases.cs" 2>&1 | Tee-Object typed.build.log
    $exit = $LASTEXITCODE
    "TypedCases.cs`t-`t$exit`t-" | Add-Content compile.tsv
    if ($exit) { throw 'TypedCases compilation failed' }
    $refs = Get-ChildItem "$ref/*.dll" | ForEach-Object { '-r:' + $_.FullName }
    & $dn $csc @flags -target:exe @refs -r:TypedCases.dll -out:Reference.dll `
        "$PSScriptRoot/Reference.cs" 2>&1 | Tee-Object reference.build.log
    $exit = $LASTEXITCODE
    "Reference.cs`t-`t$exit`t-" | Add-Content compile.tsv
    if ($exit) { throw 'Reference compilation failed' }
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content -Encoding ascii Reference.runtimeconfig.json
    & $dn ./Reference.dll 2>&1 | Tee-Object reference.log
    $exit = $LASTEXITCODE
    $artifacts = @((Get-ChildItem -File).FullName) + @($PSCommandPath, "$PSScriptRoot/TypedCases.cs",
        "$PSScriptRoot/CompileErrors.cs", "$PSScriptRoot/Reference.cs", $csc, "$ref/System.Runtime.dll", $dn, $core)
    Get-FileHash -LiteralPath $artifacts | Select-Object Hash,Path | Export-Csv hashes.csv
    if ($exit -eq 3) { throw "Runtime rejected at least one variadic path. See $work/outcomes.tsv" }
    if ($exit) { throw "Reference failed ($exit). See $work/reference.log and outcomes.tsv" }
    if (@(Get-Content expected.tsv).Count -ne 60 -or @(Get-Content outcomes.tsv).Count -ne 76) {
        throw 'Incomplete reference transcript'
    }
    Write-Host "Microsoft reference $Configuration in $work"
} finally { Pop-Location }
