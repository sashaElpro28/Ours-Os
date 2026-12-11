#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
iso_root=$1
iso_file=$2
xorriso_bin=$3
"$xorriso_bin" -as mkisofs \
  -R -r -J -joliet-long -V OUROS \
  -b limine-bios-cd.bin -no-emul-boot -boot-load-size 4 -boot-info-table \
  --efi-boot limine-uefi-cd.bin -efi-boot-part --efi-boot-image \
  --protective-msdos-label \
  -o "$iso_file" "$iso_root"
