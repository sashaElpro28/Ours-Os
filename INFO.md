# OurOS — état sauvegardable

Mise à jour : 11 décembre 2026. Les résultats décrivent les tests réellement exécutés sur cette version, pas une promesse de compatibilité matérielle générale.

## Fait et testé

- Kernel C17 freestanding x86-64, entrée assembleur avec alignement de pile, Limine 12.11.3.
- Segments ELF séparés : requêtes Limine en lecture seule, code RX, constantes R, données/BSS RW, pages alignées.
- UART COM1 à 115200 8N1, logs INFO/DEBUG/WARN/ERROR et sorties décimale/hexadécimale.
- IDT installée pour les vecteurs CPU 0–31. L’instruction `ud2` a été injectée dans une image de test et QEMU a rapporté `invalid opcode`, vecteur `0x06`, puis s’est arrêté.
- Memory map Limine validée : pointeurs, tailles, débordements, plages non vides et absence de chevauchements.
- Tests synthétiques de validation memory map : réponses/entrées nulles, map vide, trop d'entrées, longueur nulle, overflow, aucune page complète et chevauchement.
- Statistiques de mémoire utilisable et adresse physique maximale affichées sur série.
- PMM bitmap pour des pages 4 KiB ; ne choisit ses métadonnées que dans une plage entièrement `USABLE`, valide qu’elle ne croise aucune plage réservée, et exclut le kernel via l’intervalle physique fourni par Limine.
- Allocation/libération unitaire et contiguë, alignement, refus de page zéro, de régions non utilisables, d’un double free et de pages du bitmap.
- Conversion physique vers HHDM disponible pour préparer le futur VMM.
- À 256 MiB, le test d’exhaustion alloue toutes les pages libres, confirme l’échec propre d’une allocation supplémentaire, puis libère tout et vérifie le compteur initial. Sur les VM ayant plus de 65 536 pages libres, il ne teste qu’une demande supérieure au disponible.
- Teste également qu’une libération multi-pages partiellement invalide ne modifie aucun des autres bits de la plage.
- Prototype VMM : lit CR3, vérifie le mode quatre niveaux et la largeur d'adresse physique CPUID, copie récursivement la hiérarchie active dans des pages de tables allouées par OurOS, puis teste traduction des mappings kernel/Limine/pile/HHDM/IDT/GDT et map/unmap dans la racine indépendante.
- La racine et toutes les tables intermédiaires sont suivies dans la liste de propriété et vérifiées comme occupées dans le PMM; les pages de données feuille gardent leur propriétaire d'origine. Une page utilisée comme table est refusée comme cible de mapping feuille. Le test modifie l'arbre indépendant et vérifie que la table active reste inchangée.
- Après nettoyage, l'arbre complet est comparé récursivement à celui de Limine (adresses physiques et permissions, bits accessed/dirty ignorés), CR3 est relu pour confirmer qu'il n'a pas changé, et `invlpg` est exercé sur une adresse active et une adresse absente. Ces contrôles forment les préconditions d'une future bascule CR3, qui n'est toujours pas effectuée.
- La nouvelle racine est conservée inactive après le test : aucun chargement CR3, aucun changement des mappings actifs Limine/kernel/HHDM. Les allocations temporaires sont rendues et les statistiques PMM vérifiées. Les deux smoke tests QEMU 256 Mio et 512 Mio passent; la racine suit 10 pages de tables au démarrage BIOS/q35 observé.

## Vérification bitmap/kernel observée dans QEMU

Les mesures varient avec l'image du kernel. Résultats de l'audit sur QEMU BIOS/q35 : 256 MiB et 512 MiB :

```text
[mem] map entries: 16
[mem] highest physical address: 0x0000010000000000
[mem] highest usable physical address: 0x000000000ff6d000
[mem] fully usable pages: 65012
[mem] allocator free pages: 65010
[mem] page bitmap at physical 0x000000000007a000.. 0x000000000007c000, logical bytes=8174, reserved bytes=8192
[mem] kernel physical range: 0x000000000feb8000-0x000000000ff3e000
[INFO] bitmap verified disjoint from kernel and Limine-reserved regions
[INFO] PMM allocation, contiguous-run, HHDM, reserved-page, and insufficient-memory checks passed
```

Le bitmap est réduit à 8 174 octets logiques (deux pages physiques réservées) sur la VM 256 MiB. À 512 MiB, les observations sont 130 548 pages entièrement utilisables, 130 544 libres avant tests, bitmap à `0x7a000..0x7e000`, 16 366 octets logiques et 16 384 réservés. Sur les deux tailles, le test confirme l'absence de chevauchement bitmap/kernel/régions Limine. L'ancien bitmap de 32 MiB était dimensionné depuis la limite de map réservée à 1 TiB; ce défaut de dimensionnement est corrigé.

## Structures et invariants

- Un bit par PFN jusqu'à la plus haute fin d'une région `USABLE` : `1 = occupée/réservée`, `0 = libre`.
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

## Limites restantes du VMM et du noyau

- PMM mono-cœur et non verrouillé ; pas adapté à SMP ni aux appels concurrents.
- Pages allouées non effacées automatiquement ; pas de compteur par zone, NUMA, buddy allocator, DMA, mémoire haute ou reclamation ACPI.
- La taille du bitmap dépend de l'endpoint `USABLE` le plus élevé, qui peut dépasser largement la quantité de RAM installée dans une carte clairsemée.
- Le PMM ne gère pas encore la concurrence; `pmm_phys_to_hhdm()` n'est pas adapté aux pages réservées des tables actives Limine. Voir [docs/PMM_AUDIT.md](docs/PMM_AUDIT.md) avant de commencer le VMM.
- Le prototype inactif teste des permissions RW/US et NX si le processeur l'a activé. Pas encore de bascule CR3, de changement effectif des mappings utilisés par le kernel, de création de pages huge ni de page faults VMM; `invlpg` est exercé mais il n'existe pas encore de flush lié à un changement d'espace ou de procédure de rollback CR3. Le kernel utilise toujours les mappings/CR3 préparés par Limine.
- L’IDT n’utilise pas d’IST dédiée ; le double fault causé par une pile invalide n’est pas garanti récupérable.
- Tests faits uniquement sous QEMU BIOS/q35. Démarrage UEFI et matériel physique non vérifiés.

## État GitHub

Le Git natif Windows est installé. Le jalon PMM stable est dans `edac675`, son audit séparé dans `8e091f2`, puis le prototype VMM dans les commits suivants de `main` sur [github.com/sashaElpro28/Ours-Os](https://github.com/sashaElpro28/Ours-Os). Les commits VMM restent distincts des commits PMM.
