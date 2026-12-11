# SPDX-License-Identifier: GPL-2.0-only

PS := powershell.exe

.PHONY: all build iso run smoke clean

all: iso

build:
	$(PS) -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -BuildOnly

iso:
	$(PS) -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1

run: iso
	$(PS) -NoProfile -ExecutionPolicy Bypass -File scripts/run-qemu.ps1

smoke:
	$(PS) -NoProfile -ExecutionPolicy Bypass -File scripts/smoke-qemu.ps1

clean:
	$(PS) -NoProfile -ExecutionPolicy Bypass -File scripts/clean.ps1
