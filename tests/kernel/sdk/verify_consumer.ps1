#requires -Version 7.0
# Use two distinct installed prefixes and a fresh directory in an x64 MSVC shell.
param(
    [Parameter(Mandatory)][string]$DebugPrefix,
    [Parameter(Mandatory)][string]$ReleasePrefix,
    [Parameter(Mandatory)][string]$OutDir
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
Set-StrictMode -Version Latest
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$debug = (Get-Item -LiteralPath $DebugPrefix).FullName
$release = (Get-Item -LiteralPath $ReleasePrefix).FullName
if ($debug -eq $release) { throw 'The SDK prefixes must be different' }

function Invoke-SdkCheck([string]$Name, [string]$Tool, [string[]]$Arguments) {
    $log = "$work/$Name.log"
    & $Tool @Arguments *> $log
    if ($LASTEXITCODE) {
        Get-Content $log -Tail 15
        throw "Consumer check failed. See $log"
    }
}

function Assert-LinkMismatch([string]$Name, [string]$Object, [string]$Library, [string]$Key) {
    $log = "$work/$Name.log"
    & link.exe /nologo /incremental:no "/out:$Name.exe" $Object check.obj $Library bcrypt.lib *> $log
    $status = $LASTEXITCODE
    $match = Select-String -LiteralPath $log -Pattern "LNK2038.*$Key"
    if (!$status -or !$match -or (Test-Path -LiteralPath "$Name.exe")) {
        Get-Content $log -Tail 15
        throw "Expected LNK2038 for $Key"
    }
    Write-Host "Confirmed $Name LNK2038 ($Key)"
}

foreach ($config in 'Debug','Release') {
    $prefix = if ($config -eq 'Debug') { $debug } else { $release }
    $other = if ($config -eq 'Debug') { $release } else { $debug }
    $crt = if ($config -eq 'Debug') { '/MDd' } else { '/MD' }
    $build = "$work/cmake-$config"
    $archive = "$prefix/lib/novaclr.lib"
    Invoke-SdkCheck "configure-$config" cmake.exe @('-S',$PSScriptRoot,'-B',$build,'-G','Ninja',
        '-DCMAKE_C_COMPILER=cl','-DCMAKE_CXX_COMPILER=cl',"-DCMAKE_BUILD_TYPE=$config",
        "-DCMAKE_PREFIX_PATH=$prefix","-DNovaCLR_DIR=$prefix/lib/cmake/NovaCLR")
    Invoke-SdkCheck "build-$config" cmake.exe @('--build',$build,'--verbose')
    Invoke-SdkCheck "installed-$config" "$build/sdk_consumer.exe" @()
    $folder = New-Item -ItemType Directory -Path "$work/manual-$config"
    Push-Location -LiteralPath $folder.FullName
    try {
        $common = @('/nologo','/c','/W4','/WX','/utf-8',$crt,"/I$prefix/include")
        Invoke-SdkCheck "c-$config" cl.exe ($common + @('/TC','/std:c11',"$PSScriptRoot/check.c"))
        $cpp = $common + @('/TP','/std:c++17','/EHsc',"$PSScriptRoot/main.cpp")
        if ($config -eq 'Debug') {
            # The unmodified MSVC Debug default is incompatible with this archive.
            Invoke-SdkCheck 'default-iterator' cl.exe ($cpp + '/Fodefault.obj')
            Assert-LinkMismatch 'wrong-iterator' default.obj $archive '_ITERATOR_DEBUG_LEVEL'
            $cpp += '/D_ITERATOR_DEBUG_LEVEL=0'
        }
        Invoke-SdkCheck "cpp-$config" cl.exe ($cpp + '/Foaligned.obj')
        Invoke-SdkCheck "link-$config" link.exe @('/nologo','/out:aligned.exe','aligned.obj','check.obj',
                                                   $archive,'bcrypt.lib')
        Invoke-SdkCheck "manual-$config" "$($folder.FullName)/aligned.exe" @()
        Assert-LinkMismatch "wrong-crt-$config" aligned.obj "$other/lib/novaclr.lib" RuntimeLibrary
        Get-FileHash -LiteralPath "$prefix/include/novaclr/api.h",$archive,"$build/sdk_consumer.exe",
            'aligned.exe','aligned.obj','check.obj' | Export-Csv "$work/hashes-$config.csv"
        Write-Host "$config installed target and manual consumer passed"
    } finally { Pop-Location }
}
