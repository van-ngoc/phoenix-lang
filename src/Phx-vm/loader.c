#include <stdio.h>
#include <string.h>
#include "vm.h" // C'est ici que se trouve VMState et MAX_MEMORY

// Taille réelle du header souverain (276 octets)
#define HEADER_SIZE 276

void load_program(FILE* f) {
    if (!f) return;
    // Se positionner exactement au début du bytecode
    if (fseek(f, HEADER_SIZE, SEEK_SET) != 0) {
        perror("Erreur lors du fseek");
        return;
    }

    // Lire les instructions
    unsigned char instructions[4];
    size_t read = fread(instructions, 1, 4, f);

    if (read == 4) {
        printf("DEBUG: Bytecode lu avec succès : %02x %02x %02x %02x\n",
               instructions[0], instructions[1], instructions[2],
               instructions[3]);
    }
}

bool vm_load_binary(VMState *vm, const char *filename) {
    if (!vm || !filename) return false;
    FILE *f = fopen(filename, "rb");
    if (!f) return false;

    size_t header_size = sizeof(SovereignHeader);

    // Déplacement précis après le header souverain
    if (fseek(f, (long)header_size, SEEK_SET) != 0) {
        perror("Erreur seek");
        fclose(f);
        return false;
    }

    size_t bytes_read = fread(vm->memory, 1, 4, f);
    fclose(f);
    if (bytes_read != 4) {
        printf("Erreur : impossible de lire 4 octets.\n");
        return false;
    }

    printf("DEBUG: Header ignoré (%zu octets). Bytecode lu: %zu octets.\n",
           header_size, bytes_read);
    printf("DEBUG : Instructions lues depuis le fichier : [%02x] [%02x] [%02x] [%02x]\n",
           vm->memory[0], vm->memory[1], vm->memory[2], vm->memory[3]);

    vm->pc = 0;
    vm->ip = 0;
    return true;
}

