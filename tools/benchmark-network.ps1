param(
    [string]$SnakeExe = "$PSScriptRoot\..\build\Release\SNK.exe",
    [string]$Url = "http://127.0.0.1:8765/",
    [ValidateRange(1, 10000)][int]$Requests = 100,
    [ValidateRange(1, 128)][int]$Concurrency = 8
)

$ErrorActionPreference = "Stop"
$snake = (Resolve-Path $SnakeExe).Path
$program = (Resolve-Path "$PSScriptRoot\benchmark-request.snk").Path
$temporary = Join-Path ([IO.Path]::GetTempPath()) ("snake-network-benchmark-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $temporary | Out-Null
$env:SNAKE_NO_UPDATE_CHECK = "1"

$serverJob = $null
if ($Url -eq "http://127.0.0.1:8765/") {
    $serverJob = Start-Job -ArgumentList $Requests -ScriptBlock {
        param($ExpectedRequests)
        $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 8765)
        $listener.Start()
        try {
            for ($requestIndex = 0; $requestIndex -lt $ExpectedRequests; $requestIndex++) {
                $client = $listener.AcceptTcpClient()
                $stream = $client.GetStream()
                $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::ASCII, $false, 1024, $true)
                while (($line = $reader.ReadLine()) -ne $null -and $line -ne "") { }
                $body = [Text.Encoding]::UTF8.GetBytes('{"ok":true}')
                $header = [Text.Encoding]::ASCII.GetBytes(
                    "HTTP/1.1 200 OK`r`nContent-Type: application/json`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n")
                $stream.Write($header, 0, $header.Length)
                $stream.Write($body, 0, $body.Length)
                $stream.Flush()
                $client.Close()
            }
        } finally {
            $listener.Stop()
        }
    }
    Start-Sleep -Milliseconds 300
}

try {
    $latencies = [Collections.Generic.List[double]]::new()
    $peakMemory = 0L
    $cpuSeconds = 0.0
    $completed = 0
    $overall = [Diagnostics.Stopwatch]::StartNew()
    while ($completed -lt $Requests) {
        $batchSize = [Math]::Min($Concurrency, $Requests - $completed)
        $batch = @()
        for ($index = 0; $index -lt $batchSize; $index++) {
            $output = Join-Path $temporary ("out-" + $completed + "-" + $index + ".txt")
            $errorFile = Join-Path $temporary ("err-" + $completed + "-" + $index + ".txt")
            $watch = [Diagnostics.Stopwatch]::StartNew()
            $process = Start-Process -FilePath $snake -ArgumentList @("run", $program, "--headless", "--", $Url) `
                -RedirectStandardOutput $output -RedirectStandardError $errorFile -PassThru -WindowStyle Hidden
            $batch += [pscustomobject]@{ Process = $process; Watch = $watch; ErrorFile = $errorFile; Cpu = 0.0 }
        }
        do {
            $active = $false
            foreach ($item in $batch) {
                $item.Process.Refresh()
                if (-not $item.Process.HasExited) {
                    $active = $true
                    $peakMemory = [Math]::Max($peakMemory, $item.Process.WorkingSet64)
                    $item.Cpu = [Math]::Max($item.Cpu, $item.Process.TotalProcessorTime.TotalSeconds)
                }
            }
            if ($active) { Start-Sleep -Milliseconds 5 }
        } while ($active)
        foreach ($item in $batch) {
            $item.Process.WaitForExit()
            $item.Process.Refresh()
            $item.Watch.Stop()
            $errorText = Get-Content $item.ErrorFile -Raw
            $exitCode = $item.Process.ExitCode
            if (($null -ne $exitCode -and $exitCode -ne 0) -or -not [string]::IsNullOrWhiteSpace($errorText)) {
                throw "Snake request failed: $errorText"
            }
            $latencies.Add($item.Watch.Elapsed.TotalMilliseconds)
            $cpuSeconds += $item.Cpu
        }
        $completed += $batchSize
    }
    $overall.Stop()
    $sorted = $latencies | Sort-Object
    function Percentile([double]$fraction) {
        $position = [Math]::Min($sorted.Count - 1, [Math]::Floor($fraction * $sorted.Count))
        return [Math]::Round($sorted[$position], 2)
    }
    $os = Get-CimInstance Win32_OperatingSystem
    $cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
    [pscustomobject]@{
        SnakeVersion = (& $snake --version | Select-Object -First 1)
        BuildMode = "Release"
        OperatingSystem = $os.Caption + " " + $os.Version
        Processor = $cpu.Name
        LogicalProcessors = $cpu.NumberOfLogicalProcessors
        Requests = $Requests
        Concurrency = $Concurrency
        RequestsPerSecond = [Math]::Round($Requests / $overall.Elapsed.TotalSeconds, 2)
        P50Milliseconds = Percentile 0.50
        P95Milliseconds = Percentile 0.95
        P99Milliseconds = Percentile 0.99
        PeakProcessBytes = $peakMemory
        TotalCpuSeconds = [Math]::Round($cpuSeconds, 3)
        Procedure = "Concurrent SNK processes, one native HTTP GET each; includes interpreter startup"
    } | Format-List
} finally {
    if ($serverJob) {
        if ($serverJob.State -eq "Running") { Stop-Job $serverJob -ErrorAction SilentlyContinue }
        Remove-Job $serverJob -Force -ErrorAction SilentlyContinue
    }
    Remove-Item -LiteralPath $temporary -Recurse -Force -ErrorAction SilentlyContinue
}
