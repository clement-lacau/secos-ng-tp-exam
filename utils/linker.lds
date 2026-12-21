/* GPLv2 (c) Airbus */
OUTPUT_FORMAT("elf32-i386","elf32-i386","elf32-i386");
OUTPUT_ARCH("i386")

ENTRY(entry)

PHDRS
{
   phboot  PT_LOAD FLAGS (7);
   phstack PT_LOAD FLAGS (6);
   phsetup PT_LOAD FLAGS (7);
   phuser1  PT_LOAD FLAGS (7);   /* tâche 1 : code + pile user   */
   phuser2  PT_LOAD FLAGS (7);   /* tâche 2 : code + pile user   */
   phshared PT_LOAD FLAGS (6);   /* page partagée (RW)           */
}

SECTIONS
{
   /* NOYAU : 0x300000 -> 0x400000 (exclus) */
   . = 0x300000;
   .mbh      : { KEEP(*(.mbh)) . = ALIGN(4);     } : phboot
   .stack    : { KEEP(*(.stack))                 } : phstack

   __kernel_start__ = .;

   .idt_jmp  : { KEEP(*(.idt_jmp))               } : phsetup
   .text     : { *(.text .text.*)                } : phsetup
   .rodata   : { *(.rodata .rodata.*)            } : phsetup
   .data     : { *(.data .data.*)                } : phsetup

   /* Piles noyau des tâches (4 KB chacune, alignées page) */
   .kstacks ALIGN(4096) : {
      . += 4096;
      __kstack1_bot__ = .;  . += 4096;  __kstack1_top__ = .;
      . += 4096;
      __kstack2_bot__ = .;  . += 4096;  __kstack2_top__ = .;
   } : phsetup

   /* Tables de pages (PGD/PTB) */
   .bss      : { *(.bss .bss.* COMMON)           } : phsetup
   /DISCARD/ : { *(.note* .indent .comment)      } : phsetup

   __kernel_end__ = .;

   /* TÂCHE 1 : 0x400000 (PDE 1) */
   . = 0x400000;
   .user1 ALIGN(4096) : {
      __user1_start__ = .;
      KEEP(*(.user1))
      . = __user1_start__ + 4096;   /* borne la section à 1 page (4 Ko) pour coller au mapping simple de la PTB */
      __user1_end__ = .;
   } : phuser1
   .user1_stack ALIGN(4096) : {
      __user1_stack_bot__ = .;  . += 4096;  __user1_stack_top__ = .;
   } : phuser1

   /* TÂCHE 2 : 0x800000 (PDE 2) */
   . = 0x800000;
   .user2 ALIGN(4096) : {
      __user2_start__ = .;
      KEEP(*(.user2))
      . = __user2_start__ + 4096;   /* borne la section à 1 page (4 Ko) pour coller au mapping simple de la PTB */
      __user2_end__ = .;
   } : phuser2
   .user2_stack ALIGN(4096) : {
      __user2_stack_bot__ = .;  . += 4096;  __user2_stack_top__ = .;
   } : phuser2

   /* PAGE PARTAGÉE (physique) : 0xC00000 (PDE 3) */
   . = 0xC00000;
   .shared ALIGN(4096) : {
      __shared_start__ = .;  . += 4096;  __shared_end__ = .;
   } : phshared
}