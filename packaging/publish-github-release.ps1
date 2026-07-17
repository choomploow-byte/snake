param(
    [string]$Repository = "choomploow-byte/snake",
    [ValidateSet("public", "private")]
    [string]$Visibility = "public"
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$version = (Get-Content -Raw (Join-Path $repoRoot "VERSION")).Trim()
$tag = "v$version"
$releaseDir = Join-Path $repoRoot "releases"
$installer = Join-Path $releaseDir "Snake-Setup-$version-Windows-x64.exe"
$portable = Join-Path $releaseDir "Snake-Portable-$version-Windows-x64.zip"
$vsix = Join-Path $releaseDir "snake-language-$version.vsix"
$metadata = Join-Path $repoRoot "updater\latest-windows-x64.metadata"

if (-not (Get-Command gh -ErrorAction SilentlyContinue)) {
    throw "GitHub CLI is required. Install it with: winget install --id GitHub.cli -e"
}
gh auth status | Out-Host

if (-not (Test-Path -LiteralPath (Join-Path $repoRoot ".git"))) {
    git -C $repoRoot init
    git -C $repoRoot branch -M main
}

if (-not (git -C $repoRoot remote get-url origin 2>$null)) {
    git -C $repoRoot remote add origin "https://github.com/$Repository.git"
}

if (-not (gh repo view $Repository 2>$null)) {
    gh repo create $Repository "--$Visibility" --source $repoRoot --remote origin --push
} else {
    git -C $repoRoot push -u origin main
}

git -C $repoRoot push origin $tag

foreach ($asset in @($installer, $portable, $vsix, $metadata)) {
    if (-not (Test-Path -LiteralPath $asset)) {
        throw "Missing release asset: $asset"
    }
}

if (gh release view $tag --repo $Repository 2>$null) {
    gh release upload $tag $installer $portable $vsix $metadata --repo $Repository --clobber
} else {
    gh release create $tag $installer $portable $vsix $metadata --repo $Repository --title "Snake $version" --notes "Snake $version Windows release."
}

Write-Host "Published https://github.com/$Repository/releases/tag/$tag"
