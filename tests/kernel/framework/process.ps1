#requires -Version 7.0
# Each command writes a separate transcript. Use an isolated directory and
# never derive the reference runner's inputs from the native client's output.
function Invoke-FrameworkProcess {
    param(
        [Parameter(Mandatory)][string]$Work,
        [Parameter(Mandatory)][string]$Name,
        [Parameter(Mandatory)][string]$Executable,
        [string[]]$Arguments = @(),
        [int]$TimeoutMs = 120000
    )
    $process = [Diagnostics.Process]::new()
    try {
        $start = $process.StartInfo
        $start.FileName = $Executable
        $start.WorkingDirectory = $Work
        $start.UseShellExecute = $false
        $start.RedirectStandardOutput = $true
        $start.RedirectStandardError = $true
        foreach ($item in $Arguments) { $start.ArgumentList.Add($item) }
        if (!$process.Start()) { throw "Cannot launch $Name" }
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        $finished = $process.WaitForExit($TimeoutMs)
        if (!$finished) {
            $process.Kill($true)
            $process.WaitForExit()
        }
        [IO.File]::WriteAllText("$Work/$Name.stdout", $stdout.Result)
        [IO.File]::WriteAllText("$Work/$Name.stderr", $stderr.Result)
        [pscustomobject]@{
            Name = $Name
            Tool = [IO.Path]::GetFileName($Executable)
            Arguments = $Arguments
            ExitCode = $process.ExitCode
            TimedOut = !$finished
        } | ConvertTo-Json -Compress | Add-Content -LiteralPath "$Work/commands.jsonl" -Encoding utf8
        if (!$finished -or $process.ExitCode -ne 0) {
            throw "$Name failed ($($process.ExitCode)), timed out=$(!$finished). See $Work/$Name.stdout and .stderr"
        }
    } finally {
        $process.Dispose()
    }
}
