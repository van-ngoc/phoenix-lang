#include "vm.h"
#include "bytecode.h"
#include "syscall.h"


// Déclarations manquantes (si elles ne sont pas dans vm.h)
//uint32_t vm_fetch_opcode(VMState* state);
//uint32_t vm_fetch_operand(VMState* state);
//void vm_stack_push(VMState* state, uint32_t value);
// Définitions minimales pour satisfaire le linker
uint32_t vm_fetch_opcode(VMState* state) { return 0; }
uint32_t vm_fetch_operand(VMState* state) { return 0; }
void vm_stack_push(VMState* state, uint32_t value) {}
bool vm_stack_overflow(VMState* state) { return false; }
void vm_trigger_error(VMState* state, int err) { state->halt = true; }
void vm_handle_syscall(VMState* state);
void vm_trigger_error(VMState* state, int error_code);

bool vm_stack_overflow(VMState* state);


uint8_t vm_fetch_opcode(VMState *state) {
    uint8_t opcode;
    fread(&opcode, 1, 1, state->file);
    return opcode;
}

void vm_execute(VMState *state) {
    printf("DEBUG: Démarrage de l'exécution...\n");
    state->running = true;
    while (state->running) {
        uint8_t opcode = vm_fetch_opcode(state); // Assurez-vous d'avoir cette fonction
        
        printf("DEBUG: Opcode lu = 0x%02X\n", opcode); // TRACE IMPORTANTE
        fflush(stdout);
        
        switch (opcode) {
            case 0x01: // PUSH
                // ... votre logique PUSH ...           
                vm_stack_push(state, vm_fetch_operand(state));
                printf("DEBUG: PUSH exécuté\n");
                break;
            case 0x10: // ADD
                {
                    int32_t b = vm_stack_pop(state);
                    int32_t a = vm_stack_pop(state);
                    vm_stack_push(state, a + b);
                    printf("DEBUG: ADD exécuté (%d + %d = %d)\n", a, b, a + b);
                }
                break;
            case 0x20: // PRINT
                // Affiche la valeur et force le vidage du tampon
                printf("DEBUG: Valeur en haut de la pile (index %d) : %d\n", state->sp, state->stack[state->sp]);
            //    fflush(stdout); 
                break;
            case 0xFF: // HALT
                printf("DEBUG: HALT atteint.\n");
                state->running = false;
                break;
            default:
                printf("ERREUR: Opcode inconnu 0x%02X\n", opcode);
                state->running = false;
                break;
        }
    }
}
