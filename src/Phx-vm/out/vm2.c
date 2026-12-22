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

// Cycle principal de la VM : Fetch-Decode-Execute
void vm_run(VMState *state) {
    while (state->running) {
        // 1. FETCH : Récupérer l'opcode via le Program Counter (RIP virtuel)
        uint32_t opcode = vm_fetch_opcode(state);
        printf("DEBUG: Exécution de l'opcode 0x%02X\n", opcode); // <-- Trace
        printf("Opcode %02X lu. Pile (SP:%d) = %d\n", opcode, state->sp, state->stack[state->sp]);

        // 2. DECODE & EXECUTE : Brancher vers la logique appropriée
        switch (opcode) {
            case OP_PUSH:
                vm_stack_push(state, vm_fetch_operand(state));
                break;
            case OP_CALL_SYS:
                // Appel au module syscall.c
                vm_handle_syscall(state);
                break;
            case OP_HALT:
                state->running = false;
                break;
            case 0x20: // PRINT
                printf("Sortie VM : %d\n", stack_pop(state));
                break;
            case 0x20: // PRINT
                printf("Sortie VM : %d\n", vm_stack_pop(state));
                break;
            // Dans votre boucle switch (opcode) de vm_execute
            case 0x20: // PRINT
                printf("Résultat : %d\n", state->stack[state->sp]);
                break;
            case 0x20: // PRINT
                // Affiche la valeur au sommet de la pile
                printf("Résultat : %d\n", state->stack[state->sp]);
                break;
            default:
                // Conformité ABI : En cas d'instruction inconnue, 
                // on renvoie ERR_INVALID_OPCODE (Code 8)
                printf("DEBUG: Opcode inconnu lu : 0x%02X\n", opcode);
                vm_trigger_error(state, ERR_INVALID_OPCODE);
                
                break;
        }
        
        // 3. Vérification de sécurité (Memory Safety Check)
        // Vérifie que le stack pointer n'a pas débordé (Code 9)
        if (vm_stack_overflow(state)) {
            vm_trigger_error(state, ERR_STACK_OVERFLOW);
        }
    }
}

void vm_execute(VMState *vm) {
    while (!vm->halt && vm->rip < vm->code_len) {
        uint32_t instr = vm->code_seg[vm->rip++];
        uint8_t opcode = instr & 0xFF;
        
        switch (opcode) {
            case OP_PUSH: /* Logique de push */ break;
            case OP_SYSCALL: vm_handle_syscall(vm); break;
            case OP_HALT: vm->halt = true; break;
            default: vm->err_code = 8; vm->halt = true; // ERR_INVALID_OPCODE
        }
    }
}
