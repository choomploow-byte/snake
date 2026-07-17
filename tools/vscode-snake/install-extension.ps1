$ErrorActionPreference = "Stop"

$source = Split-Path -Parent $MyInvocation.MyCommand.Path
$package = Get-Content -Raw (Join-Path $source "package.json") | ConvertFrom-Json
$targetRoot = Join-Path $env:USERPROFILE ".vscode\extensions"
$target = Join-Path $targetRoot ("snake.{0}-{1}" -f $package.name, $package.version)
$packageScript = Join-Path $source "package-vsix.ps1"
$vsixPath = & powershell -ExecutionPolicy Bypass -File $packageScript
if (-not $vsixPath -or -not (Test-Path -LiteralPath $vsixPath)) {
    throw "Could not build Snake VS Code extension package."
}

New-Item -ItemType Directory -Force -Path $targetRoot | Out-Null
if (Test-Path -LiteralPath $target) {
    Remove-Item -LiteralPath $target -Recurse -Force
}

Copy-Item -LiteralPath $source -Destination $target -Recurse -Force

if (Get-Command code -ErrorAction SilentlyContinue) {
    & code --install-extension $vsixPath --force | Out-Host
}

Write-Host "Installed Snake VS Code extension to $target"
Write-Host "Built VSIX package at $vsixPath"
Write-Host "Restart VS Code, then open any .snk file."
