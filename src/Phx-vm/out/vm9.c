#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "vm.h"

// Implémentation de la fonction d'exécution de la VM
void vm_run(VMState *vm) {
    bool running = true;
    while(running) {
        uint8_t op = vm->memory[vm->ip++]; // Fetch
        switch(op) { // Decode & Execute
            case 0x01: // OP_CONST
                vm->stack[++vm->sp] = fetch_int32(vm);
                break;
            case 0x70: // OP_PRINT_CHAR
                printf("%c", (char)vm->stack[vm->sp--]);
                break;
            case 0x00: // OP_HALT
                running = false;
                break;
        }
    }
}



int32_t fetch_int32(VMState *vm) {
    // Lecture Big-Endian (le plus simple pour une VM)
    int32_t val = (vm->memory[vm->ip] << 24) |
                  (vm->memory[vm->ip + 1] << 16) |
                  (vm->memory[vm->ip + 2] << 8) |
                  (vm->memory[vm->ip + 3]);
    vm->ip += 4;
    return val;
}
