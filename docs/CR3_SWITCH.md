# Bascule CR3 — audit de la récupération et décision

Mise à jour : 11 décembre 2026.

## Décision

**La bascule CR3 vers la racine possédée par OurOS est refusée dans cette étape.**
La racine possédée reste construite, vérifiée et conservée inactive. Aucun
chargement CR3 réel n'est effectué, et aucun fallback de panique n'est installé.

Cette décision suit l'audit demandé : un mécanisme de récupération fiable pour
une faute survenant **pendant la fenêtre de transition** n'a pas pu être
démontré. Le simple maintien d'un booléen `in_progress` ne constitue pas une
garantie de récupération. Tant que la récupération n'est pas démontrée, la
règle « ne pas basculer » s'applique.

Ce qui est conservé et testé :

- la préparation de la hiérarchie indépendante et sa propriété par page ;
- la comparaison récursive des mappings avec l'arbre Limine actif ;
- la vérification que l'IDT et la GDT restent accessibles ;
- les préconditions d'une future bascule (voir `cr3_switch_readiness()`);
- l'absence de modification de CR3 et des mappings actifs.

Ce qui est retiré :

- l'écriture effective de CR3 (`load_cr3`) ;
- le retour immédiat vers la racine Limine après sonde ;
- le fallback `vmm_emergency_restore()` appelé par le chemin de panique.

## Portée de l'audit

L'audit couvre le chemin qui serait utilisé par une bascule réversible :

1. `src/mm/vmm.c` : préconditions, comparaison des arbres, état possédé.
2. `src/arch/x86_64/entry.S` : état des interruptions au démarrage.
3. `src/arch/x86_64/exceptions.c` : contenu et type des portes IDT, IST.
4. `src/arch/x86_64/exceptions.S` : stubs d'exception et pile utilisée.
5. `src/kernel/panic.c` : chemin terminal, arrêt et diagnostics.

## 1. Le gestionnaire d'exception peut-il fonctionner après le changement de CR3 ?

Seulement **si** la racine chargée contient encore le code des stubs, l'IDT,
la GDT, la pile courante et les données du noyau. Ces éléments sont mappés dans
la racine possédée parce qu'elle est une copie de la racine Limine, et le test
`tables_equivalent()` vérifie cette équivalence niveau par niveau avant toute
bascule.

Mais cette équivalence est une **photographie logique prise avant la
transition**. Elle ne prouve pas que le processeur pourra exécuter le
gestionnaire si la bascule elle-même révèle un défaut non détecté (entrée
invalide, page de table corrompue, bit réservé, alias physique). Dans ce cas,
le défaut se manifeste précisément au moment où le gestionnaire devrait
s'exécuter. L'audit ne peut donc pas conclure que le gestionnaire fonctionnera
dans tous les cas de faute pendant la transition.

Conclusion : **non garanti**. Le handler fonctionnerait pour une faute
« ordinaire » sur une adresse de sonde absente, mais pas pour une faute causée
par une racine invalide ou par l'indisponibilité de son propre code/pile.

## 2. Pile, IDT, code et données sont-ils accessibles ?

- **Code** : le noyau est mappé à l'identique dans les deux arbres
  (`tables_equivalent()` compare les feuilles, adresses physiques comprises).
- **Pile** : l'adresse de pile fournie par Limine est vérifiée dans les deux
  arbres (`vmm_self_test()` reçoit `stack_virtual`). Le CPU empile la trame
  d'exception sur la pile courante, donc sur une adresse couverte par cette
  vérification.
- **IDT** : `descriptor_tables_preserved()` vérifie que les plages IDTR et GDTR
  restent mappées avec les mêmes droits dans l'arbre possédé. L'IDT contient
  32 portes de type `0x8e` (interrupt gate), toutes avec `ist = 0`.
- **Données** : les variables du noyau (dont l'état VMM) sont dans le segment
  RW, mappé à l'identique. Le chemin de panique et le port série sont dans le
  code/les données du noyau.

Conclusion : **accessible en théorie et vérifié logiquement**, mais la
vérification est statique. Elle ne couvre pas une corruption matérielle ou une
entrée de table invalide qui ne serait pas visible par le walker logiciel.

## 3. Le fallback dépend-il d'une adresse virtuelle absente de la racine active ?

Le fallback proposé (`vmm_emergency_restore()`) rechargeait une valeur CR3
**physique** sauvegardée avant la transition. La valeur elle-même n'a pas
besoin d'être mappée virtuellement : c'est un numéro de page physique.

En revanche, le **code** qui exécute la restauration, la **pile** utilisée par
le handler, l'**IDT** et les **données** lues par le fallback doivent être
accessibles dans la racine actuellement active. Si la faute survient après le
chargement de la racine possédée, ces éléments doivent donc être présents dans
la racine possédée. C'est le cas si l'équivalence est réelle, mais le fallback
ne peut pas le garantir par lui-même : il s'exécute précisément dans un contexte
dont il ne peut pas prouver la validité.

De plus, `switch_in_progress` est une variable du noyau : si la racine active
ne permet pas de la lire, le fallback ne peut même pas décider qu'il doit agir.
Le booléen n'est donc pas une barrière de sûreté, seulement un marqueur
d'intention.

Conclusion : **le fallback dépend de mappings de la racine active**, et cette
dépendance n'est pas garantie au moment où il en aurait besoin.

## 4. Une seconde exception pendant la récupération est-elle contrôlée ?

Non.

- L'IDT utilise 32 portes avec `ist = 0` : le double fault (vecteur 8) ne
  dispose d'aucune pile dédiée.
- Les stubs font `cli`, alignent `%rsp`, puis appellent
  `kernel_exception_panic()`, qui ne revient jamais.
- Si le gestionnaire de la première faute déclenche lui-même une faute (par
  exemple en écrivant sur le port série ou en lisant une donnée non mappée
  dans la racine active), le CPU tente le double fault sur la même pile. Si ce
  second passage échoue encore, le processeur passe en triple fault : reset,
  sans diagnostic.
- Aucun mécanisme ne compte les exceptions imbriquées, ne bascule sur une pile
  de secours, ni ne désactive récursivement le chemin de récupération. Un
  booléen `in_progress` ne protège pas : il n'est pas consulté par les stubs et
  peut être inaccessible.

Conclusion : **récursion non contrôlée**. Une seconde exception peut aboutir à
un triple fault, donc à une perte totale du diagnostic.

## 5. La restauration utilise-t-elle une adresse physique valide et sauvegardée avant la transition ?

Oui sur le papier, avec des limites :

- La valeur est lue par `read_cr3()` **avant** la transition, puis masquée par
  `state.physical_address_mask` (MAXPHYADDR détecté par CPUID). C'est bien la
  racine Limine active au moment de la sauvegarde.
- `load_cr3()` vérifiait l'alignement 4 Kio et l'absence de bits au-delà de
  MAXPHYADDR avant d'écrire CR3.
- La racine Limine reste allouée et valide : elle était active avant la
  transition et n'est pas libérée par le test.
- En revanche, aucune vérification ne prouve que la page racine sauvegardée est
  encore présente/valide au moment du fallback, ni que le CPU accepte la
  valeur. La validité est structurelle, pas auto-testée pendant la panique.

Conclusion : **valeur sauvegardée et plausible, mais pas de preuve de
récupération effective**.

## 6. Test de faute volontaire pendant la fenêtre de transition

**Non ajouté.** La consigne était de l'ajouter uniquement si un mécanisme de
récupération fiable était démontré. Ce n'est pas le cas : sans IST dédiée, sans
pile de secours et sans preuve que le handler reste exécutable dans toutes les
façons dont la transition peut échouer, injecter une faute pendant la fenêtre
reviendrait à provoquer un triple fault probable, sans diagnostic fiable.

Un tel test ne sera ajouté qu'après mise en place des éléments listés dans la
section « Conditions d'une future activation ».

## Conditions d'abandon (refus de basculer)

La bascule doit être refusée si l'une de ces conditions est fausse ou non
démontrée :

1. `CR0.PG = 1` (paging actif).
2. `CR4.PAE = 1` (paging 4 niveaux).
3. `CR4.LA57 = 0` (pas de 5 niveaux).
4. `CR4.PCIDE = 0` (pas de sémantique PCID sur CR3).
5. Interruptions masquées (`IF = 0`) pendant toute la transition.
6. CR3 pointe encore vers la racine Limine avant la transition.
7. La hiérarchie possédée est entièrement possédée par OurOS et toutes ses
   pages sont présentes dans le PMM.
8. `tables_equivalent()` réussit sur les quatre niveaux, hors bits
   accessed/dirty.
9. `descriptor_tables_preserved()` réussit pour IDT et GDT.
10. Les statistiques PMM reviennent à leur état initial après nettoyage.
11. Une procédure de récupération a été testée avec une faute injectée et a
    produit un diagnostic reproductible, sans triple fault.

Les conditions 1 à 10 sont vérifiées par `cr3_switch_readiness()` et le test
VMM. La condition 11 ne l'est pas, d'où le refus.

## Risques de triple fault

- CR3 reçoit une adresse non alignée ou hors MAXPHYADDR.
- La page racine possédée est absente, non présente ou contient une entrée
  réservée invalide.
- Le code, la pile ou l'IDT ne sont pas mappés dans la racine chargée.
- Une exception survient dans le handler alors que `ist = 0`.
- Le double fault lui-même faute, ou le handler de double fault est
  inatteignable.
- Une NMI arrive pendant la fenêtre : elle n'est pas masquable par `cli`; elle
  utilise elle aussi une porte sans IST dans l'implémentation actuelle.

## Ce qu'une future activation exigera

1. Une TSS configurée avec des IST dédiées, au minimum pour le double fault,
   et idéalement pour la NMI et le page fault.
2. Une pile de secours valide, mappée dans **les deux** racines.
3. Des portes IDT utilisant les IST pour les vecteurs critiques.
4. Un chemin de diagnostic qui n'écrit que sur des mappings connus des deux
   arbres, ou un mécanisme de secours matériel.
5. Une procédure de récupération qui ne dépend pas de la validité de la racine
   fautive, ou une décision explicite de s'arrêter sans reprendre.
6. Une injection de faute contrôlée sous QEMU, avec vérification du vecteur,
   du diagnostic et de l'absence de reset silencieux.
7. La preuve que la restauration de CR3 est observée après la faute, ou la
   documentation explicite que la restauration est terminale et ne reprend
   jamais l'exécution.
8. Une revue des accès concurrents SMP ; le noyau actuel est mono-cœur et
   n'active pas les interruptions.

Même avec IST et pile de secours, la reprise sûre n'est pas automatique :
l'IST améliore la robustesse du diagnostic, pas la capacité à poursuivre
l'exécution.

## Limites de récupération

- Aucune reprise après faute : le chemin de panique s'arrête (`hlt`).
- Aucun rollback des mappings : la racine possédée n'est pas active, donc il
  n'y a rien à défaire dans l'espace actif.
- Aucun gestionnaire de page fault VMM.
- Aucun redémarrage automatique ni réinitialisation d'état.
- Aucune garantie en cas de triple fault : QEMU peut réinitialiser ou
  s'arrêter sans message.
- Aucun test matériel hors QEMU BIOS/q35.

## Vérifications réellement exécutées

- `.\scripts\build.ps1 -BuildOnly` : compilation C17 freestanding avec
  `-Wall -Wextra -Werror`.
- `.\scripts\smoke-qemu.ps1 -MemoryMiB 256` : succès, CR3 Limine inchangé,
  racine possédée inactive, PMM restauré.
- `.\scripts\smoke-qemu.ps1 -MemoryMiB 512` : succès, mêmes invariants.
- `.\scripts\smoke-qemu.ps1 -ExpectException` : `invalid opcode`, vecteur
  `0x06`, panic puis arrêt attendu.

Aucun de ces tests ne charge la racine possédée dans CR3. Le marqueur
`CR3 switch readiness` désigne uniquement la vérification des préconditions,
pas une bascule réelle.
