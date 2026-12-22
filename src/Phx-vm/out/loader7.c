#include <stdio.h>
#include <string.h>
#include "vm.h" // C'est ici que se trouve VMState et MAX_MEMORY

bool vm_load_binary(VMState *vm, const char *filename) {
    FILE *f = fopen(filename, "rb");
//    if (!f) {
//        perror("Erreur fopen"); // Affiche pourquoi le fichier ne s'ouvre pas
//        return false;
//    }    
    if (!f) return false;
    
    // On ignore la structure en lecture directe pour éviter les problèmes de padding
    // On se déplace de 272 octets (la taille fixe définie)
    if (fseek(f, 272, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    
//    SovereignHeader header; 
 //   size_t header_size = sizeof(SovereignHeader);
//    if (fread(&header, header_size, 1, f) != 1) {
//        printf("Erreur: Impossible de lire le header.\n");
//        fclose(f);
//        return false;
//    }
    
//    printf("DEBUG: Header lu. Taille attendue: %zu octets.\n", header_size);

    // Vérification du Magic
//    if (!(header.magic[0] == 'P' && header.magic[1] == 'H' && 
//          header.magic[2] == 'N' && header.magic[3] == 'X')) {
//    if (header.magic[0] != 'P') { // Simple test de sécurité//
//        printf("Erreur: Magic invalide ! (%c%c%c%c)\n", 
//                header.magic[0], header.magic[1], header.magic[2], header.magic[3]);
//        fclose(f);
//        return false;
//    }

    // Lecture du bytecode dans la mémoire de la VM
    // Force le saut à 272 octets, peu importe la taille de la structure
//    fseek(f, 272, SEEK_SET);
    size_t bytes_read = fread(vm->memory, 1, MAX_MEMORY, f);
    fclose(f);
    
    printf("DEBUG: %zu octets chargés en mémoire.\n", bytes_read);
    vm->pc = 0;
    return true;
}
