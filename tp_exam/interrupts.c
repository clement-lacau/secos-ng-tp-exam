#include <debug.h>
#include <intr.h>
#include <pagemem.h>
#include <cr.h>
#include <segmem.h>
#include <pic.h>
#include "tasks.h"
#include "segmentation.h"

/* Utilitaire pour recharger tous les segments de données */
#define ASM_LOAD_SEGS(sel) \
   "   mov $"#sel ", %ax \n" \
   "   mov %ax, %ds      \n" \
   "   mov %ax, %es      \n" \
   "   mov %ax, %fs      \n" \
   "   mov %ax, %gs      \n"


/****** Ordonnancement préemptif irq0 (int 32) *******/

/* Combien de fois l'irq0 a été déclenchée */
static volatile uint32_t irq0_count = 0;

uint32_t __regparm__(1) irq0_handler(int_ctx_t *ctx);
void irq0_isr(void);

/*
   Meme disposition que syscall_isr, mais le handler renvoie dans EAX
   l'ESP à restaurer : celui de la tâche suivante.
*/
asm(".text\n"
    ".globl irq0_isr\n"
    "irq0_isr:\n"
    "    pushl $-1        \n"  // comme pour syscall, faux code d'erreur
    "    pushl $32        \n"  // numero d'interruption, 32
    "    pusha            \n"
    ASM_LOAD_SEGS(0x10) // SEL_KDATA
    "    mov %esp, %eax   \n"  // arg 1 (regparm donc dans eax) : (int_ctx_t*)
    "    call irq0_handler\n"
    "    mov %eax, %esp   \n"  // bascule sur la pile noyau de la tâche suivante
    ASM_LOAD_SEGS(0x23) // SEL_UDATA
    "    popa             \n"
    "    add $8, %esp     \n"
    "    iret             \n");

uint32_t __regparm__(1) irq0_handler(int_ctx_t *ctx) {
   task_t *next;
   irq0_count++;
   pic_eoi(PIC1);  // acquitte IRQ0 pour débloquer les prochains ticks du timer

   if ((ctx->cs.raw & 3) == 0) { // (RPL de CS = 0)
      // on a interrompu le noyau
      if (current_task)
         return (uint32_t)ctx;   // cas imprévu (une tâche est en cours pourtant le RPL = 0) -> on reprend le noyau
      next = &tasks[0];          // 1er tick : on démarre T1
   } else {
      // on a interrompu une tâche user : on sauve l'adresse de son contexte
      // (sommet de sa pile noyau), puis on prend l'autre tâche
      current_task->kesp = (uint32_t)ctx;
      next = (current_task == &tasks[0]) ? &tasks[1] : &tasks[0];
   }

   current_task = next;
   set_tss_task_esp(next->kstack_top);    // pile noyau de la prochaine interruption
   set_cr3((uint32_t)next->pgd);          // son espace d'adressage
   return next->kesp;
}


/****** Appel système (int 0x80) *******/

// regparm = 1er argument dans eax, pas la pile
void __regparm__(1) syscall_handler(int_ctx_t *ctx);
void syscall_isr(void);

/*
   On reproduit la disposition de int_ctx_t (err, nr, puis pusha),
   comme le fait idt_common dans kernel/core/idt.s
*/
asm(".text\n"
    ".globl syscall_isr\n"
    "syscall_isr:\n"
    "    pushl $-1        \n"   // faux code d'erreur, pour avoir le meme post traitement add $8, %esp dans irq0_isr
    "    pushl $0x80      \n"   // numéro d'interruption
    "    pusha            \n"
    ASM_LOAD_SEGS(0x10) // SEL_KDATA
    "    mov %esp, %eax   \n"   // arg 1 (regparm donc dans eax) : (int_ctx_t*)
    "    call syscall_handler \n"
    ASM_LOAD_SEGS(0x23) // SEL_UDATA
    "    popa             \n"
    "    add $8, %esp     \n"
    "    iret             \n");

void __regparm__(1) syscall_handler(int_ctx_t *ctx) {
   uint32_t p  = ctx->gpr.eax.raw;            /* adresse virtuelle ring 3 */
   uint32_t lo = current_task->shared_virt;
   uint32_t hi = lo + PAGE_SIZE;

   // le pointeur référence un uint32_t sur la page partagée
   // (aligné sur 4 octets, sans débordement).
   if (p < lo || p > hi - sizeof(uint32_t) || (p & 3)) {
      debug("[TEST] - SUCCESS, syscall: pointeur refuse (0x%x)\n", p);
      return;
   }

   /* on est encore sur le CR3 de la tâche appelante donc l'adresse virtuelle
      user est directement déréférençable par le noyau. */
   debug("compteur = %u (compteur irq0=%u)\n", *(volatile uint32_t *)p, irq0_count);
}

void init_idt(void) {
   idt_reg_t idtr;
   get_idtr(idtr);
   build_int_desc(&idtr.desc[0x80], SEL_KCODE, (uint32_t)syscall_isr);
   idtr.desc[0x80].dpl = SEG_SEL_USR;   // franchissable depuis le ring 3 (DPL = 3)

   build_int_desc(&idtr.desc[32], SEL_KCODE, (uint32_t)irq0_isr);  // horloge
}

void disable_all_ints_except_clock(void) {
  // masque PIC (transmission interruptions), seul le bit 0 (horloge) passe
  out(0xFE, PIC_IMR(PIC1));
  out(0xFF, PIC_IMR(PIC2));
}
