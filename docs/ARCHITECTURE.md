# Architecture proposée — OS x86-64

**Statut :** proposition d’architecture, pas une implémentation ni une preuve de compatibilité.  
**Cible de départ :** machine virtuelle QEMU/OVMF x86-64, boot UEFI, périphériques virtio.  
**Objectif de produit :** système minimal et démarrable, avec une trajectoire crédible vers une interface graphique et Firefox récent.

## 1. Décisions d’architecture

- **Kernel monolithique modulaire**, en espace noyau, avec interfaces internes strictes. Pour un premier OS, cela réduit le nombre de mécanismes difficiles à déboguer (IPC, pilotes isolés, chargeur de modules) tout en laissant les pilotes remplaçables. Pas de microkernel en première version.
- **x86-64, UEFI en priorité**, Limine comme chargeur et protocole de transfert. La prise en charge BIOS legacy n’est pas un objectif initial.
- **Noyau hybride C/Rust :** C pour l’entrée, les tables/interruptions et les interfaces ABI proches des spécifications matérielles lorsque l’écosystème Rust est moins pratique ; Rust `no_std` pour les composants où ses garanties mémoire sont utiles. Une frontière C ABI étroite, documentée, évite les conventions implicites.
- **Mode noyau unique au départ :** une image noyau, mémoire virtuelle haute moitié, interruptions et exceptions x86-64, allocateur noyau, préemption et SMP introduits progressivement. Le noyau ne dépend pas de libc ni de `std`.
- **Espace utilisateur ELF64** et séparation noyau/utilisateur. Prévoir dès le départ les primitives nécessaires aux applications : processus, threads, mémoire mappée, fichiers, sockets, signaux, synchronisation et appels système stables.
- **Pilotes d’abord virtuels** (virtio-blk, virtio-net, virtio-input, virtio-gpu selon disponibilité), puis matériel physique ciblé. Cela donne des tests reproductibles sans prétendre couvrir tous les PC.
- **ISO live amorçable sous 900 Mo**, vérifiée par un contrôle automatique de taille. Le navigateur n’est pas inclus dans le premier ISO : les sources/outils de construction et les dépendances de Firefox dépassent largement le rôle d’une image système de base. L’image pourra proposer un mécanisme d’installation/téléchargement plus tard.

## 2. Technologies et conventions

| Domaine | Choix initial | Motif / limite |
|---|---|---|
| Boot | Limine, protocole Limine, UEFI x86-64 | Fournit le transfert de contrôle et des informations de démarrage utiles ; ne fournit pas les pilotes ni le kernel. |
| Langages | C17 + Rust stable `no_std`, assembleur x86-64 réduit | C pour interopérabilité matérielle ; Rust pour modules isolables et sûreté mémoire. Fixer versions du compilateur et dépendances dans le dépôt. |
| Compilation | LLVM/Clang, LLD, rustup target `x86_64-unknown-none`, Cargo, Ninja ou Make | Toolchain croisée reproductible ; linker script et options freestanding contrôlés par le dépôt. |
| Émulation | QEMU + OVMF, GDB, serial console | CI et débogage déterministes ; QEMU ne prouve pas la compatibilité avec du matériel réel. |
| Vérification | `-Wall -Wextra -Werror` (C), `clippy`/`rustfmt`, tests hôte pour algorithmes purs, tests QEMU fumée | Valider chaque jalon ; pas de couverture matérielle présumée. |
| Image | Limine + partition ESP FAT, initramfs compressé au besoin | Image UEFI simple ; système de fichiers de production à choisir après comparaison/expériences. |
| Userland | ELF64, libc POSIX choisie/portée, shell minimal, format de paquets signé | La compatibilité avec Firefox dépend surtout des API du noyau, de libc et des bibliothèques graphiques. |
| UI | framebuffer Limine pour console initiale ; ensuite DRM-like KMS, compositor Wayland-compatible ou serveur X11-compatible, GTK | Un bureau propre est faisable avant l’accélération GPU ; Firefox accéléré exige une pile graphique complexe. |

**À ne pas figer trop tôt :** système de fichiers racine, format de paquets, politique de pilotes tiers, serveur graphique exact et stratégie d’accélération GPU. Les décisions devront suivre des prototypes mesurés.

## 3. Vue d’ensemble

```text
UEFI firmware
  └─ Limine
      ├─ noyau ELF64 (C/Rust)
      ├─ initramfs + configuration
      └─ informations de démarrage (mémoire, framebuffer, modules)
          └─ kernel
              ├─ architecture x86-64 : GDT/IDT, exceptions, APIC, SMP
              ├─ mémoire : physical allocator, paging, heap, VM, mmap
              ├─ noyau : ordonnanceur, threads/processus, syscalls, IPC
              ├─ I/O : PCI(e), bus, pilotes, block/net/input/audio/USB
              ├─ VFS + système de fichiers + cache
              └─ init (PID 1) en espace utilisateur
                  ├─ libc + services + shell
                  ├─ pile graphique + compositor + gestionnaire de fenêtres
                  └─ applications, à terme Firefox
```

## 4. Modules du kernel

### `arch/x86_64`

- Entrée Limine, passage vers l’initialisation propre au noyau, linker script.
- GDT, IDT, TSS, handlers d’exceptions, page faults, sauvegarde/restauration de contexte.
- CPUID et détection de capacités ; activation contrôlée de NX, SMEP/SMAP et protections lorsque disponibles.
- Timer HPET/APIC ou source virtuelle, APIC local/I/O APIC, démarrage des processeurs secondaires (SMP).
- ABI syscall utilisateur. Commencer en mono-cœur avant d’activer SMP.

### `memory`

- Lecture/validation de la carte mémoire Limine ; allocateur physique (bitmap ou buddy).
- Paging x86-64, espaces d’adressage, mapping noyau/utilisateur, garde-fous de pile.
- Heap noyau ; allocateur utilisateur via libc ; mémoire virtuelle et `mmap`.
- Copy-on-write et swap seulement après les processus stables. IOMMU et DMA sécurisé plus tard.

### `kernel`

- Journaux avec niveaux, panic/trace, horloge monotone.
- Threads, ordonnanceur préemptif, synchronisation, timers, gestion des ressources.
- Processus, chargement ELF, syscalls versionnés, permissions et séparation utilisateur/noyau.
- Signaux, pipes, sockets locaux et primitives POSIX requises selon le plan Firefox.
- Modèle d’objets et cycle de vie des pilotes. Le chargement dynamique de pilotes n’est pas requis au MVP.

### `drivers` et `bus`

- Découverte PCI/PCIe et BAR, interruptions MSI/MSI-X à terme, DMA.
- Bloc : virtio-blk d’abord, puis NVMe/AHCI selon les plateformes voulues.
- Réseau : virtio-net d’abord ; pile Ethernet, ARP, IPv4, DHCP, UDP/TCP, DNS, IPv6/TLS en userland ou interfaces adéquates.
- Entrées : virtio-input, PS/2 de secours ; USB HID après xHCI.
- USB : xHCI, hubs, enumeration, HID ; USB mass storage via BOT/UASP ultérieurement.
- Audio : virtio-snd si la cible le propose, sinon HDA/Intel + codec ciblé ; API audio utilisateur.
- Graphique : framebuffer de secours, puis virtio-gpu et modesetting. Accélération GPU physique et pilotes propriétaires sont un chantier distinct.

### `vfs`, `fs`, `net`

- VFS : fichiers, répertoires, permissions, descripteurs, montage.
- Initramfs en lecture seule comme racine de démarrage ; stockage persistant ensuite (ext2 ou autre système simple validé par tests de panne). Journalisation et récupération doivent précéder toute promesse de sûreté des données.
- Pile réseau par couches avec tests de protocoles indépendants du matériel.

## 5. Organisation du dépôt

```text
.
├── README.md
├── ARCHITECTURE.md
├── CONTRIBUTING.md
├── Makefile                 # raccourcis build/run/test/image
├── toolchain/               # versions, scripts d’installation reproductible
├── boot/limine/             # configuration et fichiers de recette ISO
├── kernel/
│   ├── arch/x86_64/         # entrée, interruptions, paging bas niveau
│   ├── include/             # headers C et ABI partagés
│   ├── core/                # init, logs, panic, syscalls
│   ├── mm/                  # allocateurs et mémoire virtuelle
│   ├── sched/               # threads, ordonnanceur
│   ├── ipc/                 # IPC, synchronisation
│   ├── dev/                 # modèle de périphériques
│   ├── bus/pci/             # bus PCI(e)
│   ├── drivers/{virtio,block,net,input,usb,audio,display}/
│   ├── vfs/                 # VFS et cache
│   └── fs/{initramfs,ext2}/
├── rust/                    # crates no_std (noms et frontières documentés)
├── userland/
│   ├── init/                # PID 1
│   ├── libc/                 # port/intégration, selon stratégie décidée
│   ├── shell/
│   └── services/
├── graphics/                # backend, compositor, outils UI
├── ports/                   # recettes et patches de logiciels tiers
├── tests/
│   ├── host/                 # unités sur composants purs
│   ├── qemu/                 # démarrage, syscalls, périphériques virtuels
│   └── fixtures/
├── scripts/                 # build, run, debug, ISO, contrôle taille
└── docs/                     # ABI, syscalls, pilotes, décisions d’architecture
```

Garder les crates Rust et unités C suffisamment petites pour que leurs dépendances soient visibles. Les en-têtes ABI et le numéro/version des syscalls doivent être la source de vérité partagée.

## 6. Feuille de route et critères de sortie

Chaque étape doit produire un artefact relançable et un test automatique. Les jalons ci-dessous décrivent des objectifs, pas des fonctionnalités déjà opérationnelles.

| Étape | Résultat visé | Critère de sortie vérifiable |
|---|---|---|
| 0 — Base de dépôt | Toolchain figée, conventions, décision d’architecture, CI | Build reproductible d’un binaire freestanding ; erreurs C/Rust traitées comme erreurs. |
| 1 — Boot | Limine démarre le noyau en QEMU/OVMF | Écran série avec version, panic contrôlé, arrêt QEMU ; artefact ISO généré. |
| 2 — Exceptions et mémoire | IDT, page allocator, paging et heap | Tests hôte des allocateurs + tests QEMU d’allocation/page fault attendue. |
| 3 — Interruptions et temps | Timer, contrôleur d’interruptions, premier ordonnanceur mono-cœur | Ticks et alternance de deux tâches observables en série. |
| 4 — User mode | ELF64, transition ring 3, syscalls minimaux, init | Programme utilisateur séparé qui appelle write/exit ; violation de privilège détectée. |
| 5 — Fichiers et stockage | VFS, initramfs, virtio-blk, système de fichiers persistant simple | Lire/écrire fichiers en QEMU, tests de corruption et de redémarrage définis. |
| 6 — SMP et sécurité de base | APs, ordonnanceur SMP, protections mémoire | Stress tests reproductibles sur 2+ vCPU ; invariants et limites documentés. |
| 7 — Réseau et entrées | virtio-net, TCP/IP utile, virtio-input, USB HID xHCI | DHCP/DNS et transfert testés dans réseau QEMU ; clavier/souris virtuels validés. |
| 8 — UI | framebuffer, fenêtres/compositor, input unifié, rendu logiciel | Session graphique stable en QEMU ; lancement/fermeture d’apps et redimensionnement testés. |
| 9 — Audio et pilotes physiques ciblés | API audio, HDA/NVMe/USB sur matériel sélectionné | Matrice explicite de matériels testés ; pas de revendication universelle. |
| 10 — Firefox | ABI, libc, bibliothèques, affichage, réseau, audio et sandbox suffisants | Firefox récent démarre dans la configuration publiée, charge des sites HTTPS et passe un jeu de tests documenté. |

## 7. Firefox : deux stratégies réalistes

### A. Compatibilité Linux (recommandation pour atteindre le navigateur)

Construire un sous-système d’appels Linux x86-64 et les mécanismes attendus par les binaires Linux, puis fournir un environnement d’exécution et la pile graphique/audio/réseau requise. C’est une compatibilité ABI étendue : processus, threads, `mmap`, signaux, futex, epoll, sockets, fichiers, timers, TLS, `ioctl` pertinents et beaucoup de détails de comportement. Chaque syscall seul ne suffit pas. L’alternative est une couche de traduction de processus Linux complète et une distribution d’espace utilisateur compatible.

**Avantage :** réutiliser les builds Linux de Firefox et son écosystème de bibliothèques. **Coût :** grande surface de compatibilité et maintenance continue ; cela ne revient pas à « lancer Firefox » avec quelques syscalls.

### B. Port natif

Définir un ABI propre, porter libc et l’ensemble des bibliothèques nécessaires (notamment GTK, GLib, NSS, ICU, fontconfig, harfbuzz, cairo, codecs), puis créer les intégrations d’affichage, de son, de sandbox et de mise à jour. Firefox dépend aussi d’outils de build et d’un environnement utilisateur mature.

**Avantage :** système cohérent et API maîtrisées. **Coût :** probablement plus long qu’une compatibilité Linux ciblée. À garder comme option de long terme, pas comme condition des premiers jalons.

Recommandation : viser d’abord un shell et des applications natives modestes ; lancer une étude de compatibilité Linux après que processus, mémoire virtuelle, fichiers, threads et réseau soient testés. Ne choisir définitivement A ou B qu’avec un prototype mesurant la liste des API indispensables pour une version Firefox précise.

## 8. Principales difficultés et risques

1. **Portée du navigateur :** Firefox est une application utilisateur massive ; la difficulté se trouve dans l’ABI, les bibliothèques et la pile graphique autant que dans le noyau.
2. **Pilotes PC :** les implémentations varient par constructeur, firmware et génération. Le succès virtuel ne garantit pas clavier USB, Wi-Fi, GPU ou audio sur un ordinateur donné.
3. **Graphique accéléré :** un framebuffer permet une UI simple, mais pas les performances/compatibilités attendues d’un navigateur moderne. GPU et Mesa apportent un chantier très important.
4. **SMP et mémoire :** races, invalidations TLB, DMA, interruptions et reclamation de mémoire rendent les bugs difficiles à reproduire.
5. **Stockage :** systèmes de fichiers, cache, journaling et récupération après coupure peuvent endommager les données si mal conçus. Utiliser des images de test jetables avant matériel réel.
6. **Sécurité navigateur :** sandbox, isolation de processus, permissions et mises à jour sont nécessaires pour usage quotidien ; ne pas présenter une première démo comme sûre pour navigation réelle.
7. **Limite ISO :** 900 Mo est confortable pour un live minimal, mais ne résout ni l’installation sur disque ni les mises à jour ; mesurer l’image compressée et son contenu à chaque build.
8. **Effort et compatibilité :** la cible « PC x86-64 générique » est trop large au début. Publier une matrice précise des machines/VM testées et leurs limites.

## 9. Discipline de validation

- Chaque fonctionnalité porte un statut : **non commencée**, **implémentée**, **testée en QEMU**, **testée sur matériel**, avec le modèle exact et la date.
- Aucun badge « supporté » sur la base de la compilation seule.
- Les tests QEMU démarrent depuis une image propre et échouent sur timeout/panic inattendu.
- Les essais de stockage utilisent des disques virtuels jetables ; les essais réels sauvegardent les données avant toute installation.
- Les images diffusées publient le hash, les options de build, la taille et la matrice de test.

## Références techniques consultées

- [Spécification du protocole Limine](https://github.com/limine-bootloader/limine-protocol/blob/trunk/PROTOCOL.md) et [dépôt Limine](https://github.com/limine-bootloader/limine).
- [Cible Rust `x86_64-unknown-none`](https://doc.rust-lang.org/rustc/platform-support/x86_64-unknown-none.html) : cible freestanding, sans `std` ni allocateur par défaut.
- [Documentation officielle de compilation de Firefox sous Linux](https://firefox-source-docs.mozilla.org/setup/linux_build.html) : hôte Linux 64 bits, 4 Go minimum / 8 Go recommandés et 30 Go libres pour la compilation indiqués par Mozilla.
- [Spécifications UEFI](https://uefi.org/specifications), point de référence pour le démarrage UEFI et les spécifications de plateforme.

Ces références décrivent les composants amont ; elles ne certifient pas notre architecture ni aucun pilote de ce futur OS.
