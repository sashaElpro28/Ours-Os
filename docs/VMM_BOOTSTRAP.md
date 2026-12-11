# VMM — étape de préparation

Cette étape ajoute un prototype C17 freestanding de tables x86-64 à quatre niveaux. Elle construit une hiérarchie indépendante entièrement possédée par OurOS, mais ne remplace pas l'espace de tables actif.

## Fonctionnement présent

- `vmm_prepare()` vérifie paging actif, PAE, absence de LA57 et absence de PCIDE, et détecte MAXPHYADDR via CPUID; lit CR3 et accède à la page racine Limine via HHDM.
- La conversion de table respecte les types mappés par le protocole Limine base revision 3 : usable, bootloader reclaimable, executable/modules et framebuffer.
- Alloue une nouvelle racine via PMM, parcourt les quatre niveaux du CR3 actif, alloue/copie chaque page de table et réécrit les liens vers les copies. Les feuilles 4 KiB et les mappings huge hérités sont copiés tels quels : leurs pages cibles conservent leur propriétaire initial.
- La racine et toutes les pages de tables possédées par OurOS sont suivies dans une liste fixe de 4096 entrées. Les cycles de tables sont rejetés, les erreurs libèrent les sous-arbres déjà créés, et les pages allouées doivent être adressables selon MAXPHYADDR.
- Avant les opérations de test, parcourt la hiérarchie créée et vérifie que la racine et chaque table intermédiaire atteignable figurent dans la liste de propriété et restent occupées dans le PMM.
- Le kernel, l'adresse de pile, la structure Limine, une adresse bitmap HHDM et les plages IDTR/GDTR sont comparés entre la table active et la nouvelle racine. Les tests échouent si un de ces mappings n'est pas conservé.
- Le test sélectionne un slot PML4 supérieur vide et construit ses propres niveaux manquants à partir de pages PMM nettoyées.
- Le test ajoute puis retire un mapping dans le même slot PML4 que le kernel; il vérifie que le CR3 actif n'a pas changé. Cela valide une séparation réelle des pages de tables sur le chemin testé.
- Après le nettoyage, l'arbre possédé est comparé récursivement à l'arbre actif : mêmes mappings et permissions aux feuilles, adresses physiques des données identiques, bits accessed/dirty ignorés. CR3 est relu et doit toujours pointer vers la racine Limine. La primitive `invlpg` est exercée sur une adresse active et une adresse absente.
- Une porte de préparation `cr3_switch_readiness()` vérifie en plus que les interruptions sont masquées (`IF = 0`), que paging et PAE sont actifs, que LA57 et PCIDE sont désactivés et que CR3 pointe toujours sur la racine Limine. Ces contrôles constituent les préconditions d'une future bascule; la bascule elle-même n'est pas effectuée.
- Map accepte les indicateurs lecture/écriture, user/supervisor et exécutable/NX, mais refuse une page de table possédée comme cible feuille. Le test vérifie RW+US+NX et read-only+US+exécutable dans le clone inactif. Les mappings hérités en pages de 2 Mio/1 Gio sont parcourus pour traduction; leur création n'est pas implémentée.
- Vérifie une traduction d'offset, rejette une seconde insertion, rejette une adresse absente, supprime la feuille, vérifie qu'elle ne traduit plus et libère les pages temporaires. La hiérarchie complète reste allouée après le test.
- Les pages de tables sont suivies dans une table statique de capacité limitée (4096 pages). La capacité/gestionnaire d'espaces sera revue avant des mappings réels.

## Limite de sûreté délibérée

Le nouveau PML4 n'est jamais chargé dans CR3. Il est donc possible de tester la structure et la marche logicielle sans risquer de perdre la pile, l'IDT, le code kernel, les données Limine ou le HHDM. Ce test n'établit pas que le changement CR3 fonctionne. Toutes les pages de tables de la nouvelle hiérarchie appartiennent à OurOS; les pages référencées par les entrées feuille (kernel, RAM, framebuffer, etc.) gardent leur propriété d'origine. Le test conserve le nouvel arbre inactif en mémoire après avoir rendu uniquement ses allocations temporaires.

## Bascule CR3 : refusée à cette étape

Une bascule réversible a été étudiée puis **refusée**. L'audit [CR3_SWITCH.md](CR3_SWITCH.md) conclut qu'une faute survenant pendant la fenêtre de transition ne peut pas être récupérée de façon fiable : l'IDT n'a pas d'IST dédiée, le double fault utiliserait la même pile, une seconde exception peut provoquer un triple fault, et un booléen d'état ne garantit rien. La racine possédée reste donc inactive. La bascule ne sera retentée qu'après ajout d'une TSS avec IST, d'une pile de secours, d'un chemin de diagnostic testé par injection de faute et d'une procédure de reprise ou d'arrêt explicite.

Les entrées nouvelles peuvent tester les bits RW, US et NX (si NX est exposé par CPUID et EFER.NXE est actif); ces droits sont examinés dans le walker logiciel tant que la racine est inactive. La limite de 4096 pages de tables est volontaire et peut faire échouer proprement un clone très fragmenté. La création de mappings huge, espaces multiples, API publique stabilisée, verrou SMP, page fault VMM, flush TLB lié à un changement d'espace et procédure de rollback CR3 restent à faire. Avant la bascule CR3, il faut encore auditer les autres configurations Limine, définir la stratégie de rollback, tester les effets matériels des permissions et vérifier les mappings IDT/TSS/interruptions avec des tests dédiés. L'audit détaillé et les conditions de réactivation sont dans [CR3_SWITCH.md](CR3_SWITCH.md).

## Vérification

Après compilation, les deux non-régressions sont :

```powershell
.\scripts\smoke-qemu.ps1
.\scripts\smoke-qemu.ps1 -MemoryMiB 512
```

Elles ont toutes deux observé le marqueur de succès du prototype VMM et le retour à la boucle idle. Le premier profil conserve le test d'exhaustion PMM réelle; le second teste le rejet de demande impossible bornée.

