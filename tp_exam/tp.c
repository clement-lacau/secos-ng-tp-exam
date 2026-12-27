/* GPLv2 (c) Airbus */
#include <debug.h>
#include <intr.h>
#include <pagemem.h>
#include <cr.h>
#include <segmem.h>
#include <string.h>
#include <pic.h>
#include "segmentation.h"
#include "tasks.h"
#include "interrupts.h"
#include "paging.h"
#include "userspace.h"

static void init_tasks(void)
{
   tasks[0] = (task_t){ .pgd = pgd_t1, .entry = (uint32_t)user1,
                        .ustack_top  = (uint32_t)__user1_stack_top__,
                        .kstack_top  = (uint32_t)__kstack1_top__,
                        .shared_virt = T1_SHARED_VIRT };
   tasks[1] = (task_t){ .pgd = pgd_t2, .entry = (uint32_t)user2,
                        .ustack_top  = (uint32_t)__user2_stack_top__,
                        .kstack_top  = (uint32_t)__kstack2_top__,
                        .shared_virt = T2_SHARED_VIRT };
}



/* 
   Contexte initial de chaque tache, au sommet de sa pile noyau.
   Attendu par irq0_isr (popa, nr/err, puis iret) pour lancer ces taches 
   pour la premiere fois
   */
static void init_task_contexts(void)
{
   for (int i = 0; i < NB_TASKS; i++) {
      int_ctx_t *c = (int_ctx_t *)(tasks[i].kstack_top - sizeof(int_ctx_t));

      memset(c, 0, sizeof(*c));
      c->eip.raw    = tasks[i].entry;
      c->cs.raw     = SEL_UCODE;
      c->eflags.raw = 0x202;              /* IF=1 pour accepter les interruptions d'horloge */
      c->esp.raw    = tasks[i].ustack_top;
      c->ss.raw     = SEL_UDATA;
      tasks[i].kesp = (uint32_t)c;
   }
}


void tp()
{
   init_tasks();
   init_paging();
   init_tss();
   init_segmentation();
   set_tss_task_esp(tasks[0].kstack_top);
   init_idt();
   init_task_contexts();

   // Selecteurs data flat en ring 3 (base 0), l'isolation vient de la pagination
   // SS reste sur la pile noyau.
   set_ds(SEL_UDATA);
   set_es(SEL_UDATA);
   set_fs(SEL_UDATA);
   set_gs(SEL_UDATA);

   // masque PIC (transmission interruptions), seul le bit 0 (horloge) passe
   out(0xFE, PIC_IMR(PIC1));
   out(0xFF, PIC_IMR(PIC2));
   // le noyau est prêt, on peut activer les interruptions 
   asm volatile ("sti");

   while (1)
      // instruction halt (veille jusqu'à la prochaine interruption donc irq0)
      // on n'y revient donc plus après la premiere bascule
      asm volatile ("hlt");
}