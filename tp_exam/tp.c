/* GPLv2 (c) Airbus */
#include <debug.h>
#include <intr.h>
#include <pagemem.h>
#include <cr.h>
#include <segmem.h>
#include <string.h>
#include <pic.h>

// ces symboles viennent de utils/linker.lds
extern char __kstack1_top__[], __kstack1_bot__[], __kstack2_top__[], __kstack2_bot__[];
extern char __user1_start__[], __user1_stack_bot__[], __user1_stack_top__[];
extern char __user2_start__[], __user2_stack_bot__[], __user2_stack_top__[];

// Cartographie
#define SHARED_PHYS    0xC00000    // page partagée (physique)
#define T1_SHARED_VIRT 0x1000000   // vue de T1 (PDE 4)
#define T2_SHARED_VIRT 0x1400000   // vue de T2 (PDE 5)

// les tâches
typedef struct task {
   pde32_t  *pgd;          // son répertoire de pages (-> CR3)
   uint32_t  entry;        // user1 / user2
   uint32_t  ustack_top;   // sommet pile user (ESP initial en ring 3)
   uint32_t  kstack_top;   // sommet pile noyau (ESP0 de la TSS)
   uint32_t  shared_virt;  // où la tâche voit la page partagée
   uint32_t  kesp;         // ESP noyau sauvegardé pour le changement de contexte
} task_t;

#define NB_TASKS 2
static task_t tasks[NB_TASKS];
static task_t *current;      // tâche en cours d'exécution
static volatile uint32_t irq0_count = 0;

// Les deux tâches : code dans .user1 / .user2 (linker.lds)
__attribute__((section(".user1"))) void user1(void)
{
   volatile uint32_t *counter = (volatile uint32_t *)T1_SHARED_VIRT; // volatile: pour éviter les optimisations de gcc
   while (1)
      (*counter)++;
}

/*
   always_inline : garde le code de int $0x80 dans user2 (section .user2),
   pas de call vers une fonction hors de la zone user. Pointeur passé dans EAX.
   (sans ça, GCC met la fonction côté noyau et le call depuis user2 fait un
   page fault en mode user)
*/
static inline __attribute__((always_inline))
void sys_counter(uint32_t *counter)
{
   asm volatile ("int $0x80" :: "a"(counter) : "memory");
}

__attribute__((section(".user2"))) void user2(void)
{
   // test d'un pointeur noyau qui doit être refusé par le syscall
   sys_counter((uint32_t *)0x300000);
   // attendu : SYSCALL: pointeur refuse (0x300000)

   while (1) {
      sys_counter((uint32_t *)T2_SHARED_VIRT);
      for (volatile uint32_t i = 0; i < 50000000; i++);   // (facultatif) ralentit l'affichage
   }
}

/* 
   Tables de pages alignées sur 4 Ko (dans le .bss du noyau).
   pgd_krn sert juste au démarrage pour activer la pagination,
   ensuite chaque tâche a le sien (pgd_t1, pgd_t2). 
   */
#define PT_ALIGN __attribute__((aligned(4096)))

static pde32_t pgd_krn[1024] PT_ALIGN;
static pde32_t pgd_t1[1024]  PT_ALIGN;
static pde32_t pgd_t2[1024]  PT_ALIGN;

static pte32_t ptb_krn[1024]       PT_ALIGN;  /* 0x000000-0x3FFFFF, partagée */
static pte32_t ptb_t1_code[1024]   PT_ALIGN;  /* 0x400000 : code + pile T1   */
static pte32_t ptb_t1_shared[1024] PT_ALIGN;  /* 0x1000000 : page partagée   */
static pte32_t ptb_t2_code[1024]   PT_ALIGN;  /* 0x800000 : code + pile T2   */
static pte32_t ptb_t2_shared[1024] PT_ALIGN;  /* 0x1400000 : page partagée   */

// on mappe 'size' octets : virt -> phys dans la table ptb

static void map_range(pte32_t *ptb, uint32_t virt, uint32_t phys,
                      uint32_t size, uint32_t attr)
{
   for (uint32_t offset = 0; offset < size; offset += PAGE_SIZE)
      pg_set_entry(&ptb[pt32_get_idx(virt + offset)], attr, page_get_nr(phys + offset));
}

// PGD d'une tâche : noyau (supervisor) + sa zone user + page partagée
static void build_task_pgd(pde32_t *pgd, pte32_t *ptb_code, pte32_t *ptb_shared,
                           uint32_t code, uint32_t stack_bot, uint32_t shared_virt)
{
   memset(pgd, 0, PAGE_SIZE);
   memset(ptb_code, 0, PAGE_SIZE);
   memset(ptb_shared, 0, PAGE_SIZE);

   // PDE 0 : noyau, accessible en ring 0 uniquement (pas de PG_USR)
   pg_set_entry(&pgd[0], PG_KRN|PG_RW, page_get_nr(ptb_krn));

   // code user : lecture seule. Pile user : lecture/écriture.
   // PDE en RW, donc les PTE font le vrai filtre
   map_range(ptb_code, code, code, PAGE_SIZE, PG_USR|PG_RO);
   map_range(ptb_code, stack_bot, stack_bot, PAGE_SIZE, PG_USR|PG_RW);
   pg_set_entry(&pgd[pd32_get_idx(code)], PG_USR|PG_RW, page_get_nr(ptb_code));

   // page partagee : meme adresse physique, adresse virtuelle propre
   map_range(ptb_shared, shared_virt, SHARED_PHYS, PAGE_SIZE, PG_USR|PG_RW);
   pg_set_entry(&pgd[pd32_get_idx(shared_virt)], PG_USR|PG_RW, page_get_nr(ptb_shared));
}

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

static void init_paging(void)
{
   // PTB noyau : identity mapping de 0x000000 à 0x3FFFFF (supervisor)
   for (uint32_t i = 0; i < PTE32_PER_PT; i++)
      pg_set_entry(&ptb_krn[i], PG_KRN|PG_RW, i);
   
   pg_set_zero(&ptb_krn[0]);
   pg_set_zero(&ptb_krn[pt32_get_idx((uint32_t)__kstack1_bot__ - PAGE_SIZE)]);
   pg_set_zero(&ptb_krn[pt32_get_idx((uint32_t)__kstack2_bot__ - PAGE_SIZE)]);
   
   // PGD temporaire : contenant juste le noyau, le temps d'activer la pagination
   memset(pgd_krn, 0, PAGE_SIZE);
   pg_set_entry(&pgd_krn[0], PG_KRN|PG_RW, page_get_nr(ptb_krn));

   build_task_pgd(pgd_t1, ptb_t1_code, ptb_t1_shared, (uint32_t)__user1_start__,
                  (uint32_t)__user1_stack_bot__, T1_SHARED_VIRT);
   build_task_pgd(pgd_t2, ptb_t2_code, ptb_t2_shared, (uint32_t)__user2_start__,
                  (uint32_t)__user2_stack_bot__, T2_SHARED_VIRT);

   set_cr3((uint32_t)pgd_krn);
   set_cr0(get_cr0() | CR0_PG | CR0_WP);
}


/* 
	GDT & TSS :
		0: null
		1: code r0 (0x08) 
		2: data r0 (0x10)
		3: code r3 (0x1b) 
		4: data r3 (0x23) 
		5: TSS (0x28)
*/
#define SEL_KCODE gdt_krn_seg_sel(1)
#define SEL_KDATA gdt_krn_seg_sel(2)
#define SEL_UCODE gdt_usr_seg_sel(3)
#define SEL_UDATA gdt_usr_seg_sel(4)
#define SEL_TSS gdt_krn_seg_sel(5)

static tss_t TSS;

static seg_desc_t my_gdt[6] __attribute__((aligned(8))) = {
   { .p = 0 },
   { .limit_1 = 0xFFFF, .limit_2 = 0xF, .type = SEG_DESC_CODE_XR, 
     .s = 1, .dpl = SEG_SEL_KRN, .p = 1, .d = 1, .g = 1 },           // code r0
   { .limit_1 = 0xFFFF, .limit_2 = 0xF, .type = SEG_DESC_DATA_RW,
     .s = 1, .dpl = SEG_SEL_KRN, .p = 1, .d = 1, .g = 1 },           // data r0
   { .limit_1 = 0xFFFF, .limit_2 = 0xF, .type = SEG_DESC_CODE_XR,
     .s = 1, .dpl = SEG_SEL_USR, .p = 1, .d = 1, .g = 1 },           // code r3
   { .limit_1 = 0xFFFF, .limit_2 = 0xF, .type = SEG_DESC_DATA_RW,
     .s = 1, .dpl = SEG_SEL_USR, .p = 1, .d = 1, .g = 1 },           // data r3
   { .p = 0 }                                                        // TSS, remplie par init_gdt_tss()
};

static void init_gdt_tss(void)
{
   uint32_t base = (uint32_t)&TSS;

   TSS.s0.ss  = SEL_KDATA;
   TSS.s0.esp = tasks[0].kstack_top;   // mis à jour à chaque changement de tâche
   TSS.maps.addr = sizeof(TSS);

   my_gdt[5] = (seg_desc_t){
      .limit_1 = sizeof(TSS) - 1,
      .base_1  = base & 0xffff,
      .base_2  = (base >> 16) & 0xff,
      .base_3  = base >> 24,
      .type    = SEG_DESC_SYS_TSS_AVL_32,
      .s = 0, .dpl = 0, .p = 1, .g = 0
   };

   gdt_reg_t gdtr;
   gdtr.limit = sizeof(my_gdt) - 1;
   gdtr.desc  = my_gdt;
   set_gdtr(gdtr);

   set_cs(SEL_KCODE);
   set_ss(SEL_KDATA);
   set_ds(SEL_KDATA);
   set_es(SEL_KDATA);
   set_fs(SEL_KDATA);
   set_gs(SEL_KDATA);
   set_tr(SEL_TSS);
}


#define ASM_LOAD_SEGS(sel) \
   "   mov $"#sel ", %ax \n" \
   "   mov %ax, %ds      \n" \
   "   mov %ax, %es      \n" \
   "   mov %ax, %fs      \n" \
   "   mov %ax, %gs      \n"

// Appel système int 0x80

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
    ASM_LOAD_SEGS(0x10)
    "    mov %esp, %eax   \n"   // arg 1 (regparm donc dans eax) : (int_ctx_t*)
    "    call syscall_handler \n"
    ASM_LOAD_SEGS(0x23)
    "    popa             \n"
    "    add $8, %esp     \n"
    "    iret             \n");

void __regparm__(1) syscall_handler(int_ctx_t *ctx)
{
   uint32_t p  = ctx->gpr.eax.raw;            /* adresse virtuelle ring 3 */
   uint32_t lo = current->shared_virt;
   uint32_t hi = lo + PAGE_SIZE;

   // le pointeur référence un uint32_t sur la page partagée 
   // (aligné sur 4 octets, sans débordement).
   if (p < lo || p > hi - sizeof(uint32_t) || (p & 3)) {
      debug("SYSCALL: pointeur refuse (0x%x)\n", p);
      return;
   }

   /* on est encore sur le CR3 de la tâche appelante donc l'adresse virtuelle
      user est directement déréférençable par le noyau. */
   debug("compteur = %u (compteur irq0=%u)\n", *(volatile uint32_t *)p, irq0_count);
}


// Ordonnancement préemptif : irq0 (int 32)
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
    ASM_LOAD_SEGS(0x10)
    "    mov %esp, %eax   \n"  // arg 1 (regparm donc dans eax) : (int_ctx_t*)
    "    call irq0_handler\n"
    "    mov %eax, %esp   \n"  // bascule sur la pile noyau de la tâche suivante
    ASM_LOAD_SEGS(0x23)
    "    popa             \n"
    "    add $8, %esp     \n"
    "    iret             \n");

uint32_t __regparm__(1) irq0_handler(int_ctx_t *ctx)
{
   task_t *next;
   irq0_count++;
   pic_eoi(PIC1);  // acquitte IRQ0 pour débloquer les prochains ticks du timer

   if ((ctx->cs.raw & 3) == 0) { // (RPL de CS = 0)
      // on a interrompu le noyau
      if (current)
         return (uint32_t)ctx;   // cas imprévu (une tâche est en cours pourtant le RPL = 0) -> on reprend le noyau
      next = &tasks[0];          // 1er tick : on démarre T1         
   } else {
      // on a interrompu une tâche user : on sauve l'adresse de son contexte
      // (sommet de sa pile noyau), puis on prend l'autre tâche         
      current->kesp = (uint32_t)ctx;
      next = (current == &tasks[0]) ? &tasks[1] : &tasks[0];
   }

   current = next;
   TSS.s0.esp = next->kstack_top;         // pile noyau de la prochaine interruption
   set_cr3((uint32_t)next->pgd);          // son espace d'adressage                 
   return next->kesp;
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

static void init_idt(void)
{
   idt_reg_t idtr;
   get_idtr(idtr);
   build_int_desc(&idtr.desc[0x80], SEL_KCODE, (uint32_t)syscall_isr);
   idtr.desc[0x80].dpl = SEG_SEL_USR;   // franchissable depuis le ring 3 (DPL = 3)

   build_int_desc(&idtr.desc[32], SEL_KCODE, (uint32_t)irq0_isr);  // horloge
}


void tp()
{
   init_tasks();
   init_paging();
   init_gdt_tss();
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
      
   // on affiche un petit message afin de clarifier que c'est bien un test
   debug("test : user2 va envoyer un pointeur noyau (0x300000), le syscall doit le refuser\n");
   
   // le noyau est prêt, on peut activer les interruptions 
   asm volatile ("sti");

   while (1)
      // instruction halt (veille jusqu'à la prochaine interruption donc irq0)
      // on n'y revient donc plus après la premiere bascule
      asm volatile ("hlt");
}
