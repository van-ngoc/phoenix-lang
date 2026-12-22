#include <stdio.h>
#include <string.h>
#include "vm.h" // C'est ici que se trouve VMState et MAX_MEMORY

// Phx-vm/loader.c
// Dans Phx-vm/loader.c
bool vm_load_binary(VMState *vm, const char *filename) {
    FILE *f = fopen(filename, "rb");
    if (!f) { perror("Erreur ouverture"); return false; }

    // 1. Aller à la fin pour vérifier la taille réelle
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    
    // 2. Se positionner au début du bytecode (276 octets après le début)
    // On vérifie qu'il reste bien au moins 4 octets
    if (fsize < 280) {
        printf("Erreur : Fichier trop petit (%ld octets).\n", fsize);
        fclose(f);
        return false;
    }

    fseek(f, 276, SEEK_SET);

    // 3. Lire les 4 octets
    if (fread(vm->memory, 1, 4, f) != 4) {
        printf("Erreur : fread a échoué.\n");
        fclose(f);
        return false;
    }

    printf("SUCCÈS : Bytecode chargé : %02x %02x %02x %02x\n", 
           vm->memory[0], vm->memory[1], vm->memory[2], vm->memory[3]);

    fclose(f);
    return true;
}
