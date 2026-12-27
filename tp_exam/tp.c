/* GPLv2 (c) Airbus */
#include <debug.h>
#include <intr.h>
#include <pagemem.h>
#include <cr.h>
#include <segmem.h>
#include <pic.h>
#include "segmentation.h"
#include "tasks.h"
#include "interrupts.h"
#include "paging.h"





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