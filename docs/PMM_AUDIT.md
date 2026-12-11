# Audit technique du PMM OurOS

Date : 11 décembre 2026. Portée : memory map Limine, bitmap PMM et tests actuels. Aucun VMM n'est implémenté par cet audit.

## Résumé

Le PMM est cohérent pour un démarrage mono-cœur sous QEMU : il ne libère que les pages complètes `LIMINE_MEMMAP_USABLE`, garde le bitmap et les plages non utilisables occupés, contrôle les additions avant de construire ses bornes et met à jour les compteurs lors des opérations testées. La dimension du bitmap a été corrigée : elle est désormais basée sur la fin la plus haute d'une plage utilisable, plutôt que sur l'adresse maximale incluant des trous MMIO réservés. Le bitmap reste dense, donc son coût dépend de l'adresse PFN la plus haute, pas de la quantité totale de RAM.

Les tests exécutés et les limites sont décrits sans étendre les résultats au matériel réel. Le VMM n'est pas commencé.

## Constats classés par gravité

### Élevée — HHDM PMM limité aux pages utilisables

`pmm_phys_to_hhdm()` refuse toute adresse dont la page n'est pas déclarée `USABLE`. C'est adapté aux pages que le PMM alloue, mais un futur VMM doit pouvoir lire les tables actives de Limine/CR3, qui peuvent se trouver dans des pages réservées ou récupérables par le bootloader. Ne pas réutiliser cette fonction pour parcourir CR3. Ajouter une conversion distincte, bornée par les garanties HHDM et les plages physiques réellement mappées, et réserver la propriété des pages de tables avant récupération.

### Élevée — Concurrence et SMP absents

Les bits, `free_pages` et `next_hint` sont modifiés sans verrou. C'est correct pour le chemin de boot séquentiel testé, mais pas pour appels concurrents, interruptions réentrantes ou SMP. Le VMM ne doit pas introduire ces contextes avant un verrouillage adapté.

### Moyenne — Bitmap dense et dimensionné par adresse

Représentation : un bit par PFN, index `p`, octet `p >> 3`, masque `1 << (p & 7)`. Bit 1 = occupé/réservé, bit 0 = libre. Adresse physique = `p * 4096`. Nombre d'indices `ceil(max_usable_physical_address / 4096)`, taille logique `ceil(page_count / 8)`, réservation arrondie au multiple supérieur de 4096. Le précédent calcul à partir de la fin de toute la map dimensionnait le bitmap sur une plage réservée jusqu'à 1 TiB : 32 MiB. Le calcul actuel prend seulement le plus haut endpoint `USABLE`; pour QEMU 256 MiB l'observation est 8 174 octets logiques, 8 192 octets réservés. Une carte très clairsemée avec de la RAM à PFN élevé garde néanmoins un bitmap potentiellement disproportionné. Évolution possible : bitmap par plage utilisable ou métadonnées par segments, après mesure.

### Moyenne — Recherche de runs potentiellement coûteuse

L'allocation contiguë parcourt les PFN jusqu'à trouver le run; le fallback rescane depuis PFN 1 afin de ne pas manquer un run qui croise `next_hint`. La correction évite un faux OOM mais un grand espace physique clairsemé peut coûter cher. Aucun alignement de run supérieur à 4 KiB, aucune contrainte DMA/zone ni limite de frontière n'est fourni. Ajouter ces politiques au besoin, sans changer l'API avant de définir les consommateurs.

### Moyenne — API HHDM et état d'occupation à clarifier

`phys_page_is_used()` signifie en réalité « bitmap marqué occupé », ce qui inclut réservations et allocations sans distinguer leur propriétaire. Pour le diagnostic futur, préférer `phys_page_is_occupied()` ou une API d'état explicite. `pmm_phys_to_hhdm()` garantit seulement une page usable et l'absence de débordement de l'addition/du pointeur; l'hypothèse que Limine a effectivement mappé toute adresse usable dans le HHDM dépend du contrat d'initialisation Limine.

### Faible — Mémoire allouée non initialisée

Les pages ne sont pas mises à zéro. Le VMM devra initialiser les tables de pages à zéro avant leur publication matérielle; toute mémoire exposée à un contexte moins privilégié devra être effacée.

### Faible — Validation O(n²) de la map

La validation paire-à-paire détecte les recouvrements et la limite à 8192 entrées borne le coût, mais l'algorithme est quadratique. Cela reste acceptable pour la map QEMU testée (16 entrées); un tri ou une validation linéaire après tri sera préférable si les maps réelles sont grandes.

## Détails de correction et invariants PMM

- Chaque plage doit avoir une longueur non nulle et `base + length` sans overflow; les entrées ne doivent pas se chevaucher.
- Aux frontières : première page candidate `ceil(base/4096)`, limite exclusive `floor(end/4096)`. Les fragments de pages aux bords ne sont jamais libérés.
- Les bits commencent tous à 1; seuls les PFN entièrement couverts par une entrée `USABLE` sont nettoyés. PFN 0 reste occupé.
- Le bitmap est choisi dans une entrée usable, avec vérification d'absence de recouvrement avec le kernel et les entrées réservées; ses pages sont réoccupées dans le bitmap avant l'activation du PMM.
- Les additions de plages, le nombre de pages, le calcul des octets et l'offset HHDM sont vérifiés avant utilisation. Les plages de libération valident toutes les pages avant de modifier le moindre bit.
- Les doubles libérations, les adresses mal alignées, hors plage, non usable et bitmap sont refusées. L'échec d'allocation garde la sortie du client et le compteur intacts.
- `usable_pages` compte les pages complètes des plages usable; `free_pages` exclut PFN 0, les métadonnées et allocations courantes. Les tests comparent les deltas et le retour à l'état initial.

## Tests ajoutés et résultats exigés

- Tests synthétiques de memory map : réponses nulles, liste vide/nulle, entrée nulle, dépassement du nombre maximal, taille nulle, overflow base+taille, absence de page complète, recouvrement; ils vérifient que l'échec ne modifie pas le résumé.
- Test de libération atomique : une plage de quatre pages dont une page a déjà été libérée est refusée sans libérer les trois autres; les pages restantes sont ensuite rendues.
- Tests PMM conservés : plusieurs allocations distinctes, alignement, conversion HHDM, run contigu, plage mal alignée/à taille nulle, double free, réservation des pages, demande impossible et statistiques.
- À 256 MiB, le test alloue réellement toutes les pages libres, vérifie `free_pages == 0`, vérifie l'échec de l'allocation suivante, puis restitue tout et retrouve le compteur initial.
- Au-dessus de 65 536 pages libres, le test reste borné et vérifie une demande supérieure au disponible avec compteurs et sortie inchangés; il ne prétend pas faire une exhaustion réelle.
- Validation finale : `scripts/build.ps1 -BuildOnly`, puis smoke QEMU BIOS/q35 256 MiB et 512 MiB. Ces résultats ne prouvent pas le démarrage UEFI ni le matériel physique.

## Architecture proposée pour le futur VMM x86-64 à quatre niveaux

1. `paging_defs.h`: format PML4/PDPT/PD/PT, bits présents, RW, US, PWT/PCD, PS, global, NX, adresse physique et règles canonical; types `uint64_t` et masques documentés.
2. `vmm_bootstrap.c`: vérifier CR4.LA57 désactivé (4 niveaux), lire CR3, valider le HHDM et construire un accès contrôlé aux tables Limine; préserver les mappings indispensables avant changement de CR3.
3. `page_table.c`: primitives internes de marche à quatre niveaux et allocation/zéro des tables via PMM; aucune entrée publiée avant initialisation complète.
4. `vmm_map/unmap.c`: map/unmap de pages 4 KiB, création des niveaux manquants, refus des mappings non canoniques, conflits et permissions invalides; propagation explicite RW/US/NX aux niveaux pertinents.
5. `tlb.c`: invalidation `invlpg` en mono-cœur initial, abstraction pour shootdown SMP ultérieur; changement CR3 contrôlé.
6. `vmm_space.c`: espace noyau initial, puis espaces d'adressage avec racine PML4, plages/propriété et destruction sûre.
7. Tests séparés : traduction virtuelle/physique, limites canoniques, frontières 4 KiB/2 MiB/1 GiB, permissions, remap, unmap, rollback OOM, propagation NX/US/RW et invalidation TLB. Exécuter d'abord sur tables de test accessibles HHDM, puis bascule CR3 QEMU.

## Invariants requis du VMM

- Adresses virtuelles x86-64 canoniques selon la largeur réellement supportée; mode 4 niveaux vérifié et LA57 inactif.
- Masques d'adresses physiques conformes à MAXPHYADDR; aucun bit de contrôle ne doit être confondu avec l'adresse.
- Toutes les tables sont alignées sur 4 KiB, dans une mémoire physique possédée/réservée, accessibles par un mapping valide et initialisées à zéro avant publication.
- Un mapping feuille référence une page dont le propriétaire et la durée de vie sont définis; unmap invalide le TLB avant réutilisation de la page.
- Les permissions effectives tiennent compte de chaque niveau; les pages noyau ne deviennent pas user-accessible par accident; NX appliqué selon EFER.NXE.
- Les tailles et bornes sont validées sans overflow; échec d'une opération multi-page est atomique ou documente explicitement son rollback.
- Un mapping existant ne peut être remplacé silencieusement; les pages huge sont traitées explicitement et ne sont pas traversées comme des tables.
- CR3 actif, HHDM, image kernel, pile, IDT et régions Limine nécessaires restent mappés durant bootstrap.
- Le verrouillage des tables et TLB shootdown seront requis avant SMP; aucun retour PMM tant qu'un mapping/cache TLB peut encore référencer la page.

