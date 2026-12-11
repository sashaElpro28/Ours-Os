# SPDX-License-Identifier: GPL-2.0-only

[CmdletBinding()]
param([switch]$BuildOnly, [switch]$TestException)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$work = Join-Path $repo 'work'
$buildName = if ($TestException) { 'kernel-build-exception' } else { 'kernel-build' }
$build = Join-Path $work $buildName
$isoRoot = Join-Path $build 'iso-root'
$cache = Join-Path $work 'cache'
$limineVersion = '12.11.3'
$llvmBin = 'C:\Program Files\LLVM\bin'
$msysBin = 'C:\msys64\usr\bin'
$limineArchive = Join-Path $cache "limine-binary-$limineVersion.zip"
$limineExtract = Join-Path $cache "limine-binary-$limineVersion"

function Require-File([string]$Path, [string]$Description) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "$Description not found at '$Path'. Install the native Windows toolchain described in README.md."
    }
}

function Invoke-Checked([string]$Executable, [string[]]$Arguments) {
    Write-Host ('> ' + $Executable + ' ' + ($Arguments -join ' '))
    & $Executable @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed with exit code $LASTEXITCODE`: $Executable"
    }
}

$clang = Join-Path $llvmBin 'clang.exe'
$lld = Join-Path $llvmBin 'ld.lld.exe'
Require-File $clang 'LLVM clang'
Require-File $lld 'LLVM lld'
New-Item -ItemType Directory -Force -Path $build, $cache | Out-Null

$commonFlags = @('--target=x86_64-unknown-none-elf', '-std=c17', '-O2', '-g', '-Wall', '-Wextra', '-Werror', '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-fno-pie', '-fno-asynchronous-unwind-tables', '-fno-unwind-tables', '-mno-red-zone', '-mno-sse', '-mno-mmx', '-mcmodel=kernel', '-I', (Join-Path $repo 'include'), '-I', (Join-Path $repo 'vendor\limine'), '-I', (Join-Path $repo 'src\kernel'), '-I', (Join-Path $repo 'src\arch\x86_64'), '-I', (Join-Path $repo 'src\mm'), '-I', (Join-Path $repo 'src\drivers'), '-I', (Join-Path $repo 'src\fs'))
$objects = @()
$sources = @(
    @{ Path = 'src\arch\x86_64\entry.S'; Name = 'entry.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\exceptions.S'; Name = 'exceptions-asm.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\exceptions.c'; Name = 'exceptions.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\isr_asm.S'; Name = 'isr-asm.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\isr.c'; Name = 'isr.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\pic.c'; Name = 'pic.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\pit.c'; Name = 'pit.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\keyboard.c'; Name = 'keyboard.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\ata.c'; Name = 'ata.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\mouse.c'; Name = 'mouse.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\gdt.c'; Name = 'gdt.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\gdt.S'; Name = 'gdt-asm.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\usermode.S'; Name = 'usermode.o'; Flags = @() },
    @{ Path = 'src\fs\fat.c'; Name = 'fat.o'; Flags = @() },
    @{ Path = 'src\arch\x86_64\context.S'; Name = 'context.o'; Flags = @() },
    @{ Path = 'src\drivers\video.c'; Name = 'video.o'; Flags = @() },
    @{ Path = 'src\kernel\kernel.c'; Name = 'kernel.o'; Flags = @() },
    @{ Path = 'src\kernel\task.c'; Name = 'task.o'; Flags = @() },
    @{ Path = 'src\kernel\scheduler.c'; Name = 'scheduler.o'; Flags = @() },
    @{ Path = 'src\kernel\shell.c'; Name = 'shell.o'; Flags = @() },
    @{ Path = 'src\kernel\window.c'; Name = 'window.o'; Flags = @() },
    @{ Path = 'src\kernel\desktop.c'; Name = 'desktop.o'; Flags = @() },
    @{ Path = 'src\kernel\taskbar.c'; Name = 'taskbar.o'; Flags = @() },
    @{ Path = 'src\mm\memory_map.c'; Name = 'memory-map.o'; Flags = @() },
    @{ Path = 'src\mm\memory_map_test.c'; Name = 'memory-map-test.o'; Flags = @() },
    @{ Path = 'src\mm\page_allocator.c'; Name = 'page-allocator.o'; Flags = @() },
    @{ Path = 'src\mm\page_allocator_test.c'; Name = 'page-allocator-test.o'; Flags = @() },
    @{ Path = 'src\mm\vmm.c'; Name = 'vmm.o'; Flags = @() },
    @{ Path = 'src\kernel\serial.c'; Name = 'serial.o'; Flags = @() },
    @{ Path = 'src\kernel\panic.c'; Name = 'panic.o'; Flags = @() }
)

foreach ($source in $sources) {
    $object = Join-Path $build $source.Name
    $sourcePath = Join-Path $repo $source.Path
    Require-File $sourcePath 'Kernel source'
    $testFlags = if ($TestException -and $source.Path -eq 'src\kernel\kernel.c') { @('-DOUR_OS_TEST_EXCEPTION=1') } else { @() }
    Invoke-Checked $clang ($commonFlags + $source.Flags + $testFlags + @('-c', $sourcePath, '-o', $object))
    $objects += $object
}

$kernel = Join-Path $build 'kernel.elf'
Invoke-Checked $lld (@('-nostdlib', '-static', '-T', (Join-Path $repo 'linker.ld'), '-z', 'max-page-size=0x1000', '-o', $kernel) + $objects)
Write-Host "Built kernel: $kernel"

if ($BuildOnly) { exit 0 }

$xorriso = Join-Path $msysBin 'xorriso.exe'
$bash = Join-Path $msysBin 'bash.exe'
$limineExe = Join-Path $limineExtract 'limine-binary\limine-tool-windows-x86\limine.exe'
Require-File $xorriso 'xorriso'
Require-File $bash 'MSYS2 bash'

if (-not (Test-Path -LiteralPath $limineExe)) {
    if (-not (Test-Path -LiteralPath $limineArchive)) {
        $uri = "https://github.com/Limine-Bootloader/Limine/releases/download/v$limineVersion/limine-binary.zip"
        Write-Host "Downloading official Limine $limineVersion binary release..."
        Invoke-WebRequest -Uri $uri -OutFile $limineArchive
    }
    if (Test-Path -LiteralPath $limineExtract) { Remove-Item -LiteralPath $limineExtract -Recurse -Force }
    Expand-Archive -LiteralPath $limineArchive -DestinationPath $limineExtract -Force
}
Require-File $limineExe 'Limine BIOS install utility'

if (Test-Path -LiteralPath $isoRoot) { Remove-Item -LiteralPath $isoRoot -Recurse -Force }
$null = New-Item -ItemType Directory -Force -Path (Join-Path $isoRoot 'boot'), (Join-Path $isoRoot 'EFI\BOOT')
Copy-Item -LiteralPath $kernel -Destination (Join-Path $isoRoot 'boot\kernel.elf')
Copy-Item -LiteralPath (Join-Path $repo 'boot\limine.conf') -Destination (Join-Path $isoRoot 'limine.conf')
$limineDir = Join-Path $limineExtract 'limine-binary'
foreach ($asset in @('limine-bios.sys', 'limine-bios-cd.bin', 'limine-uefi-cd.bin', 'BOOTX64.EFI')) {
    Require-File (Join-Path $limineDir $asset) "Limine $asset"
}
Copy-Item -LiteralPath (Join-Path $limineDir 'limine-bios.sys') -Destination $isoRoot
Copy-Item -LiteralPath (Join-Path $limineDir 'limine-bios-cd.bin') -Destination $isoRoot
Copy-Item -LiteralPath (Join-Path $limineDir 'limine-uefi-cd.bin') -Destination $isoRoot
Copy-Item -LiteralPath (Join-Path $limineDir 'BOOTX64.EFI') -Destination (Join-Path $isoRoot 'EFI\BOOT\BOOTX64.EFI')

# xorriso is a native MSYS2 program, so pass it MSYS-style paths via a small script.
$rootMsys = & $bash -lc "cygpath -u '$isoRoot'"
$isoPath = Join-Path $build 'ouros-x86_64.iso'
$isoMsys = & $bash -lc "cygpath -u '$isoPath'"
$xorrisoMsys = & $bash -lc "cygpath -u '$xorriso'"
$packageScript = Join-Path $PSScriptRoot 'package-iso.sh'
$packageMsys = & $bash -lc "cygpath -u '$packageScript'"
Invoke-Checked $bash @('-lc', "exec '$packageMsys' '$rootMsys' '$isoMsys' '$xorrisoMsys'")
Invoke-Checked $limineExe @('bios-install', $isoPath)

$isoInfo = Get-Item -LiteralPath $isoPath
Write-Host ("ISO ready: {0} ({1:N0} bytes)" -f $isoInfo.FullName, $isoInfo.Length)
Write-Host "Boot with: powershell -ExecutionPolicy Bypass -File scripts/run-qemu.ps1"
