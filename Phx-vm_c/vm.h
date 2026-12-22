#ifndef VM_H
#define VM_H
// 1. DÉFINIR LA CONSTANTE D'ABORD
#define MAX_MEMORY 4096

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

#include "../compiler/compiler.h" // Importez la définition unique

// 1. D'abord la structure

// Dans Phx-vm/vm.h

// Utilisez __attribute__((packed)) pour garantir que la struct fait exactement 8 octets
typedef struct __attribute__((packed)) {
    uint32_t opcode;
    int32_t  arg;
} Instruction;

typedef struct {
//    unsigned char memory[MAX_MEMORY]; // La mémoire brute de la VM
//    vm.ip = 0;
//    vm.sp = -1; // La pile commence avant 0
    
    unsigned char memory[8192]; // Votre arène RAM
    uint32_t registers[8];
//    uint32_t stack[1024];
    long stack[256];            // La pile d'exécution
    uint32_t pc;           // Parfois appelé 'rip' dans votre code
    uint32_t rip;          // Ajouté pour corriger l'erreur
    uint32_t code_len;     // Ajouté
    uint32_t code_size;    // Ajouté
    uint32_t* code_seg;    // Ajouté
    uint32_t* code_segment;// Alias possible
    uint32_t last_error;
    uint32_t err_code;     // Ajouté
    uint32_t sp;
    uint32_t ip;                     // Instruction Pointer (au lieu de rip)
    
//    int32_t sp; // Stack Pointer
    FILE *file; // Pointeur de fichier
    bool halt;
    bool running;          // Ajouté
    SovereignHeader header;
} VMState;

// 2. Ensuite les prototypes qui utilisent VMState
int32_t fetch_int32(VMState *vm);
uint8_t vm_fetch_opcode(VMState *state);
int32_t vm_fetch_operand(VMState *state);
void vm_stack_push(VMState *state, int32_t value);
bool vm_load_binary(VMState *vm, const char *filename); // Ajoutez ceci pour main.c


// AJOUTEZ CETTE LIGNE :
void vm_run(VMState* vm);
bool vm_load_binary(VMState *vm, const char *filename);

#endif
