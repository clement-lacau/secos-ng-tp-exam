# Examen SecOS : cartographie mémoire

OS multi-tâches préemptif, 2 tâches en ring 3 (`user1`, `user2`), pagination 32 bits (pages de 4 Ko).
Les adresses sont définies dans `utils/linker.lds` et dans `tp_exam/tp.c` (constantes).

![Schema illustrant la cartographie choisie](./schema_carto.png)

## 1. Segmentation : modèle plat (flat)

Tous les segments ont une base à 0 et une limite de 4 Go : une adresse logique est donc égale à l'adresse linéaire,
et c'est la pagination qui isole la mémoire. La GDT ne sert qu'à distinguer les niveaux de privilège (ring 0 / ring 3).

| Indice | Sélecteur | Segment |
|---|---|---|
| 0 | - | null |
| 1 | `0x08` | code ring 0 |
| 2 | `0x10` | données/pile ring 0 |
| 3 | `0x1b` | code ring 3 |
| 4 | `0x23` | données/pile ring 3 |
| 5 | `0x28` | TSS |

Une seule TSS : `ss0 = 0x10`, et `TSS.s0.esp0` est mis à jour à chaque changement de tâche (sommet de la pile noyau de la tâche élue).

## 2. Mémoire physique

| Zone | Adresse physique | Contenu |
|---|---|---|
| Bas de mémoire + noyau | `0x000000` – `0x3FFFFF` | VGA, boot stack, noyau (à partir de `0x300000`), piles noyau des tâches, tables de pages |
| Tâche 1 | `0x400000` | code `user1` (`0x400000`) ; pile user (`0x401000` – `0x401FFF`) |
| Tâche 2 | `0x800000` | code `user2` (`0x800000`) ; pile user (`0x801000` – `0x801FFF`) |
| Page partagée | `0xC00000` - `0xC00FFF` | 1 page de 4 Ko (le compteur `uint32_t`) |

Les piles noyau (4 Ko par tâche, section `.kstacks`) et les tables de pages sont dans la zone noyau.

## 3. Mémoire virtuelle

Les tâches sont identity mappées (adresse virtuelle = adresse physique), sauf la page partagée, que chaque tâche voit à une adresse virtuelle différente.

| Zone | Tâche 1 | Tâche 2 | Droits |
|---|---|---|---|
| Noyau `0x000000` – `0x3FFFFF` | identity | identity | ring 0 seulement |
| Code user | `0x400000` | `0x800000` | user, lecture seule |
| Pile user | `0x401000` (sommet `0x402000`) | `0x801000` (sommet `0x802000`) | user, lecture/écriture |
| Page partagée `0xC00000` | `0x1000000` | `0x1400000` | user, lecture/écriture |

Une tâche ne voit pas la zone de l'autre.

## 4. Tables de pages

| Adresse virtuelle | Numéro de PDE |
|---|---|
| `0x000000` – `0x3FFFFF` (noyau) | 0 |
| `0x400000` (code et pile de T1) | 1 |
| `0x800000` (code et pile de T2) | 2 |
| `0x1000000` (page partagée vue par T1) | 4 |
| `0x1400000` (page partagée vue par T2) | 5 |

On utilise **3 PGD** (1 page de 4 Ko chacun) et **5 PTB** (1 page de 4 Ko chacune), alignés sur 4 Ko dans le `.bss` du noyau :

| PGD | Utilisé pour | Entrées renseignées |
|---|---|---|
| `pgd_krn` | le noyau seul, avant le lancement des tâches | PDE 0 → `ptb_krn` |
| `pgd_t1` | la tâche 1 | PDE 0 → `ptb_krn`, PDE 1 → `ptb_t1_code`, PDE 4 → `ptb_t1_shared` |
| `pgd_t2` | la tâche 2 | PDE 0 → `ptb_krn`, PDE 2 → `ptb_t2_code`, PDE 5 → `ptb_t2_shared` |

| PTB | Contenu |
|---|---|
| `ptb_krn` | identity mapping de `0x000000` – `0x3FFFFF`, ring 0 seulement ; **partagée** par les trois PGD |
| `ptb_t1_code` | code de T1 (lecture seule) et pile de T1 (lecture/écriture) |
| `ptb_t1_shared` | phys `0xC00000` (4Ko, alignée) => virt `0x1000000` |
| `ptb_t2_code` | code de T2 (lecture seule) et pile de T2 (lecture/écriture) |
| `ptb_t2_shared` | phys `0xC00000` (4Ko, alignée) => virt `0x1400000` |

Chaque tâche a donc son propre PGD, avec 3 entrées : le noyau, sa zone user, et sa vue de la page partagée.
Les droits du PDE et du PTE se combinent : `PG_USR` est positionné aux deux niveaux pour ce qui doit être accessible en ring 3,
et jamais pour la PTB noyau.

## 5. Interruptions

- **irq0 (int 32)** : acquittement `pic_eoi(PIC1)` ; `irq0_isr` empile le contexte (`int_ctx_t`), `irq0_handler` choisit la tâche suivante et renvoie son ESP noyau ; 
```x86asm
asm volative (
  [...]
  pusha
  mov %eax,%esp
  popa
  iret
  [...]
);
  ``` 
  reprend cette tâche.
  Si le CS sauvegardé a un RPL 0, le noyau a été interrompu (premier tick : démarrage de T1) ; sinon on sauvegarde le contexte
  de la tâche courante et on bascule sur l'autre (nouvel `esp0` dans la TSS, nouveau CR3).
- **Première exécution d'une tâche** : un contexte d'interruption factice (`eip`, `cs`, `eflags = 0x202`, `esp`, `ss`) est
  construit au sommet de sa pile noyau, puis restauré par le même chemin que pour une reprise.
- **int 0x80** (porte avec DPL 3) : `sys_counter(uint32_t *counter)`, pointeur passé dans EAX. Le noyau :
  - vérifie l'alignement (`addr % 4 == 0`)
  - vérifie l'appartenance à la page partagée de la tâche appelante (adresse virtuelle ring 3),
  - vérifie l'absence de débordement (`addr + sizeof(uint32_t) <= page_end`)
  - affiche l'adresse avec `debug()`. 
Toute autre adresse est refusée.

## 6. Limites et protections additionnelles

Nous avons identifié les limites suivantes, avec leurs conséquences et des pistes de solution. Ensuite, nous avons noté certaines protections additionnelles que nous avons mis en place.

| Limite | Conséquence | Piste |
|---|---|---|
| Page partagée `PG_RW` pour T1 (tâche 1) **et** T2 (tâche 2) | Isolation limitée, T2 ne fait que lire le compteur (via le syscall) mais a les droits pour l'écrire ce qui divergerait du comportement attendu | Nous avons fait de cette manière pour réutiliser facilement la fonction `build_task_pgd` (concision du code). Solution : page vue de T2 en PG_RO |
| Pas de bit NX | Pile user (RW) exécutable | Activer PAE (et NXE) pour pouvoir utiliser le bit NX |
| `ptb_krn` unique, partagée par les 3 PGD | Chaque tâche a ses PTB pour sa zone user mais un mapping noyau commun (pareil, meilleure concision/simplicité du code), donc une erreur sur `ptb_krn` toucherait tout le monde | Une PTB noyau par PGD |
| Noyau identity mappé en `PG_RW` | Pas de séparation code / données / tables de pages, etc, tout est inscriptible en ring 0 et le noyau ne voit pas la page partagée (0xC00000) sans passer par le CR3 d'une tache | Meilleur mapping noyau (.text en RO, rajouter la page partagée, etc)
| Pas de setup des exceptions CPU courantes (#PF, #GP, etc) | Erreur en boucle si erreur dans le code | Handlers dédiés |
| Ecriture du compteur sans synchronisation | Si nous avions plusieurs écrivains, cela causerait des problèmes (comme des incrémentations sans effet) | Instructions atomiques |
| Segmentation flat | L'isolation repose entièrement sur la pagination (cas courant comme on l'a vu en cours, bits U/S, RW et PGD par tâche) | Aucune, choix courant et standardisé |

Protections additionnelles en place : `PG_KRN` pour les pages noyau non accessibles aux users, code user en RO, `CR0.WP`, EFLAGS à `0x202` , TSS sans bitmap d'E/S, validation du pointeur en argument du syscall (alignement, bornes, page de la tâche appelante), TSS.s0.esp0 mis à jour à chaque changement de tâche `set_tss_task_esp` donc les tâches ne partagent jamais la pile noyau, seul le syscall est appelable depuis le ring 3 (DPL=3)

## 7. Organisation des fichiers

Afin d'améliorer la lisibilité et l'auditabilité du code, nous avons séparé les
différents sujets en plusieurs fichiers. Les headers `.h` mettent en évidence
les interfaces entre les différents composants.

```bash
├── CARTOGRAPHIE.md   # Cette documentation
├── interrupts.c      # Gestion des interruptions et changement de tâche
├── interrupts.h
├── Makefile
├── paging.c          # Pagination et organisation de la mémoire
├── paging.h
├── README.md
├── schema_carto.png  # Schema synthétisant l'organisation de la mémoire, segmentation et IDT
├── segmentation.c    # Segmentation
├── segmentation.h
├── tasks.c           # Contextes et métadonnées liées aux tâches
├── tasks.h
├── tp.c              # Point d'entrée du noyau
├── userland.c        # Code des tâches user en elles-mêmes
├── userland.h
```
