#ifndef VM_H
#define VM_H
//#ifndef PHX_STACK_SIZE
//#define PHX_STACK_SIZE 1024
//#endif

#include <stdint.h>
#include <stdbool.h>


#define PHX_REG_COUNT 16

// Définition de la taille de la pile (4Ko alignés)
#define STACK_SIZE 1024 

// Structure d'état de la VM (doit être compatible avec le mapping PHX1)
typedef struct {
    uint64_t rip;           // Pointeur d'instruction virtuel
    uint32_t regs[PHX_REG_COUNT];
   
    uint32_t registers[8]; // Registres généraux (R0-R15)
    uint32_t stack[1024]; 
    uint32_t pc;
    uint32_t rsp;           // Stack Pointer (index de pile)
    uint32_t err_code;      // ABI Error Code (0-17)
    bool     halt;
    uint32_t *code_seg;     // Segment .text (ReadOnly après chargement)
    uint32_t code_len;
    
    uint32_t last_error;    // Code d'erreur (0-17 selon ABI)
    bool running;           // État d'exécution
    
    // Pointeur vers le segment mémoire mappé par le Loader
    // Ajoutez les prototypes ici
    uint32_t vm_fetch_opcode(VMState* state);
    uint32_t *code_segment; 
    uint32_t code_size;
} VM_State;

// Fonctions exposées pour le cycle fetch-decode-execute
void vm_init(VM_State *vm, uint32_t *code, uint32_t len);
void vm_execute(VM_State *vm);

void vm_run(VM_State *state);
void vm_trigger_error(VM_State *state, uint32_t error_code);
bool vm_stack_overflow(VM_State *state);

#endif // VM_H
