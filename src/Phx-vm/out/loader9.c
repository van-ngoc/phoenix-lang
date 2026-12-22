#include <stdio.h>
#include <string.h>
#include "vm.h" // C'est ici que se trouve VMState et MAX_MEMORY

// Phx-vm/loader.c
// Dans Phx-vm/loader.c
bool vm_load_binary(VMState *vm, const char *filename) {
    FILE *f = fopen(filename, "rb");
    if (!f) { perror("Erreur ouverture"); return false; }

    // On saute les 280 octets (Header + Padding)
    if (fseek(f, 280, SEEK_SET) != 0) {
        perror("Erreur de seek");
        fclose(f);
        return false;
    }

    // Lecture des 4 octets de code
    unsigned char code[4];
    if (fread(code, 1, 4, f) != 4) {
        fseek(f, 0, SEEK_END);
        printf("Taille réelle du fichier lue par la VM : %ld octets\n", ftell(f));
        printf("Erreur : impossible de lire 4 octets.\n");
        fclose(f);
        return false;
    }

    // Copie dans la mémoire de la VM (assurez-vous que vm->memory existe)
    for(int i = 0; i < 4; i++) {
        vm->memory[i] = code[i];
    }

    printf("DEBUG : Instructions lues depuis le fichier : [%02x] [%02x] [%02x] [%02x]\n", 
            code[0], code[1], code[2], code[3]);

    fclose(f);
    return true;
}
