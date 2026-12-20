#ifndef __SEGMENTATION_H__
#define __SEGMENTATION_H__

#include <segmem.h>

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

/* Met à jour l'esp de la pile noyau correspondant à la tâche en cours */
void set_tss_task_esp(uint32_t esp);

/* Initialise la TSS et son entrée dans la GDT.
 * Ne précise pas la pile noyau de la tâche en cours, il faut appeler set_tss_task_esp()
 */
void init_tss(void);

/* Charge la GDT dans le GDTR et recharge tous les registres de segments données noyau */
void init_segmentation(void);

#endif
