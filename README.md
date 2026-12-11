# OurOS kernel — x86-64

Kernel freestanding x86-64 en C17, démarré par Limine. Le dépôt contient aussi les exceptions CPU, la détection de la mémoire, le PMM bitmap et ses tests QEMU.

Le dépôt contient les sources et scripts. Les fichiers compilés, l’ISO et les journaux QEMU vont dans `work/kernel-build/` ; la distribution binaire de Limine est téléchargée dans `work/cache/` au premier build d’ISO. La version Limine est fixée dans `scripts/build.ps1` et l’en-tête du protocole est conservé dans `vendor/limine/` avec sa licence.

## Outils natifs Windows installés

Cette configuration utilise Windows directement (pas WSL) :

- LLVM pour `clang` et `ld.lld` ;
- QEMU pour `qemu-system-x86_64` ;
- MSYS2 avec `make` et `xorriso` pour assembler l’ISO.

Les chemins d’installation attendus sont ceux de winget : `C:\Program Files\LLVM`, `C:\Program Files\qemu` et `C:\msys64`. Installation reproductible sur une autre machine :

```powershell
winget install --id LLVM.LLVM --exact
winget install --id SoftwareFreedomConservancy.QEMU --exact
winget install --id MSYS2.MSYS2 --exact
& 'C:\msys64\usr\bin\bash.exe' -lc 'pacman -Sy --noconfirm make xorriso'
```

## Build et démarrage

Depuis PowerShell à la racine du dépôt :

```powershell
.\scripts\build.ps1 -BuildOnly   # kernel.elf seulement
.\scripts\build.ps1             # kernel + ISO hybride Limine
.\scripts\smoke-qemu.ps1         # démarre QEMU, lit COM1 et vérifie les marqueurs
.\scripts\run-qemu.ps1           # session interactive, sortie série dans le terminal
```

Ou avec GNU Make : `make build`, `make iso`, `make smoke`, `make run`, `make clean`.

La configuration Limine fournit les entrées UEFI et BIOS. Le test fumée démarre QEMU avec le BIOS standard, une machine q35 et 256 MiB de mémoire ; il attend le message de fin d’initialisation, échoue en cas de panic et arrête QEMU après le délai.

## Modules présents

- `src/arch/x86_64/entry.S` : entrée ELF et alignement de pile avant l’appel C.
- `src/arch/x86_64/cpu.h` : primitives x86 minimales (CLI, HLT, E/S port).
- `src/arch/x86_64/exceptions.*` : IDT des vecteurs CPU 0–31 ; les fautes affichent leur nom/vecteur et arrêtent le système.
- `src/kernel/serial.*` : UART 16550 COM1, écriture avec attente bornée, niveaux de log, nombres décimaux et hexadécimaux.
- `src/kernel/panic.*` : arrêt sur erreur critique et diagnostic des exceptions.
- `src/mm/memory_map.*` : valide les plages Limine, rejette les plages invalides/chevauchées et calcule les statistiques physiques.
- `src/mm/page_allocator.*` : bitmap, alloc/free de pages simples et de plages contiguës, statistiques et conversion HHDM pour le futur VMM.
- `src/mm/page_allocator_test.*` : tests de plage bitmap, allocs multiples/contiguës, alignement, mémoire réservée, double free, exhaustion et restauration des stats.
- `src/kernel/kernel.c` : requêtes Limine, initialisation, tests de démarrage et boucle `hlt`.

Le linker place les requêtes Limine, le code RX, les constantes R et les données/BSS RW dans des segments ELF distincts alignés sur des pages. L’adresse haute moitié `0xffffffff80000000` correspond au modèle de noyau x86-64. Le PMM ne publie comme allocatables que les pages entièrement incluses dans une plage `LIMINE_MEMMAP_USABLE`.

## État du PMM

La note [INFO.md](INFO.md) donne les structures, invariants, limites et résultats mesurés. Résumé : le bitmap est lui-même placé dans une plage usable, exclu des allocations, et contrôlé contre l’intervalle physique du kernel et les plages Limine réservées. Le smoke QEMU alloue toutes les pages disponibles de sa machine de test pour vérifier l’erreur d’épuisement, puis les libère.

## Limites du jalon

Ce n’est pas encore un système utilisable au quotidien : pas de VMM qui crée/modifie ses propres tables de pages, pas d’ordonnanceur, de mode utilisateur, de SMP ni de pilotes au-delà de l’UART. L’IDT couvre les vecteurs CPU 0–31 sans IST dédiée pour double faute. Le PMM est mono-cœur, non verrouillé, ne met pas à zéro les pages et dépend du HHDM fourni par Limine. Aucun clavier/USB/audio/réseau/stockage/UI n’est implémenté. Le smoke test valide uniquement QEMU BIOS x86-64/q35 avec 256 MiB ; UEFI et matériel réel n’ont pas été testés.
