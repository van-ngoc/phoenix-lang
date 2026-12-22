#include "vm.h"
#include "bytecode.h"
#include <stdio.h>
#include <stdlib.h>

// Signature magique : "PHX1" en hexadécimal
#define MAGIC_NUMBER 0x50485831

typedef struct {
    uint32_t magic;
    uint32_t code_size;
    uint32_t entry_point;
} PHX_Header;

struct Header {
    uint32_t magic;
    uint32_t code_size;
    uint32_t entry_point;
} header;

//fread(&header, sizeof(struct Header), 1, file);
//if (header.magic != 0x584850) { // <--- C'est ici que ça bloque
//    printf("Erreur : Format binaire invalide.\n");
//    return false;
//}

bool vm_load(VMState *vm, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    
    // Vérification du Magic Number "PHX1" (0x50485831)
    uint32_t magic;
    fread(&magic, sizeof(uint32_t), 1, f);
    if (magic != 0x50485831) { fclose(f); return false; }
    
    // Lecture de la taille et allocation du segment
    uint32_t size;
    fread(&size, sizeof(uint32_t), 1, f);
    vm->code_seg = malloc(size * sizeof(uint32_t));
    fread(vm->code_seg, sizeof(uint32_t), size, f);
    vm->code_len = size;
    
    fclose(f);
    return true;
}

bool vm_load_binary(VMState *state, const char *filename) {
    FILE *file = fopen(filename, "rb");
    if (!file) return false;

    // 1. Lecture et vérification du Header
    PHX_Header header;
    fread(&header, sizeof(PHX_Header), 1, file);

    if (header.magic != MAGIC_NUMBER) {
        printf("Erreur : Format binaire invalide.\n");
        fclose(file);
        return false;
    }

    // 2. Allocation mémoire pour le segment de code
    state->code_size = header.code_size;
    state->code_segment = (uint32_t *)malloc(header.code_size * sizeof(uint32_t));
    
    // 3. Chargement du code en mémoire
    fread(state->code_segment, sizeof(uint32_t), header.code_size, file);
    
    // 4. Initialisation du pointeur d'instruction
    state->rip = header.entry_point;
    state->running = true;

    fclose(file);
    return true;
}
