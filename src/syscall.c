#include <stddef.h> // Pour NULL
#include <stdint.h>
#include "vm.h"
#include <stdbool.h>
#include "bytecode.h"
//#include "kernel_interface.h" // Interface noyau simulée

#define SUCCESS 0
#define ERR_ACCESS 4
#define ERR_OOM 5
#define ERR_INVALID_OPCODE 8

// Définitions minimales pour satisfaire le linker
//typedef int status_t kernel_write(uint32_t addr, uint32_t size) { return 0; }
typedef int status_t;
status_t kernel_write(uint32_t addr, uint32_t size) { (void)addr; (void)size; return 0; }

void* kernel_alloc(uint32_t size) { (void)size; return NULL; }

// Ajouter dans syscall.c pour satisfaire le compilateur
typedef int status_t;
#define SUCCESS 0
extern status_t kernel_write(uint32_t addr, uint32_t size);
extern void* kernel_alloc(uint32_t size);

void vm_handle_syscall(VMState *state) {
    // L'ID du syscall est attendu dans le registre R0 par convention ABI
    uint32_t syscall_id = state->registers[0];
    
    // Récupération des arguments (R1 à R3)
    uint32_t arg0 = state->registers[1];
    uint32_t arg1 = state->registers[2];

    switch (syscall_id) {
        case SYS_WRITE:
            // Appel au driver de sortie du noyau
            if (kernel_write(arg0, arg1) != SUCCESS) {
                state->last_error = ERR_ACCESS; // Code 4
            }
            break;

        case SYS_ALLOC:
            // Appel à l'allocateur mémoire du noyau
            uint32_t* ptr = kernel_alloc(arg0);
            if (ptr == NULL) {
                state->last_error = ERR_OOM; // Code 5
            } else {
               // state->registers[0] = (uint32_t)ptr; // Retourne l'adresse en R0
                state->registers[0] = (uint32_t)(uintptr_t)ptr;
           }
            break;

        case SYS_EXIT:
            state->running = false;
            break;

        default:
            // Conformité ABI : Tout syscall inconnu est une faute logique
            state->last_error = ERR_INVALID_OPCODE; // Code 8
            break;
    }
}
