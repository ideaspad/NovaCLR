param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Library,
    [Parameter(Mandatory)][string]$OutDir,
    [Parameter(Mandatory)][string]$Dotnet,
    [ValidateSet("Release","Debug")][string]$Config="Release",
    [string]$TypedCases,
    [string]$PriorDispatch,
    [switch]$Iterator
)
$ErrorActionPreference='Stop'
if (Test-Path $OutDir) {throw 'Use a new directory'}
New-Item -ItemType Directory $OutDir | Out-Null
$tool=(Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk=Split-Path $tool
$fxPath="$sdk/shared/Microsoft.NETCore.App/10.0.14"
Push-Location $OutDir
try {
    & $tool "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll" -noconfig -nologo -nostdlib+ -langversion:14 -target:library -optimize+ -deterministic+ "-r:$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll" -out:Cases.dll "$PSScriptRoot/DynamicHandles.cs"
    if ($LASTEXITCODE) {throw 'compile managed cases'}
    $opts=if ($Config -eq 'Debug') { @('/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1') } else { @('/MD','/O2','/DNDEBUG') }
    & cl.exe /nologo @opts /EHsc /std:c++17 /W4 /WX /utf-8 "/I$Source/src" "/I$Source/include" "$PSScriptRoot/dynamic_handles_test.cpp" $Library bcrypt.lib /Fe:inspect.exe
    if ($LASTEXITCODE) {throw 'compile native cases'}
    $checks=@('Equal 7 1 op_Equality','Equal -2 0 op_Equality',
              'Different 7 0 op_Inequality','Different -2 1 op_Inequality','Native 7 0 reject')
    if ($TypedCases) {
        $checks += @('RefInt 7 1 op_Equality','RefUnsigned 7 0 op_Equality',
                     'RefOnly 7 1 op_Inequality','UIntVararg 7 0 reject')
    } else {
        $checks += 'RefInt 7 0 reject'
    }
    if ($Iterator) { $checks += @('IntVararg 7 1 op_Equality','ArgOnly 7 1 op_Equality') }
    $failed=0
    foreach ($case in $checks) {
        $row=$case.Split(' ')
        & ./inspect.exe Cases.dll $fxPath Kernel.Dynamic.Handles @row 2>&1 | Tee-Object result.log -Append
        if ($LASTEXITCODE) { $failed++; Write-Output "Failed $case" }
    }
    if ($TypedCases) {
        $original=@('TypeCheck 7 11 op_Equality','TypeCheck -2 2 op_Equality')
        if ($Iterator) { $original+=@('Iterator 7 93 op_Inequality','EmptyIterator 7 7 none','Iterator -2 3 op_Inequality','EmptyIterator -2 -2 none') }
        foreach ($case in $original) {
            $row=$case.Split(' ')
            & ./inspect.exe $TypedCases $fxPath Kernel.Typed.Entry @row 2>&1 | Tee-Object result.log -Append
            if ($LASTEXITCODE) { $failed++; Write-Output "Failed $case" }
        }
    }
    if ($PriorDispatch) {
        # The old closure has no RefAnyType registration. Compile it against
        # these exact headers and require RefOnly to lose its receiver proof.
        Copy-Item $PriorDispatch prior_dispatch.cpp
        & cl.exe /nologo @opts /EHsc /std:c++17 /W4 /WX /utf-8 "/I$Source/src" "/I$Source/include" "/I$Source/src/prepare" prior_dispatch.cpp "$PSScriptRoot/dynamic_handles_test.cpp" $Library bcrypt.lib /Fe:prior.exe
        if ($LASTEXITCODE) {throw 'compile prior allocation classifier'}
        & ./prior.exe Cases.dll $fxPath Kernel.Dynamic.Handles RefOnly 7 1 prior 2>&1 | Tee-Object prior.log
        if ($LASTEXITCODE) { throw 'unexpected prior receiver control' }
        if ($Iterator) {
            & ./prior.exe Cases.dll $fxPath Kernel.Dynamic.Handles ArgOnly 7 1 prior 2>&1 | Tee-Object prior.log -Append
            if ($LASTEXITCODE) { throw 'unexpected prior iterator control' }
        }
    }
    Get-FileHash -Path $Library,"$PSScriptRoot/DynamicHandles.cs","$PSScriptRoot/dynamic_handles_test.cpp","$PSScriptRoot/verify_handles.ps1",Cases.dll,inspect.exe | Export-Csv hashes.csv
    if ($failed) {throw "$failed checks failed"}
} finally { Pop-Location }
