#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "vm.h"

// Implémentation de la fonction d'exécution de la VM
void vm_run(VMState *vm) {
    printf("Exécution...\n");
    
    // Initialisation du stack pointer si nécessaire
    // Par convention, on utilise -1 pour pile vide
    vm->sp = -1; 

    while (1) {
        // 1. Fetch (Lecture)
        if (vm->pc >= MAX_MEMORY) {
            printf("ERREUR: Dépassement de mémoire (PC trop grand).\n");
            break;
        }

        unsigned char opcode = vm->memory[vm->pc];
        printf("DEBUG: Lecture opcode 0x%02X à l'adresse %d\n", opcode, vm->pc);
        vm->pc++;

        // 2. Decode & Execute
        switch (opcode) {
            case 0x01: // PUSH
                if (vm->sp >= MAX_MEMORY - 1) {
                    printf("ERREUR: Stack Overflow\n");
                    return;
                }
                vm->sp++;
                vm->memory[vm->sp] = vm->memory[vm->pc]; // On lit l'opérande
                vm->pc++; // On avance le PC après l'opérande
                printf("DEBUG: PUSH %d sur la pile (SP: %d)\n", vm->memory[vm->sp], vm->sp);
                break;

            case 0x02: // OUT
                if (vm->sp < 0) {
                    printf("ERREUR: Stack Underflow (OUT)\n");
                    return;
                }
                printf("Sortie: %c\n", (char)vm->memory[vm->sp]);
                vm->sp--;
                break;

            case 0xFF: // HALT
                printf("Exécution terminée.\n");
                return;

            default:
                printf("ERREUR: Instruction invalide 0x%02X à l'adresse %d\n", opcode, vm->pc - 1);
                return;
        }
    }
}
