<#
.SYNOPSIS
    trinix: run trinix on the trivm emulator, on Windows.

.DESCRIPTION
    trinix [run] [-Machine trivm|riscv64] [-Cpus N] [-NoNet] [-Forward H:G[,H:G]] [-Disk FILE]
        boots trinix from its disk (4 harts and the network by default).
        Ctrl-] leaves the emulator; `shutdown` inside powers off.
    trinix init [-Machine M] [-From FILE|URL] [-Force]
        puts a disk image in place: a .img, a .img.gz or a .zip holding
        one, from a file or a URL (by default this release's image:
        $env:TRINIX_DOWNLOADS\VERSION\FILE, https://trinixos.com/get); from a URL the SHA256SUMS beside it,
        when there is one, must name it with the same SHA-256.
    trinix where [-Machine M]
        the emulator, the firmware and the disk this would use.

    The emulator (trivm.exe) and the firmware (bios.trx for trivm,
    bios.elf for riscv64; beside this script or in firmware\) come with
    the release. Disks live in %LOCALAPPDATA%\trinix\<machine>\disk.img
    and are kept across runs. trinix.cmd runs this script whatever the
    execution policy.

    Written for Windows PowerShell 5.1, which every Windows 10 and 11 has.
#>
param(
    [Parameter(Position = 0)][ValidateSet('run', 'init', 'where', 'help')][string]$Command = 'run',
    [ValidateSet('trivm', 'riscv64')][string]$Machine = 'trivm',
    [int]$Cpus = 4,
    [switch]$NoNet,
    [string[]]$Forward = @(),
    [string]$Disk = '',
    [string]$From = '',
    [switch]$Force
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'      # Invoke-WebRequest is far slower with its progress bar

function Fail([string]$Message) {
    [Console]::Error.WriteLine("trinix: $Message")
    exit 1
}

$Here = $PSScriptRoot
$Data = Join-Path $env:LOCALAPPDATA 'trinix'

# the emulator: trivm.exe beside this script ($env:TRINIX_EMULATOR for tests)
function Get-Emulator {
    if ($env:TRINIX_EMULATOR) { return $env:TRINIX_EMULATOR }
    $p = Join-Path $Here 'trivm.exe'
    if (-not (Test-Path -LiteralPath $p)) { Fail "no trivm.exe beside $PSCommandPath" }
    return $p
}

function Get-Firmware {
    $name = if ($Machine -eq 'riscv64') { 'bios.elf' } else { 'bios.trx' }
    foreach ($dir in @($Here, (Join-Path $Here 'firmware'))) {
        $p = Join-Path $dir $name
        if (Test-Path -LiteralPath $p) { return $p }
    }
    Fail "no firmware $name beside $PSCommandPath or in its firmware folder"
}

function Get-DiskPath {
    if ($Disk) { return $Disk }
    return Join-Path (Join-Path $Data $Machine) 'disk.img'
}

# --- init: a disk image in place ---

function Expand-Gzip([string]$Source, [string]$Target) {
    $in = [IO.File]::OpenRead($Source)
    try {
        $gz = New-Object IO.Compression.GZipStream($in, [IO.Compression.CompressionMode]::Decompress)
        $out = [IO.File]::Create($Target)
        try { $gz.CopyTo($out) } finally { $out.Dispose(); $gz.Dispose() }
    } finally { $in.Dispose() }
}

function Install-Image([string]$Source, [string]$Name, [string]$Target) {
    $tmp = "$Target.new"
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Force }
    if ($Name -match '\.img\.gz$') {
        Expand-Gzip $Source $tmp
    } elseif ($Name -match '\.zip$') {
        # the one .img entry, read straight into place: nothing of the
        # archive is unpacked anywhere else (no entry can reach out of a folder)
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $zip = [IO.Compression.ZipFile]::OpenRead($Source)
        try {
            $imgs = @($zip.Entries | Where-Object { $_.FullName -match '\.img$' })
            if ($imgs.Count -ne 1) { Fail "$Name holds $($imgs.Count) .img files, not one" }
            $in = $imgs[0].Open()
            $out = [IO.File]::Create($tmp)
            try { $in.CopyTo($out) } finally { $out.Dispose(); $in.Dispose() }
        } finally { $zip.Dispose() }
    } elseif ($Name -match '\.img$') {
        Copy-Item -LiteralPath $Source -Destination $tmp
    } else {
        Fail "$Name is not a .img, .img.gz or .zip"
    }
    Move-Item -LiteralPath $tmp -Destination $Target -Force      # whole, or not at all
}

# the SHA-256 that the SHA256SUMS beside a URL gives its file, or '' without one
function Get-ExpectedHash([string]$Url) {
    $base = $Url.Substring(0, $Url.LastIndexOf('/') + 1)
    $name = $Url.Substring($Url.LastIndexOf('/') + 1)
    try { $sums = (Invoke-WebRequest -UseBasicParsing -Uri ($base + 'SHA256SUMS')).Content }
    catch { return '' }
    if ($sums -is [byte[]]) { $sums = [Text.Encoding]::UTF8.GetString($sums) }
    foreach ($line in ($sums -split "`n")) {
        $w = $line.Trim() -split '\s+\*?'
        if ($w.Count -eq 2 -and $w[1] -eq $name) { return $w[0].ToLower() }
    }
    Fail "SHA256SUMS at $base does not name $name"
}

function Invoke-Init {
    $target = Get-DiskPath
    if ((Test-Path -LiteralPath $target) -and -not $Force) {
        Fail "$target is there already: your files are on it (-Force to replace it)"
    }
    if (-not $From) {
        foreach ($n in @("trinix-$Machine.img.gz", "trinix-$Machine.img")) {    # an image the release brought
            $p = Join-Path (Join-Path $Here 'images') $n
            if (Test-Path -LiteralPath $p) { $From = $p; break }
        }
        $vf = Join-Path $Here 'VERSION'
        if (-not $From -and (Test-Path -LiteralPath $vf)) {      # this release's image on the mirror
            $v = (Get-Content -LiteralPath $vf -TotalCount 1).Trim()
            $base = if ($env:TRINIX_DOWNLOADS) { $env:TRINIX_DOWNLOADS.TrimEnd('/') } else { 'https://trinixos.com/get' }
            $From = "$base/$v/trinix-$v-$Machine.img.gz"
        }
        if (-not $From) { Fail "no image to start from: give -From FILE or URL (releases: https://trinixos.com)" }
    }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
    if ($From -match '^https?://') {
        $name = $From.Substring($From.LastIndexOf('/') + 1)
        $dl = Join-Path ([IO.Path]::GetTempPath()) ("trinix-" + [guid]::NewGuid() + "-" + $name)
        try {
            Write-Host "trinix: fetching $From"
            Invoke-WebRequest -UseBasicParsing -Uri $From -OutFile $dl
            $want = Get-ExpectedHash $From
            if ($want) {
                $got = (Get-FileHash -Algorithm SHA256 -LiteralPath $dl).Hash.ToLower()
                if ($got -ne $want) { Fail "$name has SHA-256 $got, SHA256SUMS says $want" }
                Write-Host "trinix: SHA-256 checked against SHA256SUMS"
            } elseif (Test-Path -LiteralPath (Join-Path $Here 'release.pub')) {     # a release's launcher: never unchecked
                Fail "no SHA256SUMS beside ${From}: not installing an image that cannot be checked"
            } else {
                Write-Host "trinix: no SHA256SUMS beside it: not checked"
            }
            Install-Image $dl $name $target
        } finally {
            if (Test-Path -LiteralPath $dl) { Remove-Item -LiteralPath $dl -Force }
        }
    } else {
        if (-not (Test-Path -LiteralPath $From)) { Fail "no file $From" }
        Install-Image (Resolve-Path -LiteralPath $From).Path (Split-Path -Leaf $From) $target
    }
    Write-Host "trinix: $Machine disk ready: $target"
}

# --- run ---

function Invoke-Run {
    $max = 8                                   # what trinix runs on (HARTS_MAX), either machine
    if ($Cpus -lt 1 -or $Cpus -gt $max) { Fail "-Cpus takes 1..$max on $Machine" }
    $target = Get-DiskPath
    if (-not (Test-Path -LiteralPath $target)) { Fail "no disk at ${target}: trinix init -Machine $Machine -From FILE|URL first" }
    $emu = Get-Emulator
    $fw = Get-Firmware
    $a = @()
    if ($Machine -eq 'riscv64') { $a += @('-m', 'rv64', '--no-host-calls') }
    $a += @('-c', "$Cpus")
    if (-not $NoNet) { $a += '-n' }
    foreach ($f in $Forward) {
        foreach ($x in ($f -split ',')) {
            if ($x -notmatch '^\d+:\d+$') { Fail "bad -Forward $x (hostport:guestport)" }
            $a += @('-N', $x)
        }
    }
    $a += @('-d', $target, $fw)
    & $emu @a
    exit $LASTEXITCODE
}

switch ($Command) {
    'run'   { Invoke-Run }
    'init'  { Invoke-Init }
    'where' {
        Write-Host "emulator: $(Get-Emulator)"
        Write-Host "firmware: $(Get-Firmware)"
        $d = Get-DiskPath
        $state = if (Test-Path -LiteralPath $d) { '' } else { ' (none yet: trinix init)' }
        Write-Host "disk:     $d$state"
    }
    'help'  { Get-Help $PSCommandPath -Detailed }
}
