param(
    [Parameter(Mandatory = $true)]
    [string]$OutputPath
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$version = (Get-Content -Raw (Join-Path $repoRoot "VERSION")).Trim()
$stageRoot = Join-Path $repoRoot "build\setup-payload"
$stage = Join-Path $stageRoot "Snake"
$snk = Join-Path $repoRoot "build\Release\SNK.exe"
$ide = Join-Path $repoRoot "build\Release\SnakeIDE.exe"
$vsix = Join-Path $repoRoot ("tools\vscode-snake\snake-language-{0}.vsix" -f $version)

if (-not (Test-Path -LiteralPath $snk)) {
    throw "SNK.exe is missing. Build Release first."
}
if (-not (Test-Path -LiteralPath $ide)) {
    throw "SnakeIDE.exe is missing. Build Release first."
}
& powershell -ExecutionPolicy Bypass -File (Join-Path $repoRoot "tools\vscode-snake\package-vsix.ps1") | Out-Host
if (-not (Test-Path -LiteralPath $vsix)) {
    throw "VS Code extension package was not created at $vsix."
}

if (Test-Path -LiteralPath $stageRoot) {
    Remove-Item -LiteralPath $stageRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $stage | Out-Null

Copy-Item -LiteralPath $snk -Destination (Join-Path $stage "SNK.exe") -Force
Copy-Item -LiteralPath $ide -Destination (Join-Path $stage "SnakeIDE.exe") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "VERSION") -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "LICENSE") -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "README.md") -Destination $stage -Force

foreach ($folder in @("assets", "docs", "examples")) {
    Copy-Item -LiteralPath (Join-Path $repoRoot $folder) -Destination (Join-Path $stage $folder) -Recurse -Force
}

New-Item -ItemType Directory -Force -Path (Join-Path $stage "updater") | Out-Null
Get-ChildItem -LiteralPath (Join-Path $repoRoot "updater") -File |
    Where-Object { $_.Name -ne "latest-windows-x64.metadata" } |
    Copy-Item -Destination (Join-Path $stage "updater") -Force

New-Item -ItemType Directory -Force -Path (Join-Path $stage "editor\vscode-extension") | Out-Null
Copy-Item -LiteralPath (Join-Path $repoRoot "tools\vscode-snake") -Destination (Join-Path $stage "editor\vscode-extension\snake-language") -Recurse -Force
Copy-Item -LiteralPath $vsix -Destination (Join-Path $stage ("Snake-Language-Support-{0}.vsix" -f $version)) -Force

@"
Snake $version

Installed files:
  SNK.exe       Snake interpreter and CLI
  SnakeIDE.exe  Snake IDE
  docs\site     Offline documentation
  examples      Example Snake programs
  assets        Branding and icons
"@ | Set-Content -LiteralPath (Join-Path $stage "INSTALL-MANIFEST.txt") -Encoding UTF8

$outputFull = if ([System.IO.Path]::IsPathRooted($OutputPath)) {
    [System.IO.Path]::GetFullPath($OutputPath)
} else {
    [System.IO.Path]::GetFullPath((Join-Path $repoRoot $OutputPath))
}
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $outputFull) | Out-Null
Remove-Item -LiteralPath $outputFull -Force -ErrorAction SilentlyContinue
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $outputFull -Force
Write-Host "Created setup payload $outputFull"
