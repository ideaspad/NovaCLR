# Read official CLI flags and direct bases without executing the target DLL.
param([Parameter(Mandatory)][string]$Runtime, [Parameter(Mandatory)][string]$InputFile)
$ErrorActionPreference = 'Stop'
foreach ($group in (Import-Csv -LiteralPath $InputFile | Group-Object module)) {
    $path = Join-Path $Runtime ($group.Name + '.dll')
    $file = [System.IO.File]::OpenRead($path)
    $pe = [System.Reflection.PortableExecutable.PEReader]::new($file)
    try {
        $md = [System.Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
        $mvid = $md.GetGuid($md.GetModuleDefinition().Mvid).ToString()
        foreach ($r in $group.Group) {
            $rid = [Convert]::ToInt32($r.token.Substring(2), 16)
            $handle = [System.Reflection.Metadata.Ecma335.MetadataTokens]::MethodDefinitionHandle($rid)
            $m = $md.GetMethodDefinition($handle)
            $owner = $md.GetTypeDefinition($m.GetDeclaringType())
            $base = $owner.BaseType
            $parent = '-'
            if (!$base.IsNil -and ($base.Kind -in 'TypeDefinition','TypeReference')) {
                $idx = [System.Reflection.Metadata.Ecma335.MetadataTokens]::GetRowNumber($base)
                if ($base.Kind -eq 'TypeDefinition') {
                    $b = $md.GetTypeDefinition([System.Reflection.Metadata.Ecma335.MetadataTokens]::TypeDefinitionHandle($idx))
                } else {
                    $b = $md.GetTypeReference([System.Reflection.Metadata.Ecma335.MetadataTokens]::TypeReferenceHandle($idx))
                }
                $parent = $md.GetString($b.Namespace) + '.' + $md.GetString($b.Name)
            }
            $il = '-'
            $regions = 0
            if ($m.RelativeVirtualAddress -ne 0) {
                $body = [System.Reflection.Metadata.PEReaderExtensions]::GetMethodBody($pe, $m.RelativeVirtualAddress)
                $il = [Convert]::ToHexString($body.GetILBytes())
                $regions = $body.ExceptionRegions.Length
            }
            @($group.Name, $mvid, $r.token, $md.GetString($owner.Name), $md.GetString($m.Name),
              ([int]$m.Attributes).ToString('X4'), ([int]$m.ImplAttributes).ToString('X4'), $parent, $il, $regions) -join [char]9
        }
    } finally {
        $pe.Dispose()
        $file.Dispose()
    }
}
