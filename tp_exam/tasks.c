#include "tasks.h"
#include "paging.h"
#include "segmentation.h"
#include "userspace.h"
#include <intr.h>

task_t tasks[NB_TASKS];
task_t *current_task;

void init_tasks(void) {
  tasks[0] = (task_t){.pgd = pgd_t1,
                      .entry = (uint32_t)user1,
                      .ustack_top = (uint32_t)__user1_stack_top__,
                      .kstack_top = (uint32_t)__kstack1_top__,
                      .shared_virt = T1_SHARED_VIRT};
  tasks[1] = (task_t){.pgd = pgd_t2,
                      .entry = (uint32_t)user2,
                      .ustack_top = (uint32_t)__user2_stack_top__,
                      .kstack_top = (uint32_t)__kstack2_top__,
                      .shared_virt = T2_SHARED_VIRT};
}

/*
   Contexte initial de chaque tache, au sommet de sa pile noyau.
   Attendu par irq0_isr (popa, nr/err, puis iret) pour lancer ces taches
   pour la premiere fois
*/
void init_task_contexts(void) {
  for (int i = 0; i < NB_TASKS; i++) {
    int_ctx_t *c = (int_ctx_t *)(tasks[i].kstack_top - sizeof(int_ctx_t));

    memset(c, 0, sizeof(*c));
    c->eip.raw = tasks[i].entry;
    c->cs.raw = SEL_UCODE;
    c->eflags.raw = 0x202; /* IF=1 pour accepter les interruptions d'horloge */
    c->esp.raw = tasks[i].ustack_top;
    c->ss.raw = SEL_UDATA;
    tasks[i].kesp = (uint32_t)c;
  }
}
