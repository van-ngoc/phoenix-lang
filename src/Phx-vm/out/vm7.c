#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include "vm.h" // Assurez-vous d'avoir ce fichier avec la struct VMState

uint8_t vm_fetch_opcode(VMState *state) {
    uint8_t opcode;
    if (fread(&opcode, 1, 1, state->file) != 1) return 0xFF;
    return opcode;
}

int32_t vm_fetch_operand(VMState *state) {
    int32_t operand;
    fread(&operand, sizeof(int32_t), 1, state->file);
    return operand;
}

// Exemple de PUSH correct dans vm.c
void vm_stack_push(VMState *state, int32_t val) {
    if (state->sp < 255) { // Sécurité contre le débordement
        state->sp++;
        state->stack[++state->sp] = val;
    }
}

int32_t vm_stack_pop(VMState *state) {
    if (state->sp < 0) {
        printf("ERREUR: Stack Underflow !\n");
        exit(1);
    }
    return state->stack[state->sp--];
}

void vm_run(VMState *vm) {
    // Sauter manuellement les 12 octets du header
   // fseek(state->file, 12, SEEK_SET);

//    state->running = true;
//    while (state->running) {
    //    long pos = ftell(state->file); // Position actuelle dans le fichier
    while (vm->pc < MAX_MEMORY) {
        // 1. Fetch
        unsigned char opcode = vm->memory[vm->pc];
//        uint8_t opcode = vm_fetch_opcode(state);
        // 2. Utilisation de vm->pc pour incrémenter après le fetch
        vm->pc++;
        
      //  printf("DEBUG: [Pos %ld] Opcode lu : 0x%02X\n", pos, opcode);
        
        switch (opcode) {
            case 0x01: // PUSH
                {
                 //   int32_t val = vm_fetch_operand(vm);
              //      state->sp++; // On monte le pointeur D'ABORD
                //    state->stack[state->sp] = val; // On écrit la valeur
             //       vm_stack_push(state, val);
              //      int32_t val = vm->memory[vm->pc]; 
                    vm->pc++; // On avance après l'opérande
                    vm->sp++; 
                    vm->memory[vm->sp] = vm->memory[vm->pc++];
                 //   printf("DEBUG: PUSH %d\n", val);
                }
                break;
            case 0x02: // OUT
                printf("DEBUG: Sortie de la VM : %c\n", vm->memory[vm->sp]);
                vm->sp--;
                break;
            case 0x10: // ADD
                {
                    int32_t b = vm_stack_pop(vm);
                    int32_t a = vm_stack_pop(vm);
                    vm_stack_push(vm, a + b);
                }
                break;
            case 0x11: // SUB
                {
                    int32_t b = vm->stack[vm->sp--];
                    int32_t a = vm->stack[vm->sp--];
                    vm_stack_push(vm, a - b);
                }
                break;
            case 0x20: // PRINT
                int32_t target = vm_fetch_operand(vm);
                fseek(vm->file, target, SEEK_SET);
                printf("Resultat : %d\n", vm->stack[vm->sp]);
                break;
            case 0x21: // OUT (Affiche le caractère ASCII)
                {
                    char c = (char)vm->stack[vm->sp];
                //    printf("%c", c);
                    printf("%c", (char)vm->stack[vm->sp]);
                    // On décrémente le SP pour "dépiler"
                    vm->sp--;
                    break;
                }
            case 0x30: // JMP
                {
                    // On lit l'adresse de destination (opérande 4 octets)
                    int32_t addr = vm_fetch_operand(vm);
                    // On déplace le pointeur de fichier vers cette position
                    fseek(vm->file, addr, SEEK_SET);
                    printf("DEBUG: Saut vers l'adresse %d\n", addr);
                    break;
                }
            case 0x31: // JZ (Jump if Zero)
                {
                    int32_t addr = vm_fetch_operand(vm);
                    int32_t val = vm->stack[vm->sp--]; // On dépile pour tester
                    if (val == 0) {
                        fseek(vm->file, addr, SEEK_SET);
                    }
                    break;
                }
            case 0xFF: // HALT
            //    vm->running = false;
            //    return;
            //    break;
                printf("Exécution terminée.\n");
                exit(0); // Termine proprement
            default:
            //    vm->running = false;printf("ERREUR: Instruction invalide 0x%02X à l'adresse %d\n", opcode, vm->pc);
                return; // On arrête au lieu de crasher
           //     break;
        }
        vm->pc++;
    }
}
