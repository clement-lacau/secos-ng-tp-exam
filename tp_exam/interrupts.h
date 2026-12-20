#ifndef __INTERRUPTS_H__
#define __INTERRUPTS_H__

/* Configure deux interruptions:
 * - irq0 / int 32 : change la tâche en cours
 * - int 0x80 : appel système permettant l'affichage d'un entier dans la mémoire
 * partagée des tâches
 */
void init_idt(void);

void disable_all_ints_except_clock(void);

#define enable_interrupts() asm volatile("sti")

#endif
