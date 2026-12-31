#requires -Version 7.0
# From a Windows x64 MSVC developer shell. Keep both libraries unoptimized
# so the local signature, not a call to a helper, triggers constraint binding.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$runtime = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$compiler = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$references = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$prefixPath = (Resolve-Path $Prefix).Path
$crt = if ($Configuration -eq 'Debug') { '/MDd' } else { '/MD' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Push-Location $work
try {
    $common = @($compiler, '-nologo', '-noconfig', '-nostdlib+', '-langversion:14',
                '-warnaserror+', '-deterministic+', '-optimize-', '-target:library',
                "-r:$references/System.Runtime.dll", "$PSScriptRoot/ConstraintImage.cs")
    & $dn @common -define:PROVIDER -out:Remote.dll
    if ($LASTEXITCODE) { throw 'provider' }
    & $dn @common -r:Remote.dll -out:Entry.dll
    if ($LASTEXITCODE) { throw 'application' }
    foreach ($name in 'System.Private.CoreLib','System.Runtime','System.Collections') {
        Copy-Item -LiteralPath "$runtime/$name.dll" -Destination $work
    }
    & cl.exe /nologo /TC /std:c11 /W4 /WX $crt "/I$prefixPath/include" "$PSScriptRoot/constraint_image.c" `
        /Fe:constraint_image.exe /link "$prefixPath/lib/novaclr.lib" bcrypt.lib
    if ($LASTEXITCODE) { throw 'host build' }
    Get-FileHash -Algorithm SHA256 -Path @('*.dll', 'constraint_image.exe',
        "$prefixPath/lib/novaclr.lib", "$prefixPath/include/novaclr/api.h") |
        Export-Csv -LiteralPath hashes.csv
    & ./constraint_image.exe 2>&1 | Tee-Object -FilePath measured.log
    if ($LASTEXITCODE) { throw 'wrong failure snapshot' }
} finally {
    Pop-Location
}
