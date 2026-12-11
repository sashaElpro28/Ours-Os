# OurOS — guide simple pour débuter

Ce document explique le projet avec des mots simples. OurOS est un système d'exploitation expérimental : il démarre dans une machine virtuelle, mais il n'est pas prêt à remplacer Windows, Linux ou macOS.

## C'est quoi un système d'exploitation ?

Quand un ordinateur démarre, un petit programme appelé **bootloader** charge le noyau. Dans OurOS, ce bootloader est Limine. Le **kernel** (ou noyau) est le cœur du système : il contrôle le processeur et la mémoire, puis il pourra plus tard démarrer des programmes et piloter des appareils.

OurOS vise les processeurs x86-64, ceux qu'on trouve dans la plupart des PC. Son noyau est écrit en C17 sans bibliothèque standard : le code s'exécute directement dans la machine et ne peut pas utiliser les fonctions habituelles d'un programme Windows.

## Ce qui existe et a été testé

- Limine démarre le kernel dans QEMU.
- Le kernel affiche des messages sur le port série; c'est une console de diagnostic très simple.
- La table d'exceptions CPU est installée et une erreur fatale arrête proprement le système avec un message.
- Le kernel lit et vérifie la carte mémoire fournie par Limine.
- Le **PMM** (gestionnaire de mémoire physique) réserve des pages de RAM de 4 Kio, peut les donner puis les récupérer, et refuse notamment les doubles libérations.
- Un bitmap suit les pages : chaque petit bit correspond à une page physique. Une page réservée est marquée occupée.
- Le **VMM** (gestionnaire de mémoire virtuelle) a une première racine indépendante : il copie toutes les tables de Limine dans des pages réservées par OurOS, tout en gardant leurs mappings. Il teste les traductions et des mappings temporaires dans cette copie.
- Les tests vérifient que le clone garde les traductions du kernel, de la pile, des données Limine, du HHDM et des tables IDT/GDT. Ils vérifient aussi que chaque page de table est bien possédée par OurOS, qu'une page de table ne peut pas être utilisée comme donnée, que l'arbre complet correspond à celui de Limine après nettoyage, et ils testent les permissions lecture seule, écriture, utilisateur et NX quand le processeur les fournit.
- La nouvelle racine indépendante reste gardée en mémoire après les tests, mais elle reste inactive : OurOS ne remplace pas encore le registre CR3. La primitive d'invalidation TLB `invlpg` est testée. Une bascule réversible a été étudiée puis **refusée** : si une erreur survient pendant le changement, le système ne peut pas garantir qu'il saura la récupérer, car il n'a pas encore de pile de secours dédiée aux fautes graves. Le test vérifie seulement que les conditions préalables sont réunies. Voir [docs/CR3_SWITCH.md](docs/CR3_SWITCH.md).

Les tests QEMU actuellement conservés sont les configurations à **256 Mio** et **512 Mio**. À 256 Mio, le test PMM essaie réellement toutes les pages disponibles. À 512 Mio, il vérifie qu'une demande trop grande échoue sans abîmer les statistiques.

## Quelques mots à connaître

| Mot | Explication simple |
|---|---|
| Page | Petit bloc de mémoire. OurOS utilise des pages de 4 Kio pour l'allocation normale. |
| Adresse physique | Emplacement réel de la mémoire dans la machine. |
| Adresse virtuelle | Adresse utilisée par le programme. Le processeur la traduit vers une adresse physique avec les tables de pages. |
| HHDM | Une fenêtre fournie par Limine qui permet au kernel d'accéder à la mémoire physique avec des adresses virtuelles. |
| CR3 | Registre du processeur qui indique quelle racine de tables de pages est active. Le prototype ne le change pas. |
| Mapping | Règle qui associe une adresse virtuelle à une page physique, avec des droits comme lecture ou écriture. |
| QEMU | Un ordinateur virtuel où l'on peut essayer OurOS sans installer le système sur un vrai PC. |
| Smoke test | Test rapide qui compile l'image, la démarre dans QEMU et vérifie les messages attendus. |

## Dossiers importants

- `src/kernel/` : démarrage, messages série et arrêt en cas d'erreur.
- `src/arch/x86_64/` : détails propres au processeur x86-64, comme les exceptions.
- `src/mm/` : gestion mémoire physique (`page_allocator`) et prototype de mémoire virtuelle (`vmm`).
- `vendor/limine/` : en-tête du protocole Limine utilisé pour parler au bootloader.
- `scripts/` : commandes Windows pour construire et tester.
- `docs/PMM_AUDIT.md` : audit technique détaillé du PMM.
- `docs/VMM_BOOTSTRAP.md` : fonctionnement et limites actuelles du prototype VMM.
- `docs/CR3_SWITCH.md` : audit de la bascule CR3, raisons du refus et conditions d'une future activation.
- `INFO.md` : état technique détaillé et résultats de tests.

## Comment construire et tester sous Windows

Ouvre PowerShell dans le dossier du dépôt. Le projet utilise les outils Windows installés (Clang, LLD, QEMU et MSYS2 pour préparer l'ISO); **WSL n'est pas nécessaire**.

Construire uniquement le kernel :

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -BuildOnly
```

Démarrer le test QEMU standard, avec 256 Mio :

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\smoke-qemu.ps1
```

Répéter le test avec 512 Mio :

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\smoke-qemu.ps1 -MemoryMiB 512
```

Un test réussi affiche `QEMU smoke test passed` et les messages du kernel terminant par `kernel initialization complete; idle loop entered`. Si un test échoue, ne pas annoncer que cette version démarre correctement : lire la sortie série, corriger, reconstruire et rejouer les deux configurations.

## Ce qu'il reste à faire

1. Continuer l'audit de la racine indépendante : vérifier ses règles de propriété, ses mappings et son nettoyage pour des machines/configurations plus variées.
2. Ajouter des tests plus poussés pour chaque droit mémoire et vérifier les résultats avec le processeur, pas uniquement en inspectant les bits des tables.
3. Avant toute bascule CR3 : ajouter une TSS avec des piles de secours (IST) pour les fautes graves, une gestion contrôlée des exceptions imbriquées et un test d'injection de faute qui produit un diagnostic reproductible. Ne pas activer la nouvelle racine tant que ces protections ne sont pas démontrées.
4. Ajouter les interruptions matérielles, le timer et un ordonnanceur pour exécuter plusieurs tâches.
5. Créer le mode utilisateur et les appels système, puis le stockage, le réseau, les pilotes clavier/souris/USB/audio et l'interface graphique.
6. Envisager Firefox seulement après les processus, les fichiers, le réseau, le son, l'affichage, les bibliothèques et une compatibilité suffisante avec les applications existantes.

Chaque étape doit être testée avant de la déclarer terminée. Pour l'instant, OurOS est un projet éducatif qui démarre en machine virtuelle, pas un système prêt pour un usage quotidien.

## Instruction à donner à Codex ou Claude Code pour continuer

Copie-colle ce texte dans l'assistant de programmation qui ouvrira le dépôt :

```text
Nous continuons OurOS, un kernel x86-64 C17 freestanding démarré par Limine.
Lis d'abord INFO_DEBUTANT.md, INFO.md, docs/PMM_AUDIT.md et docs/VMM_BOOTSTRAP.md,
puis examine le code actuel avant de le modifier. Le PMM et ses audits sont
dans des commits distincts; consulte git log pour repérer les derniers jalons VMM.

État : Limine/PMM démarrent sous QEMU. Le prototype VMM copie récursivement le
PML4 et ses tables dans des pages dont OurOS suit la propriété. Il teste les
traductions kernel/Limine/pile/HHDM, map/unmap et droits RW/US/NX. La nouvelle
racine n'est jamais chargée dans CR3. Une bascule réversible a été refusée
après audit : la récupération d'une faute pendant la transition n'est pas
garantie (pas d'IST double faute, pas de pile de secours, risque de triple
fault). Voir docs/CR3_SWITCH.md.

Continue prudemment le VMM. Ne charge pas une autre racine dans CR3 dans cette
étape. Avant toute bascule, revalide la propriété de chaque table, les limites
de la copie et le nettoyage, conserve et teste les mappings du kernel, de la
pile, de l'IDT, des données Limine et du HHDM. Ajoute d'abord une TSS avec IST,
une pile de secours pour le double fault, une gestion des exceptions
imbriquées et un test d'injection de faute avec diagnostic reproductible.
Ne retire pas ces protections.

Conserve Limine, C17, le mode freestanding, les tests existants et les deux
non-régressions QEMU :
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\smoke-qemu.ps1
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\smoke-qemu.ps1 -MemoryMiB 512
N'utilise pas WSL. Compile et exécute les deux commandes QEMU après les
changements. Ne dis jamais qu'une fonction marche si elle n'a pas été testée.
Garde le travail VMM dans un commit distinct des jalons PMM. Mets à jour la
documentation avec ce qui a réellement passé et les limites encore présentes.
```
