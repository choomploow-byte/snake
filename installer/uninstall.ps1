$ErrorActionPreference = "Stop"
$installDir = Join-Path $env:LOCALAPPDATA "Snake"

Remove-Item -Path "HKCU:\Software\Classes\.snk" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -Path "HKCU:\Software\Classes\SnakeFile" -Recurse -Force -ErrorAction SilentlyContinue

$userPath = [Environment]::GetEnvironmentVariable("Path", "User")
if ($userPath) {
    $parts = $userPath -split ';' | Where-Object { $_ -and ($_ -ne $installDir) }
    [Environment]::SetEnvironmentVariable("Path", ($parts -join ';'), "User")
}

Remove-Item -LiteralPath $installDir -Recurse -Force -ErrorAction SilentlyContinue
Write-Host "Snake was uninstalled for the current user."
