#include "paging.h"
#include <types.h>

// Les deux tâches : code dans .user1 / .user2 (utils/linker.lds)
__attribute__((section(".user1"))) void user1(void) {
  volatile uint32_t *counter = (volatile uint32_t *)
      T1_SHARED_VIRT; // volatile: pour éviter les optimisations de gcc
  while (1)
    (*counter)++;
}

/*
   always_inline : garde le code de int $0x80 dans user2 (section .user2),
   pas de call vers une fonction hors de la zone user. Pointeur passé dans EAX.
   (sans ça, GCC met la fonction côté noyau et le call depuis user2 fait un
   page fault en mode user)
*/
static inline __attribute__((always_inline)) void
sys_counter(uint32_t *counter) {
  asm volatile("int $0x80" ::"a"(counter) : "memory");
}

__attribute__((section(".user2"))) void user2(void) {
  // test d'un pointeur noyau qui doit être refusé par le syscall
  sys_counter((uint32_t *)0x300000);
  // attendu : SYSCALL: pointeur refuse (0x300000)

  while (1) {
    sys_counter((uint32_t *)T2_SHARED_VIRT);
    for (volatile uint32_t i = 0; i < 50000000; i++)
      ; // (facultatif) ralentit l'affichage
  }
}
