param([Parameter(Mandatory)][string]$Dotnet,[Parameter(Mandatory)][string]$OutDir, [string]$Prefix, [ValidateSet('Debug','Release')][string]$Config='Release')
$ErrorActionPreference='Stop'
$rootPath=[IO.Path]::GetFullPath("$PSScriptRoot/../../..")
$sdkPath=Split-Path $Dotnet
$fxPath="$sdkPath/shared/Microsoft.NETCore.App/10.0.14"
if (Test-Path $OutDir) {throw 'Use a fresh output directory'}
New-Item -ItemType Directory $OutDir | Out-Null
Push-Location $OutDir
try {
  # Reference the implementation directly for the isolated UnmanagedCallersOnly attribute test.
  & $Dotnet "$sdkPath/sdk/10.0.403/Roslyn/bincore/csc.dll" -noconfig -nostdlib+ -nologo -langversion:14 -target:library -optimize+ -unsafe+ -deterministic+ "-r:$fxPath/System.Private.CoreLib.dll" -out:CalliCases.dll "$PSScriptRoot/CalliCases.cs"
  if ($LASTEXITCODE) { throw 'C# fixture failed' }
  $units=@('il/decode','metadata/cli_signature','metadata/cli_image','metadata/cli_pe','metadata/cli_tables',
           'loader/framework_input','types/assignability','types/binding','types/instantiation','types/dispatch_map','prepare/managed_calli')
  $sources=$units | ForEach-Object { "$rootPath/src/$_.cpp" }
  # Keep the single Release argument as an array for native argument splatting.
  $cpp = @(if ($Config -eq 'Debug') { '/MDd','/D_ITERATOR_DEBUG_LEVEL=0' } else { '/MD' })
  foreach($mode in 'Od','O2'){
    & cl.exe /nologo /EHsc /std:c++17 /W4 /WX /utf-8 "/$mode" @cpp /MP3 "/I$rootPath/src" @sources "$PSScriptRoot/managed_calli_test.cpp" /Fe:check.exe bcrypt.lib
    if ($LASTEXITCODE) { throw 'C++ fixture failed' }
    & ./check.exe CalliCases.dll $fxPath 2>&1 | Tee-Object "$mode.log"
    if ($LASTEXITCODE) { throw 'Calli check failed' }
  }
  if ($Prefix) {
    # Also compile a normal reference-pack DLL. All attribute-free paths
    # must have identical public results without an extra framework grant.
    $ref="$sdkPath/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    & $Dotnet "$sdkPath/sdk/10.0.403/Roslyn/bincore/csc.dll" -noconfig -nostdlib+ -nologo -langversion:14 -target:library -optimize+ -unsafe+ -deterministic+ "-r:$ref/System.Runtime.dll" "-r:$ref/System.Runtime.InteropServices.dll" -out:StandardCalli.dll "$PSScriptRoot/CalliCases.cs"
    if ($LASTEXITCODE) { throw 'C# reference pack fixture failed' }
    $cflags=if ($Config -eq 'Debug') { @('/MDd','/Od','/RTC1') } else { @('/MD','/O2') }
    & cl.exe /nologo /std:c11 /W4 /WX /utf-8 @cflags "/I$Prefix/include" "$PSScriptRoot/managed_calli_host.c" "$Prefix/lib/novaclr.lib" bcrypt.lib /Fe:consumer.exe
    if ($LASTEXITCODE) { throw 'Public test link failed' }
    foreach ($file in 'CalliCases.dll','StandardCalli.dll') {
      & ./consumer.exe $file "$fxPath/System.Private.CoreLib.dll" "$fxPath/System.Runtime.dll" "$fxPath/System.Collections.dll" 2>&1 | Tee-Object "$file.log"
      if ($LASTEXITCODE) { throw 'Public calli verification failed' }
    }
  }
} finally { Pop-Location }
