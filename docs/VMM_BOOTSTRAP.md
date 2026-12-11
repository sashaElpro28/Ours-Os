# VMM — étape de préparation

Cette étape ajoute un prototype C17 freestanding de tables x86-64 à quatre niveaux. Elle ne remplace pas l'espace de tables actif.

## Fonctionnement présent

- `vmm_prepare()` vérifie paging actif, PAE, absence de LA57, et détecte MAXPHYADDR via CPUID; lit CR3 et accède à la page racine Limine via HHDM.
- La conversion de table respecte les types mappés par le protocole Limine base revision 3 : usable, bootloader reclaimable, executable/modules et framebuffer.
- Alloue une nouvelle page racine via PMM et copie les 512 entrées du PML4 actif. Les sous-arbres existants sont partagés en lecture seule par ce prototype.
- Le kernel, l'adresse de pile, la structure Limine et une adresse bitmap HHDM sont comparés entre la table active et le clone. Les tests échouent si un de ces mappings n'est pas conservé.
- Le test sélectionne un slot PML4 supérieur vide et construit ses propres niveaux manquants à partir de pages PMM nettoyées.
- Toute insertion/suppression sous un slot hérité Limine est rejetée. Les niveaux présents sous un slot nouvellement créé doivent eux-mêmes appartenir au VMM avant d'être modifiés.
- Map accepte les indicateurs lecture/écriture, user/supervisor et exécutable/NX. Le test vérifie RW+US+NX et read-only+US+exécutable dans le clone inactif. Les mappings hérités en pages de 2 Mio/1 Gio sont parcourus pour traduction; leur création n'est pas implémentée.
- Vérifie une traduction d'offset, rejette une seconde insertion, rejette une adresse absente, supprime la feuille, vérifie qu'elle ne traduit plus et libère les tables créées ainsi que la racine et page de test.
- Les pages nouvellement créées sont suivies dans une table statique de capacité limitée (512 pages). La capacité/gestionnaire d'espaces sera revue avant des mappings réels.

## Limite de sûreté délibérée

Le nouveau PML4 n'est jamais chargé dans CR3. Il est donc possible de tester la structure et la marche logicielle sans risquer de perdre la pile, l'IDT, le code kernel, les données Limine ou le HHDM. Ce test n'établit pas que le changement CR3 fonctionne. Les mappings hérités dans le clone pointent vers des sous-arbres actifs partagés : ils ne sont ni modifiables ni libérables par le prototype. Seul le slot vide créé par le test et ses tables sont détenus par le prototype.

Les entrées nouvelles peuvent tester les bits RW, US et NX (si NX est exposé par CPUID et EFER.NXE est actif); ces droits sont examinés dans le walker logiciel tant que le clone est inactif. La création de pages huge, espaces multiples, API publique stabilisée, verrou SMP, page fault VMM et invalidation TLB restent à faire. La prochaine étape doit construire une racine possédée entièrement par le kernel avec une copie définie des mappings indispensables avant d'envisager la bascule CR3.

## Vérification

Après compilation, les deux non-régressions sont :

```powershell
.\scripts\smoke-qemu.ps1
.\scripts\smoke-qemu.ps1 -MemoryMiB 512
```

Elles ont toutes deux observé le marqueur de succès du prototype VMM et le retour à la boucle idle. Le premier profil conserve le test d'exhaustion PMM réelle; le second teste le rejet de demande impossible bornée.

