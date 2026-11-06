$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot '..\..\cihaz\.pio\build\dev'
$dst = Join-Path $PSScriptRoot 'bin'
$files = 'bootloader.bin', 'partitions.bin', 'firmware.bin'
foreach ($f in $files) {
    if (-not (Test-Path (Join-Path $src $f))) {
        Write-Error "Dosya yok: $f ($src). Önce cihaz için 'pio run -e dev' derleyin."
        exit 1
    }
}
New-Item -ItemType Directory -Force $dst | Out-Null
foreach ($f in $files) {
    Copy-Item (Join-Path $src $f) (Join-Path $dst $f) -Force
    $p = Join-Path $dst $f
    $len = (Get-Item $p).Length
    $sha = (Get-FileHash $p -Algorithm SHA256).Hash
    "{0,-16} {1,9} bayt  SHA256 {2}" -f $f, $len, $sha
}
