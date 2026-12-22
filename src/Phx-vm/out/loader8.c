#include <stdio.h>
#include <string.h>
#include "vm.h" // C'est ici que se trouve VMState et MAX_MEMORY

// Phx-vm/loader.c
bool vm_load_binary(VMState *vm, const char *filename) {
    // Dans votre fonction de chargement
    printf("DEBUG: Ouverture du fichier...\n");
    FILE *f = fopen(filename, "rb");
    if (!f) { perror("Erreur ouverture"); return false; }

    // Sauter le header + le padding
    fseek(f, 280, SEEK_SET);
    
   
    // 1. Déclarez le tableau pour stocker les octets
    unsigned char code[4];
    
    // Maintenant, lisez les 4 octets réels
    if (fread(code, 1, 4, f) == 4) {
        printf("DEBUG : Instructions réelles chargées : [%02x] [%02x] [%02x] [%02x]\n", 
                code[0], code[1], code[2], code[3]);
    }

    // Utiliser la taille réelle de la structure telle que compilée
    size_t header_size = sizeof(SovereignHeader);
    printf("DEBUG: Taille de la structure attendue par la VM : %zu octets\n", sizeof(SovereignHeader));
    fseek(f, sizeof(SovereignHeader) + 4, SEEK_SET);
    
    // Déplacement précis à l'octet près
    if (fseek(f, 280, SEEK_SET) != 0) {
        perror("Erreur seek");
        return false;
    }

    // Maintenant, lisez vos 4 octets
//    unsigned char code[4];
//    fread(buffer, 1, 4, f);
//    printf("DEBUG: Lu depuis le fichier : %02x %02x %02x %02x\n", buffer[0], buffer[1], buffer[2], //buffer[3]);
    if (fread(vm->memory, 1, 4, f) != 4) {
//        printf("Succès : Bytecode lu : %02x %02x %02x %02x\n", code[0], code[1], code[2], code[3]);
 //       printf("Erreur : Impossible de lire les 4 octets de bytecode\n");
//    } else {
    //    printf("Bytecode lu : %02x %02x %02x %02x\n", buffer[0], buffer[1], buffer[2], buffer[3]);//
//        printf("Erreur : Impossible de lire les 4 octets de bytecode\n");
        printf("DEBUG : Instructions chargées dans la mémoire de la VM :\n");
        for(int i=0; i<4; i++) {
            printf("[%02x] ", vm->memory[i]);
        }
        printf("\n");
        return true;
    }

    size_t bytes_read = fread(vm->memory, 1, 4, f);
    fclose(f);
    
    printf("DEBUG: Premier octet lu : 0x%02X\n", vm->memory[0]);
    vm->pc = 0;
    return true;
}
