param(
    [Parameter(Mandatory = $true)]
    [string]$ExePath
)

$ErrorActionPreference = "Stop"
$resolvedExe = (Resolve-Path -LiteralPath $ExePath).Path
$installDir = Join-Path $env:LOCALAPPDATA "Snake"
New-Item -ItemType Directory -Force -Path $installDir | Out-Null
$targetExe = Join-Path $installDir "SNK.exe"
Copy-Item -LiteralPath $resolvedExe -Destination $targetExe -Force

$repoRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$assetRoot = Join-Path $repoRoot "assets"
$docsRoot = Join-Path $repoRoot "docs"
$toolsRoot = Join-Path $repoRoot "tools"
$examplesRoot = Join-Path $repoRoot "examples"
foreach ($folder in @("assets", "docs", "tools", "examples", "updater")) {
    $source = Join-Path $repoRoot $folder
    if (Test-Path -LiteralPath $source) {
        $destination = Join-Path $installDir $folder
        if (Test-Path -LiteralPath $destination) {
            Remove-Item -LiteralPath $destination -Recurse -Force
        }
        Copy-Item -LiteralPath $source -Destination $destination -Recurse -Force
    }
}

$iconPath = Join-Path $installDir "assets\icons\snake.ico"

$userPath = [Environment]::GetEnvironmentVariable("Path", "User")
$parts = @()
if ($userPath) {
    $parts = $userPath -split ';' | Where-Object { $_ -ne "" }
}
if ($parts -notcontains $installDir) {
    $newPath = ($parts + $installDir) -join ';'
    [Environment]::SetEnvironmentVariable("Path", $newPath, "User")
}

New-Item -Path "HKCU:\Software\Classes\.snk" -Force | Out-Null
Set-ItemProperty -Path "HKCU:\Software\Classes\.snk" -Name "(default)" -Value "SnakeFile"

New-Item -Path "HKCU:\Software\Classes\SnakeFile" -Force | Out-Null
Set-ItemProperty -Path "HKCU:\Software\Classes\SnakeFile" -Name "(default)" -Value "Snake Source File"

New-Item -Path "HKCU:\Software\Classes\SnakeFile\DefaultIcon" -Force | Out-Null
Set-ItemProperty -Path "HKCU:\Software\Classes\SnakeFile\DefaultIcon" -Name "(default)" -Value "`"$iconPath`",0"

New-Item -Path "HKCU:\Software\Classes\SnakeFile\shell\open\command" -Force | Out-Null
$command = '"' + $targetExe + '" run --pause-on-exit "%1"'
Set-ItemProperty -Path "HKCU:\Software\Classes\SnakeFile\shell\open\command" -Name "(default)" -Value $command

$actions = @{
    "Run with Snake" = '"' + $targetExe + '" run --pause-on-exit "%1"'
    "Debug with Snake" = '"' + $targetExe + '" debug --pause-on-exit "%1"'
    "Check with Snake" = '"' + $targetExe + '" check --pause-on-exit "%1"'
    "Format with Snake" = '"' + $targetExe + '" format "%1"'
}

foreach ($name in $actions.Keys) {
    $keyName = ($name -replace '[^A-Za-z0-9]', '')
    $keyPath = "HKCU:\Software\Classes\SnakeFile\shell\$keyName"
    New-Item -Path "$keyPath\command" -Force | Out-Null
    Set-ItemProperty -Path $keyPath -Name "(default)" -Value $name
    Set-ItemProperty -Path "$keyPath\command" -Name "(default)" -Value $actions[$name]
}

Write-Host "Installed Snake to $installDir"
Write-Host ".snk files are associated with Snake."
Write-Host "Open a new terminal for PATH changes to take effect."
