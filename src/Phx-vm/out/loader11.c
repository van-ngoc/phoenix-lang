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
    
    // Phx-vm/loader.c
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    printf("DEBUG: Taille réelle du fichier sur le disque : %ld\n", fsize);

    // Retour au début pour lire
    rewind(f);

    // Lire tout le fichier dans un buffer temporaire pour l'analyser
    unsigned char buffer[280];
    size_t lu = fread(buffer, 1, 280, f);
    printf("DEBUG: Octets lus : %zu\n", lu);

    // Si vous voyez vos 01 41 02 ff ici, c'est que vous les avez !
    for(int i = 0; i < lu; i++) {
        if (i >= 272) printf("[%02x] ", buffer[i]);
    }
    printf("\n");

    // 3. Charger le bytecode dans la mémoire de la VM
    size_t code_size = fread(vm->memory, 1, MAX_MEMORY, f);
    printf("Chargé %zu octets de bytecode.\n", code_size);
    
    fclose(f);
    return true;
}
