# OurOS kernel — x86-64

Kernel freestanding x86-64 en C17, démarré par Limine. OurOS est un vrai noyau utilisable avec :
- **Mémoire virtuelle** (VMM activé, bascule CR3)
- **Multitâche** (ordonnanceur round-robin, jusqu'à 8 tâches)
- **Interface graphique** (framebuffer, police 8x8, barre de titre)
- **Shell interactif** (commandes help, ls, clear, reboot)
- **Disque ATA + système de fichiers FAT** (lecture de fichiers depuis le disque)
- **Clavier PS/2**, timer PIT, appels système (int 0x80)

Le dépôt contient les sources et scripts. Les fichiers compilés, l'ISO et les journaux QEMU vont dans `work/kernel-build/` ; la distribution binaire de Limine est téléchargée dans `work/cache/` au premier build d'ISO. La version Limine est fixée dans `scripts/build.ps1` et l'en-tête du protocole est conservé dans `vendor/limine/` avec sa licence.

## Outils natifs Windows installés

Cette configuration utilise Windows directement (pas WSL) :

- LLVM pour `clang` et `ld.lld` ;
- QEMU pour `qemu-system-x86_64` ;
- MSYS2 avec `make` et `xorriso` pour assembler l'ISO.

Les chemins d'installation attendus sont ceux de winget : `C:\Program Files\LLVM`, `C:\Program Files\qemu` et `C:\msys64`. Installation reproductible sur une autre machine :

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
.\scripts\run-qemu.ps1           # session interactive, fenêtre graphique QEMU + shell
```

Ou avec GNU Make : `make build`, `make iso`, `make smoke`, `make run`, `make clean`.

La configuration Limine fournit les entrées UEFI et BIOS. Le test fumée démarre QEMU avec le BIOS standard, une machine q35 et 256 MiB de mémoire ; il attend le message de fin d'initialisation, échoue en cas de panic et arrête QEMU après le délai.

## Modules présents

| Module | Fichier | Rôle |
|--------|---------|------|
| Entrée ELF | `src/arch/x86_64/entry.S` | Alignement de pile avant l'appel C |
| Primitives CPU | `src/arch/x86_64/cpu.h` | CLI, HLT, E/S port (in8/in16/out8/out16) |
| Exceptions CPU | `src/arch/x86_64/exceptions.*` | IDT vecteurs 0-31, fautes affichées et arrêt |
| Interruptions IRQ | `src/arch/x86_64/isr.*` | IDT étendue 256 entrées, IRQ 32-47, syscall int 0x80 |
| Stubs assembleur | `src/arch/x86_64/isr_asm.S` | Sauvegarde registres, appel handler C, iretq |
| PIC 8259 | `src/arch/x86_64/pic.*` | Remappage IRQ 32-47, EOI, masque/démasque |
| Timer PIT | `src/arch/x86_64/pit.*` | 100 Hz, déclenche l'ordonnanceur |
| Clavier PS/2 | `src/arch/x86_64/keyboard.*` | IRQ 1, buffer de scancodes |
| Disque ATA | `src/arch/x86_64/ata.*` | Lecture secteurs LBA28 |
| Contexte tâche | `src/arch/x86_64/context.S` | Switch assembleur (r12-r15, rbx, rbp, rsp) |
| UART COM1 | `src/kernel/serial.*` | 16550, 115200 baud, logs niveaux, décimal/hexadécimal |
| Panic | `src/kernel/panic.*` | Arrêt sur erreur critique, diagnostic exceptions |
| Tâches | `src/kernel/task.*` | 8 tâches max, piles isolées, création/switch |
| Ordonnanceur | `src/kernel/scheduler.*` | Round-robin appelé par le timer PIT |
| Shell | `src/kernel/shell.*` | Shell interactif : help, ls, clear, reboot |
| Vidéo framebuffer | `src/drivers/video.*` | Pixels, rectangles, texte 8x8, barre de titre, clear |
| FAT | `src/fs/fat.*` | Système de fichiers FAT12/16/32 |
| Memory map | `src/mm/memory_map.*` | Validation Limine, chevauchements, statistiques |
| PMM bitmap | `src/mm/page_allocator.*` | Alloc/libre pages 4 KiB, épuisement, HHDM |
| Tests PMM | `src/mm/page_allocator_test.*` | Plage bitmap, double free, exhaustion |
| VMM | `src/mm/vmm.c` | Mémoire virtuelle 4 niveaux, CR3 activé |
| Kernel principal | `src/kernel/kernel.c` | Requêtes Limine, init, boucle principale, shell |

Le linker place les requêtes Limine, le code RX, les constantes R et les données/BSS RW dans des segments ELF distincts alignés sur des pages. L'adresse haute moitié `0xffffffff80000000` correspond au modèle de noyau x86-64. Le PMM ne publie comme allocatables que les pages entièrement incluses dans une plage `LIMINE_MEMMAP_USABLE`.

## État du PMM

La note [INFO.md](INFO.md) donne les structures, invariants, limites et résultats mesurés. Résumé : le bitmap est lui-même placé dans une plage usable, exclu des allocations, et contrôlé contre l'intervalle physique du kernel et les plages Limine réservées. Le smoke QEMU alloue toutes les pages disponibles de sa machine de test pour vérifier l'erreur d'épuisement, puis les libère.

## État du VMM

Le VMM est **activé** : bascule CR3 sur la racine de tables de pages possédée par OurOS. Le prototype construit une hiérarchie de tables entièrement possédée, puis vérifie qu'elle conserve les mappings du kernel, de la pile, des données Limine, du HHDM et des tables IDT/GDT.

## État du multitâche

L'ordonnanceur round-robin change de tâche à chaque tick du timer PIT (100 Hz). Jusqu'à 8 tâches peuvent coexister avec des piles isolées de 16 KiB chacune. Le contexte CPU est sauvegardé/restauré en assembleur x86-64.

## État du graphisme

Le pilote framebuffer utilise la réponse Limine pour dessiner : pixels, rectangles, texte avec police 8x8 intégrée, et barre de titre. QEMU est lancé avec `-vga std` pour afficher une fenêtre graphique.

## État du shell

Un shell interactif s'affiche à l'écran graphique avec les commandes :
- `help` — affiche l'aide
- `ls` — liste les fichiers du disque FAT
- `clear` — efface l'écran
- `reboot` — redémarre le système (via contrôleur clavier)

## État du disque et des fichiers

- Pilote ATA LBA28 pour lire le disque primaire
- Système de fichiers FAT12/16/32 pour parcourir et charger des fichiers

## Limites du jalon

Ce n'est pas encore un système complet pour un usage quotidien : pas de mode utilisateur, de SMP, de gestionnaire de fenêtres, de pilotes disque en écriture, de système de fichiers avec création de fichiers, ni d'applications utilisateur. Le PMM est mono-cœur, non verrouillé, ne met pas à zéro les pages et dépend du HHDM fourni par Limine. Les smoke tests valident uniquement QEMU BIOS x86-64/q35 à 256 Mio et 512 Mio ; UEFI et matériel réel n'ont pas été testés.

## Licence

OurOS est distribué sous la **GNU General Public License version 2.0**, avec l'identifiant SPDX **`GPL-2.0-only`** (même choix que KolibriOS, sans clause « ou ultérieure »).

- Texte complet de la licence : [LICENSE](LICENSE).
- Les sources (`src/`, `scripts/`, `linker.ld`, `Makefile`, `boot/limine.conf`) portent l'en-tête `SPDX-License-Identifier: GPL-2.0-only`.
- Toute distribution, binaire ou source, doit inclure la licence, conserver les notices de copyright, fournir le code source correspondant et ne pas ajouter de restriction supplémentaire.
- `vendor/limine/` est un composant tiers distribué sous sa licence permissive d'origine : il n'est pas relicencié par la GPL-2.0 d'OurOS et son fichier `vendor/limine/LICENSE` doit être conservé.
- Texte de référence publié par la FSF : <https://www.gnu.org/licenses/old-licenses/gpl-2.0.html>.
