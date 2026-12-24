# Installs the latest yike release on Windows and adds it to your user PATH.
# $env:YIKE_BIN_DIR changes where it goes; $env:YIKE_VERSION (for example v0.1.0) picks a release.
& {
    $ErrorActionPreference = 'Stop'
    $ProgressPreference = 'SilentlyContinue'
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $repo = 'https://github.com/imleaver/yike-cli/releases'
    $base = if ($env:YIKE_VERSION) { "$repo/download/$env:YIKE_VERSION" } else { "$repo/latest/download" }
    $dir = if ($env:YIKE_BIN_DIR) { $env:YIKE_BIN_DIR } else { Join-Path $env:LOCALAPPDATA 'Programs\yike' }
    $file = 'yike-windows-x86_64.zip'
    $tmp = Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid())
    New-Item -ItemType Directory $tmp | Out-Null
    try {
        foreach ($n in $file, 'SHA256SUMS') { Invoke-WebRequest "$base/$n" -OutFile (Join-Path $tmp $n) -UseBasicParsing }
        $line = Get-Content (Join-Path $tmp 'SHA256SUMS') | Where-Object { $_.EndsWith(" $file") -or $_.EndsWith("*$file") }
        $got = (Get-FileHash (Join-Path $tmp $file) -Algorithm SHA256).Hash
        if (-not $line -or ($line -split '\s+')[0] -ne $got) { throw "Checksum mismatch for $file; nothing was installed." }
        Expand-Archive (Join-Path $tmp $file) (Join-Path $tmp 'x')
        New-Item -ItemType Directory -Force $dir | Out-Null
        Copy-Item (Join-Path $tmp 'x\yike.exe') $dir -Force
        $path = [Environment]::GetEnvironmentVariable('Path', 'User')
        if (($path -split ';') -notcontains $dir) {
            [Environment]::SetEnvironmentVariable('Path', ((@($path, $dir) | Where-Object { $_ }) -join ';'), 'User')
        }
        if (($env:Path -split ';') -notcontains $dir) { $env:Path += ";$dir" }
        Write-Host "Installed $(& (Join-Path $dir 'yike.exe') --version) to $dir"
        Write-Host 'Next: yike login'
    } finally { Remove-Item -Recurse -Force $tmp }
}
