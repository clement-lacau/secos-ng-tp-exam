#ifndef __TASKS_H__
#define __TASKS_H__

#include <pagemem.h>

// les tâches
typedef struct task {
  pde32_t *pgd;         // son répertoire de pages (-> CR3)
  uint32_t entry;       // user1 / user2
  uint32_t ustack_top;  // sommet pile user (ESP initial en ring 3)
  uint32_t kstack_top;  // sommet pile noyau (ESP0 de la TSS)
  uint32_t shared_virt; // où la tâche voit la page partagée
  uint32_t kesp;        // ESP noyau sauvegardé pour le changement de contexte
} task_t;

#define NB_TASKS 2
extern task_t tasks[NB_TASKS];
extern task_t *current_task; // tâche en cours d'exécution

#endif
