#include <debug.h>
#include <intr.h>
#include <pagemem.h>
#include <cr.h>
#include <segmem.h>
#include <pic.h>
#include "segmentation.h"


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

inline void set_tss_task_esp(uint32_t esp) {
  TSS.s0.esp = esp;
}

void init_segmentation(void) {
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

// TODO why TSS loaded dynamically?
void init_tss(void) {
   uint32_t base = (uint32_t)&TSS;

   TSS.s0.ss  = SEL_KDATA;
   // TSS.s0.esp = tasks[0].kstack_top;   // mis à jour à chaque changement de tâche
   TSS.maps.addr = sizeof(TSS);

   my_gdt[5] = (seg_desc_t){
      .limit_1 = sizeof(TSS) - 1,
      .base_1  = base & 0xffff,
      .base_2  = (base >> 16) & 0xff,
      .base_3  = base >> 24,
      .type    = SEG_DESC_SYS_TSS_AVL_32,
      .s = 0, .dpl = 0, .p = 1, .g = 0
   };
}
