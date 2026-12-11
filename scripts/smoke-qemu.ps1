# SPDX-License-Identifier: GPL-2.0-only

[CmdletBinding()]
param([int]$TimeoutSeconds = 10, [switch]$ExpectException, [int]$MemoryMiB = 256)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$qemu = 'C:\Program Files\qemu\qemu-system-x86_64.exe'
$buildName = if ($ExpectException) { 'kernel-build-exception' } else { 'kernel-build' }
$buildDir = Join-Path $repo "work\$buildName"
$iso = Join-Path $buildDir 'ouros-x86_64.iso'
$log = Join-Path $buildDir 'qemu-serial.log'
if (-not (Test-Path -LiteralPath $qemu)) { throw "QEMU not found at $qemu." }
if ($MemoryMiB -lt 64 -or $MemoryMiB -gt 4096) { throw 'MemoryMiB must be between 64 and 4096.' }
if ($ExpectException) { & (Join-Path $PSScriptRoot 'build.ps1') -TestException }
else { & (Join-Path $PSScriptRoot 'build.ps1') }
if ($LASTEXITCODE -ne 0) { throw 'Kernel/ISO build failed before the QEMU smoke test.' }
if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log -Force }

$arguments = @('-machine', 'q35', '-m', "${MemoryMiB}M", '-cdrom', $iso, '-boot', 'd', '-serial', 'stdio', '-monitor', 'none', '-display', 'none', '-no-reboot', '-no-shutdown')
$process = Start-Process -FilePath $qemu -ArgumentList $arguments -RedirectStandardOutput $log -PassThru -WindowStyle Hidden
try {
    $process.WaitForExit($TimeoutSeconds * 1000) | Out-Null
}
finally {
    if (-not $process.HasExited) { Stop-Process -Id $process.Id -Force }
    try { $process.WaitForExit(3000) | Out-Null } catch { }
}

$contents = if (Test-Path -LiteralPath $log) { Get-Content -Raw -LiteralPath $log } else { '' }
$expected = if ($ExpectException) {
    @('[boot] CPU exception IDT installed', '[PANIC] CPU exception: invalid opcode', '[PANIC] vector: 0x06')
} else {
    if ($contents.Contains('[PANIC]')) { throw "Kernel panicked. Serial output:`n$contents" }
    @('[INFO] serial logger initialized', '[DEBUG] formatter self-check: 42 0x000000000000002a', '[boot] Limine protocol and 64 KiB stack verified', '[boot] four-level x86-64 paging verified', '[INFO] Limine physical memory map validated', '[INFO] memory-map overflow, alignment, and overlap tests passed', '[mem] fully usable pages:', '[INFO] bitmap verified disjoint from kernel and Limine-reserved regions', '[INFO] PMM allocation, contiguous-run, HHDM, reserved-page, and insufficient-memory checks passed', '[vmm] inactive owned PML4 at physical', '[INFO] inactive VMM owned-root, CR3 switch readiness, mapping independence, translation, RW/US permissions, conditional NX, and cleanup tests passed', '[boot] kernel initialization complete; idle loop entered')
}
$missing = @($expected | Where-Object { -not $contents.Contains($_) })
if ($missing.Length -ne 0) {
    throw "Kernel boot markers missing: $($missing -join ', '). Serial output:`n$contents"
}
Write-Host 'QEMU smoke test passed. Observed all expected serial boot messages:'
Write-Host $contents
