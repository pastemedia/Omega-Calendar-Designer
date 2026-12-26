param([Parameter(Mandatory)][string[]]$Files)
$ErrorActionPreference = 'Stop'
if (-not $env:WINDOWS_PFX_BASE64) {
    Write-Warning 'No Windows signing certificate configured. Output is unsigned.'
    return
}
$bytes = [Convert]::FromBase64String($env:WINDOWS_PFX_BASE64)
$cert = [System.Security.Cryptography.X509Certificates.X509Certificate2]::new(
    $bytes, $env:WINDOWS_PFX_PASSWORD,
    [System.Security.Cryptography.X509Certificates.X509KeyStorageFlags]::UserKeySet)
try {
    if (-not $cert.HasPrivateKey) { throw 'Signing certificate lacks private key' }
    foreach ($file in $Files) {
        $signature = Set-AuthenticodeSignature -LiteralPath $file -Certificate $cert -HashAlgorithm SHA256 -TimestampServer 'http://timestamp.digicert.com'
        if ($signature.Status -ne 'Valid' -or -not $signature.TimeStamperCertificate) {
            throw "Signing failed for $file"
        }
    }
} finally {
    $cert.Dispose()
    [Array]::Clear($bytes, 0, $bytes.Length)
}
