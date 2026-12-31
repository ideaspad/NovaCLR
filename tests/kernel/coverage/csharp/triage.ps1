#requires -Version 7.0
# Read the exact failure image identified by the ABI. Never infer ownership from a token.
param(
    [Parameter(Mandatory)][string]$Results,
    [Parameter(Mandatory)][string]$OutDir
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (Test-Path -LiteralPath $OutDir) { throw 'Choose a fresh output directory' }
$out = (New-Item -ItemType Directory -Path $OutDir).FullName
$rows = @(Get-Content -LiteralPath "$Results/observations.jsonl" | ConvertFrom-Json)
if ($rows.Count -ne 1520) { throw 'Incomplete observation log' }
$opcodes = @{}
foreach ($field in [Reflection.Emit.OpCodes].GetFields()) {
    $op = $field.GetValue($null)
    $opcodes[[int]$op.Value -band 65535] = $op.Name
}
$failures = @($rows | Where-Object verdict -NotIn @('match','control'))
$report = foreach ($image in ($failures | Group-Object failure_image)) {
    $name = $image.Name
    if (!$name -or [IO.Path]::GetFileName($name) -cne $name) { throw "Unknown failure image $name" }
    $path = Join-Path $Results $name
    $digest = (Get-FileHash -LiteralPath $path).Hash.ToLowerInvariant()
    $file = [IO.File]::OpenRead($path)
    $pe = [System.Reflection.PortableExecutable.PEReader]::new($file)
    try {
        $md = [System.Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
        $assembly = $md.GetString($md.GetAssemblyDefinition().Name)
        foreach ($row in $image.Group) {
            if ($name -like 'image-*.dll' -and $digest -cne $row.asm_hash) { throw "Changed input $path" }
            $method = ''
            $opcode = ''
            if (($row.token -shr 24) -eq 6) {
                $handle = [System.Reflection.Metadata.Ecma335.MetadataTokens]::MethodDefinitionHandle(
                    [int]($row.token -band 0xffffff))
                $m = $md.GetMethodDefinition($handle)
                $type = $md.GetTypeDefinition($m.GetDeclaringType())
                $method = "$($md.GetString($type.Name))::$($md.GetString($m.Name))"
                if ($row.il -ne 4294967295 -and $m.RelativeVirtualAddress) {
                    $body = [System.Reflection.Metadata.PEReaderExtensions]::GetMethodBody($pe,$m.RelativeVirtualAddress)
                    $bytes = $body.GetILBytes()
                    $key = [int]$bytes[$row.il]
                    if ($key -eq 254) { $key = 0xfe00 + $bytes[$row.il + 1] }
                    if (!$opcodes.ContainsKey($key)) { throw "Unknown opcode $key" }
                    $opcode = $opcodes[$key]
                }
            }
            [pscustomobject]@{
                Reason=$row.diagnostic; Opcode=$opcode; Origin=$assembly; Method=$method
                Token=('0x{0:x8}' -f $row.token); Offset=('0x{0:x}' -f $row.il)
                Group=$row.group; Version=$row.version; Optimization=$row.optimization; Entry=$row.entry
                Argument=$row.argument; Expected=$row.expected; Actual=$row.actual
                Code=$row.code; Phase=$row.phase; Steps=$row.steps; Effects=$row.effects
                Input=$row.image; InputHash=$row.asm_hash; FailureImage=$name; FailureHash=$digest
            }
        }
    } finally {
        $pe.Dispose()
        $file.Dispose()
    }
}
function Export-RejectionGroups {
    param([string]$Name, [string[]]$Keys)
    $groups = foreach ($g in ($report | Group-Object -Property $Keys)) {
        $first = $g.Group[0]
        $record = [ordered]@{Requests=$g.Count; DistinctEntries=@($g.Group.Entry | Sort-Object -Unique).Count}
        foreach ($key in $Keys) { $record[$key] = $first.$key }
        $record['Example'] = $first.Entry
        [pscustomobject]$record
    }
    $groups | Sort-Object -Property @{Expression='Requests';Descending=$true},Reason |
        Export-Csv -LiteralPath "$out/$Name.csv" -Encoding utf8NoBOM
}
$report | Sort-Object Reason,Opcode,Group,Entry,Optimization,Argument |
    Export-Csv -LiteralPath "$out/requests.csv" -Encoding utf8NoBOM
Export-RejectionGroups 'by-reason' @('Reason')
Export-RejectionGroups 'by-opcode' @('Reason','Opcode')
Export-RejectionGroups 'by-method' @('Reason','Origin','Method','Opcode')
Export-RejectionGroups 'by-entry' @('Reason','Entry','Opcode')
