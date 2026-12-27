/* GPLv2 (c) Airbus */
#include "interrupts.h"
#include "paging.h"
#include "segmentation.h"
#include "tasks.h"
#include <pic.h>

void tp() {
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

  disable_all_ints_except_clock();
  // le noyau est prêt, on peut activer les interruptions
  enable_interrupts();

  while (1)
    // instruction halt (veille jusqu'à la prochaine interruption donc irq0)
    // on n'y revient donc plus après la premiere bascule
    asm volatile("hlt");
}
