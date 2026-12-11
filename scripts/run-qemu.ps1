# SPDX-License-Identifier: GPL-2.0-only

[CmdletBinding()]
param([string]$IsoPath)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if ([string]::IsNullOrWhiteSpace($IsoPath)) {
    $IsoPath = Join-Path $repo 'work\kernel-build\ouros-x86_64.iso'
}
$qemu = 'C:\Program Files\qemu\qemu-system-x86_64.exe'
if (-not (Test-Path -LiteralPath $qemu)) { throw "QEMU not found at $qemu; install it with winget as documented in README.md." }
if (-not (Test-Path -LiteralPath $IsoPath)) {
    & (Join-Path $PSScriptRoot 'build.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'ISO build failed.' }
}
& $qemu -machine q35 -m 256M -cdrom $IsoPath -boot d -serial stdio -vga std -no-reboot -no-shutdown
