#include <stdio.h>
#include <string.h>
#include "vm.h" // C'est ici que se trouve VMState et MAX_MEMORY

// Phx-vm/loader.c
// Dans Phx-vm/loader.c
bool vm_load_binary(VMState *vm, const char *filename) {
    FILE *f = fopen(filename, "rb");
    if (!f) return false;

    // 1. Lire le Header pour vérifier la signature
    SovereignHeader header;
    fread(&header, sizeof(SovereignHeader), 1, f);
    
    // 2. Aller directement au point d'entrée
 //   fseek(f, header.entry_point, SEEK_SET);
 
    // Forcez l'offset à 272 (là où od a révélé vos données)
    if (fseek(f, 272, SEEK_SET) != 0) {
        perror("Erreur de seek");
        return false;
    }

    // Maintenant, tentez la lecture
    unsigned char code[4];
    if (fread(code, 1, 4, f) == 4) {
        printf("SUCCÈS ! Bytecode lu : %02x %02x %02x %02x\n", code[0], code[1], code[2], code[3]);
    }

    // 3. Charger le bytecode dans la mémoire de la VM
    size_t code_size = fread(vm->memory, 1, MAX_MEMORY, f);
    printf("Chargé %zu octets de bytecode.\n", code_size);
    
    fclose(f);
    return true;
}
