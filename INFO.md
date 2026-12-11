# OurOS — état sauvegardable

Mise à jour : 11 décembre 2026. C’est la base stable à enregistrer avant le démarrage du VMM. Les résultats décrivent les tests réellement exécutés sur cette version, pas une promesse de compatibilité matérielle générale.

## Fait et testé

- Kernel C17 freestanding x86-64, entrée assembleur avec alignement de pile, Limine 12.11.3.
- Segments ELF séparés : requêtes Limine en lecture seule, code RX, constantes R, données/BSS RW, pages alignées.
- UART COM1 à 115200 8N1, logs INFO/DEBUG/WARN/ERROR et sorties décimale/hexadécimale.
- IDT installée pour les vecteurs CPU 0–31. L’instruction `ud2` a été injectée dans une image de test et QEMU a rapporté `invalid opcode`, vecteur `0x06`, puis s’est arrêté.
- Memory map Limine validée : pointeurs, tailles, débordements, plages non vides et absence de chevauchements.
- Statistiques de mémoire utilisable et adresse physique maximale affichées sur série.
- PMM bitmap pour des pages 4 KiB ; ne choisit ses métadonnées que dans une plage entièrement `USABLE`, valide qu’elle ne croise aucune plage réservée, et exclut le kernel via l’intervalle physique fourni par Limine.
- Allocation/libération unitaire et contiguë, alignement, refus de page zéro, de régions non utilisables, d’un double free et de pages du bitmap.
- Conversion physique vers HHDM disponible pour préparer le futur VMM.
- Le test d’exhaustion alloue toutes les pages libres de la VM, confirme l’échec propre d’une allocation supplémentaire sans modifier sa sortie, puis libère toutes les pages et vérifie le retour au compteur initial.

## Vérification bitmap/kernel observée dans QEMU

Sur QEMU 11.1.0, firmware BIOS standard, machine q35, 256 MiB :

```text
[mem] map entries: 16
[mem] fully usable pages: 65014
[mem] allocator free pages: 56822
[mem] page bitmap at physical 0x0000000000100000.. 0x0000000002100000
[mem] logical bytes=33554432, reserved bytes=33554432
[mem] kernel physical range: 0x000000000feb9000-0x000000000ff3f000
[INFO] bitmap verified disjoint from kernel and Limine-reserved regions
[INFO] PMM allocation, contiguous-run, HHDM, reserved-page, and exhaustion tests passed
```

Les intervalles sont demi-ouverts : bitmap `[0x00100000, 0x02100000)`, kernel `[0x0feb9000, 0x0ff3f000)`. Ils ne se chevauchent pas. Le bitmap utilise 8 192 pages physiques, toutes marquées occupées et toutes vérifiées par le test PMM.

## Structures et invariants

- Une bit par page physique adressable jusqu’à la plus haute fin de région donnée par Limine : `1 = occupée/réservée`, `0 = libre`.
- La mémoire absente, réservée, firmware, kernel/modules, framebuffer et toute autre catégorie non `LIMINE_MEMMAP_USABLE` restent indisponibles.
- Seules les pages complètes contenues dans une région usable sont candidates ; les morceaux partiels aux frontières restent réservés.
- La zone de bitmap est trouvée avant de libérer les plages utilisables, puis toutes ses pages et la page physique zéro sont remises à l’état réservé.
- Les opérations multi-pages vérifient toute la plage avant de modifier le bitmap ; échec signifie aucun changement.
- L’API fournit `managed_pages` (indices jusqu’au plus haut PFN), `usable_pages`, `free_pages`, adresse/taille du bitmap, plage physique du kernel et offset HHDM.

## Reproduire le test

Depuis PowerShell à la racine :

```powershell
.\scripts\build.ps1 -BuildOnly
.\scripts\smoke-qemu.ps1
.\scripts\smoke-qemu.ps1 -ExpectException
```

Ou `make smoke` depuis MSYS2. L’image de test utilise 256 MiB et une limite de 10 secondes. Le dernier smoke PMM a été compilé et a passé sur QEMU ; l’ISO de sortie était d’environ 4,42 MB.

## Limites restantes avant le VMM

- PMM mono-cœur et non verrouillé ; pas adapté à SMP ni aux appels concurrents.
- Pages allouées non effacées automatiquement ; pas de compteur par zone, NUMA, buddy allocator, DMA, mémoire haute ou reclamation ACPI.
- La taille du bitmap dépend de l’adresse physique maximale, qui peut dépasser largement la quantité de RAM utilisable.
- Le VMM n’a pas encore ses propres tables de pages et ne fait pas encore map/unmap ni permissions. Le kernel utilise toujours les mappings/CR3 préparés par Limine.
- L’IDT n’utilise pas d’IST dédiée ; le double fault causé par une pile invalide n’est pas garanti récupérable.
- Tests faits uniquement sous QEMU BIOS/q35. Démarrage UEFI et matériel physique non vérifiés.

## État GitHub

Le Git natif Windows est installé. Ce dossier a été initialisé comme dépôt local sur `main` et la base stable est commitée (`59b154a`). Aucun remote GitHub n’est configuré ; il faut l’URL ou `owner/repo` du dépôt cible pour effectuer le push. La VMM n’a pas commencé : elle attend la sauvegarde distante demandée.
