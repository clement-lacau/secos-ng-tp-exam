#ifndef __PAGING_H__
#define __PAGING_H__

// Ces symboles viennent de utils/linker.lds
extern char __kstack1_top__[], __kstack1_bot__[], __kstack2_top__[],
    __kstack2_bot__[];
extern char __user1_start__[], __user1_stack_bot__[], __user1_stack_top__[];
extern char __user2_start__[], __user2_stack_bot__[], __user2_stack_top__[];

// Cartographie
#define SHARED_PHYS 0xC00000     // page partagée (physique)
#define T1_SHARED_VIRT 0x1000000 // vue de T1 (PDE 4)
#define T2_SHARED_VIRT 0x1400000 // vue de T2 (PDE 5)

#endif
