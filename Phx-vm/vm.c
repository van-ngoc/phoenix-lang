#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "vm.h"

static void ai_process(const char* text) {
    if (text) {
        printf("VM: AI process -> %s\n", text);
    }
}

void vm_run(VMState *vm) {
    if (!vm) return;
    size_t max_instrs = sizeof(vm->memory) / sizeof(Instruction);
    size_t ip = 0;

    while (ip < max_instrs) {
        Instruction instr;
        memcpy(&instr, vm->memory + ip * sizeof(Instruction), sizeof(Instruction));
        ip++;

        switch (instr.opcode) {
            case 0x01: // OP_CONST
                if (vm->sp < 256) {
                    vm->stack[vm->sp++] = instr.arg;
                }
                break;

            case 0x20: { // create_window
                if (vm->sp >= 2) {
                    int height = (int)vm->stack[--vm->sp];
                    int width = (int)vm->stack[--vm->sp];
                    printf("VM: Création fenêtre %dx%d\n", width, height);
                }
                break;
            }

            case 0x21: // create_panel
                printf("VM: Création du panneau\n");
                break;

            case 0x22: // create_button
                printf("VM: Bouton créé\n");
                break;

            case 0x30: { // OP_AI_PROCESS
                if (instr.arg >= 0 && (size_t)instr.arg < sizeof(vm->memory)) {
                    const char* text_ptr = (const char*)&vm->memory[instr.arg];
                    ai_process(text_ptr);
                }
                break;
            }

            case 0x00: // OP_HALT
                return;

            default:
                printf("ERREUR: Opcode inconnu 0x%X\n", instr.opcode);
                return;
        }
    }
}

#ifdef PHX_VM_STANDALONE
int main(void) {
    VMState vm;
    memset(&vm, 0, sizeof(vm));
    FILE *f = fopen("app.bin", "rb");
    if (!f) {
        perror("Erreur ouverture app.bin");
        return 1;
    }
    size_t n = fread(vm.memory, 1, sizeof(vm.memory), f);
    fclose(f);
    if (n == 0) {
        return 1;
    }
    vm_run(&vm);
    return 0;
}
#endif

int32_t fetch_int32(VMState *vm) {
    if (!vm || vm->ip + 4 > sizeof(vm->memory)) return 0;
    // Lecture Big-Endian
    uint32_t val = ((uint32_t)vm->memory[vm->ip] << 24) |
                   ((uint32_t)vm->memory[vm->ip + 1] << 16) |
                   ((uint32_t)vm->memory[vm->ip + 2] << 8) |
                   ((uint32_t)vm->memory[vm->ip + 3]);
    vm->ip += 4;
    return (int32_t)val;
}
