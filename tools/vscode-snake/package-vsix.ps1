$ErrorActionPreference = "Stop"

$source = Split-Path -Parent $MyInvocation.MyCommand.Path
$package = Get-Content -Raw (Join-Path $source "package.json") | ConvertFrom-Json
$vsixPath = Join-Path $source ("{0}-{1}.vsix" -f $package.name, $package.version)
$zipPath = Join-Path $source ("{0}-{1}.zip" -f $package.name, $package.version)
$temp = Join-Path $env:TEMP ("snake-vsix-" + [guid]::NewGuid().ToString())
$extensionDir = Join-Path $temp "extension"

New-Item -ItemType Directory -Force -Path $extensionDir | Out-Null
Copy-Item -LiteralPath (Join-Path $source "package.json") -Destination $extensionDir
Copy-Item -LiteralPath (Join-Path $source "extension.js") -Destination $extensionDir
Copy-Item -LiteralPath (Join-Path $source "language-configuration.json") -Destination $extensionDir
Copy-Item -LiteralPath (Join-Path $source "README.md") -Destination $extensionDir
Copy-Item -LiteralPath (Join-Path $source "snippets") -Destination $extensionDir -Recurse
Copy-Item -LiteralPath (Join-Path $source "syntaxes") -Destination $extensionDir -Recurse
Copy-Item -LiteralPath (Join-Path $source "images") -Destination $extensionDir -Recurse

$manifest = @"
<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011">
  <Metadata>
    <Identity Language="en-US" Id="$($package.name)" Version="$($package.version)" Publisher="$($package.publisher)" />
    <DisplayName>$($package.displayName)</DisplayName>
    <Description xml:space="preserve">$($package.description)</Description>
    <Tags>snake,language,formatter,snippets</Tags>
    <Categories>Programming Languages,Formatters,Snippets</Categories>
  </Metadata>
  <Installation>
    <InstallationTarget Id="Microsoft.VisualStudio.Code" />
  </Installation>
  <Dependencies />
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true" />
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true" />
  </Assets>
</PackageManifest>
"@

$contentTypes = @"
<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="json" ContentType="application/json" />
  <Default Extension="js" ContentType="application/javascript" />
  <Default Extension="md" ContentType="text/markdown" />
  <Default Extension="vsixmanifest" ContentType="text/xml" />
</Types>
"@

Set-Content -LiteralPath (Join-Path $temp "extension.vsixmanifest") -Value $manifest -Encoding UTF8
Set-Content -LiteralPath (Join-Path $temp "[Content_Types].xml") -Value $contentTypes -Encoding UTF8

Remove-Item -LiteralPath $vsixPath -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath $zipPath -Force -ErrorAction SilentlyContinue
Compress-Archive -LiteralPath @(
    (Join-Path $temp "extension"),
    (Join-Path $temp "extension.vsixmanifest"),
    (Join-Path $temp "[Content_Types].xml")
) -DestinationPath $zipPath -Force
Move-Item -LiteralPath $zipPath -Destination $vsixPath -Force

Remove-Item -LiteralPath $temp -Recurse -Force
Write-Output $vsixPath
