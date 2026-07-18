param(
    [string[]]$Files,
    [string]$Subject = "CN=Snake Development",
    [switch]$CreateDevelopmentCertificate
)

$ErrorActionPreference = "Stop"

if (-not $Files -or $Files.Count -eq 0) {
    throw "Pass one or more executable paths with -Files."
}

$certificate = Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert |
    Where-Object { $_.Subject -eq $Subject -and $_.NotAfter -gt (Get-Date).AddDays(1) } |
    Sort-Object NotAfter -Descending |
    Select-Object -First 1

if (-not $certificate -and $CreateDevelopmentCertificate) {
    $certificate = New-SelfSignedCertificate -Type CodeSigningCert -Subject $Subject `
        -CertStoreLocation Cert:\CurrentUser\My -HashAlgorithm SHA256 `
        -KeyAlgorithm RSA -KeyLength 3072 -NotAfter (Get-Date).AddYears(2)
}

if (-not $certificate) {
    throw "No current-user code-signing certificate with subject '$Subject' was found. Provide a trusted certificate or use -CreateDevelopmentCertificate for local testing."
}

if ($CreateDevelopmentCertificate) {
    $temporaryCertificate = Join-Path $env:TEMP ("snake-code-signing-" + [guid]::NewGuid() + ".cer")
    Export-Certificate -Cert $certificate -FilePath $temporaryCertificate | Out-Null
    $publicCertificate = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2($temporaryCertificate)
    foreach ($storeName in @("TrustedPublisher", "TrustedPeople")) {
        $store = New-Object System.Security.Cryptography.X509Certificates.X509Store(
            $storeName, [System.Security.Cryptography.X509Certificates.StoreLocation]::CurrentUser)
        try {
            $store.Open([System.Security.Cryptography.X509Certificates.OpenFlags]::ReadWrite)
            $store.Add($publicCertificate)
        } finally {
            $store.Close()
        }
    }
    Remove-Item -LiteralPath $temporaryCertificate -Force
    Write-Warning "Trusted a development certificate for this Windows user only. Public releases need a publicly trusted code-signing certificate."
}

foreach ($file in $Files) {
    $resolved = (Resolve-Path -LiteralPath $file).Path
    $signature = Set-AuthenticodeSignature -LiteralPath $resolved -Certificate $certificate `
        -HashAlgorithm SHA256 -IncludeChain All
    if ($signature.Status -ne "Valid") {
        if ($certificate.Subject -eq "CN=Snake Development" -and $signature.SignerCertificate.Thumbprint -eq $certificate.Thumbprint) {
            Write-Warning "Signed $resolved for local development, but its self-signed chain is not public-trust valid."
        } else {
            throw "Signing failed for ${resolved}: $($signature.StatusMessage)"
        }
    } else {
        Write-Host "Signed $resolved ($($certificate.Thumbprint))"
    }
}
