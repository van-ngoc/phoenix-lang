#include "vm.h"
#include <stdio.h>
#include <stdlib.h>

struct Header {
    uint32_t magic;
    uint32_t code_size;
    uint32_t entry_point;
};

fread(&header, sizeof(struct Header), 1, file);
// Ajout de debug :
printf("DEBUG: Magic lu dans le fichier = 0x%X\n", header.magic);
// ...

bool vm_load_binary(VMState *state, const char *filename) {
//    FILE* file = fopen(filename, "rb");
//    if (!file) return false;
    vm->file = fopen(filename, "rb");
    if (!vm->file) return false;

    struct Header header;
    fread(&header, sizeof(struct Header), 1, vm->file);
    // Maintenant, fread est bien DANS une fonction
    if (fread(&header, sizeof(struct Header), 1, file) != 1) {
        fclose(file);
        return false;
    }

    if (header.magic != 0x584850) {
        printf("Erreur : Format binaire invalide (Magic number).\n");
        fclose(file);
        return false;
    }
    
    // ... reste de votre logique de chargement
    fclose(file);
    return true;
}
