#ifndef VM_H
#define VM_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

// 1. D'abord la structure
typedef struct {
    uint32_t registers[8];
    uint32_t stack[1024];
    uint32_t pc;           // Parfois appelé 'rip' dans votre code
    uint32_t rip;          // Ajouté pour corriger l'erreur
    uint32_t code_len;     // Ajouté
    uint32_t code_size;    // Ajouté
    uint32_t* code_seg;    // Ajouté
    uint32_t* code_segment;// Alias possible
    uint32_t last_error;
    uint32_t err_code;     // Ajouté
    int32_t sp; // Stack Pointer
    FILE *file; // Pointeur de fichier
    bool halt;
    bool running;          // Ajouté
} VMState;

// 2. Ensuite les prototypes qui utilisent VMState
uint8_t vm_fetch_opcode(VMState* state);
uint32_t vm_fetch_operand(VMState* state);
void vm_stack_push(VMState *state, uint32_t value);
void vm_handle_syscall(VMState* state);
void vm_trigger_error(VMState* state, int error_code);
bool vm_stack_overflow(VMState* state);
// Prototypes du chargeur (loader.c)
bool vm_load(VMState *vm, const char *path);
bool vm_load_binary(VMState *state, const char *filename);

// AJOUTEZ CETTE LIGNE :
void vm_execute(VMState* vm);

#endif
