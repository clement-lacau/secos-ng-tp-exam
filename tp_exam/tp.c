/* GPLv2 (c) Airbus */
#include "interrupts.h"
#include "paging.h"
#include "segmentation.h"
#include "tasks.h"
#include <debug.h>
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

  // Clarifier que le premier appel de user2() à sys_counter() est
  // intentionnellement illégal pour tester l'appel système
  debug("test : user2 va envoyer un pointeur noyau (0x300000), le syscall doit "
        "le refuser\n");

  disable_all_ints_except_clock();
  // le noyau est prêt, on peut activer les interruptions
  enable_interrupts();

  while (1)
    // instruction halt (veille jusqu'à la prochaine interruption donc irq0)
    // on n'y revient donc plus après la premiere bascule
    asm volatile("hlt");
}
