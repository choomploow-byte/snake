$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$version = (Get-Content -Raw (Join-Path $repoRoot "VERSION")).Trim()
$releaseDir = Join-Path $repoRoot "releases"
$stage = Join-Path $repoRoot "build\portable\Snake-$version"
$zip = Join-Path $releaseDir ("Snake-Portable-{0}-Windows-x64.zip" -f $version)
$exe = Join-Path $repoRoot "build\Release\SNK.exe"
$ide = Join-Path $repoRoot "build\Release\SnakeIDE.exe"
$vsix = Join-Path $repoRoot ("tools\vscode-snake\snake-language-{0}.vsix" -f $version)

if (-not (Test-Path -LiteralPath $exe)) {
    throw "Build SNK.exe first: cmake --build build --config Release"
}
if (-not (Test-Path -LiteralPath $ide)) {
    throw "Build SnakeIDE.exe first: cmake --build build --config Release"
}

New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null
if (Test-Path -LiteralPath $stage) {
    Remove-Item -LiteralPath $stage -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $stage | Out-Null

Copy-Item -LiteralPath $exe -Destination (Join-Path $stage "SNK.exe") -Force
Copy-Item -LiteralPath $ide -Destination (Join-Path $stage "SnakeIDE.exe") -Force
foreach ($folder in @("assets", "docs", "examples", "installer")) {
    Copy-Item -LiteralPath (Join-Path $repoRoot $folder) -Destination (Join-Path $stage $folder) -Recurse -Force
}

New-Item -ItemType Directory -Force -Path (Join-Path $stage "updater") | Out-Null
Get-ChildItem -LiteralPath (Join-Path $repoRoot "updater") -File |
    Where-Object { $_.Name -ne "latest-windows-x64.metadata" } |
    Copy-Item -Destination (Join-Path $stage "updater") -Force

New-Item -ItemType Directory -Force -Path (Join-Path $stage "editor\vscode-extension") | Out-Null
Copy-Item -LiteralPath (Join-Path $repoRoot "tools\vscode-snake") -Destination (Join-Path $stage "editor\vscode-extension\snake-language") -Recurse -Force
if (Test-Path -LiteralPath $vsix) {
    Copy-Item -LiteralPath $vsix -Destination (Join-Path $stage ("Snake-Language-Support-{0}.vsix" -f $version)) -Force
}

@"
Snake Portable $version

Run:
  .\SNK.exe --help
  .\SNK.exe run examples\hello.snk
  .\SNK.exe documentation

Portable limitations:
  PATH registration, Start menu entries, and .snk file associations require installation.
"@ | Set-Content -LiteralPath (Join-Path $stage "README-PORTABLE.txt") -Encoding UTF8

Remove-Item -LiteralPath $zip -Force -ErrorAction SilentlyContinue
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip -Force
Write-Host "Created $zip"
