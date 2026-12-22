#include <stdio.h>
#include <stdbool.h>
#include <string.h> // OBLIGATOIRE pour memcmp
#include <stdint.h>
#include "vm.h"

bool vm_load_binary(VMState *vm, const char *filename) {
//    vm->file = fopen(filename, "rb");
//    if (!vm->file) return false;
    FILE *f = fopen(filename, "rb");
    // Remplacez votre return false par ceci :
    if (!f) //{
       // perror("Erreur d'ouverture"); // Cela affichera "Permission denied" ou "No such file"
        return false;
  //  }

    uint32_t magic;
    uint32_t size;
    
    // 1. Déterminez la taille réelle du fichier restant
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    long bytecode_size = file_size - sizeof(SovereignHeader);
    fseek(f, sizeof(SovereignHeader), SEEK_SET); // On se place juste après le header

    // 2. Sécurisez la lecture
    if (bytecode_size > 0 && bytecode_size < MAX_MEMORY) {
        fread(vm->memory, 1, bytecode_size, f);
    } else {
        printf("Erreur : Bytecode trop grand ou vide (taille: %ld)\n", bytecode_size);
        fclose(f);
        return false;
    }
    
    // 1. Lire le header pour le "sauter"
    SovereignHeader header;
    if (fread(&header, sizeof(SovereignHeader), 1, f) != 1) {
        fclose(f);
        return false;
    }

    // 2. Vérifier si le magic est correct (Optionnel mais recommandé)
    if (memcmp(header.magic, "PHNX", 4) != 0) {
        printf("Erreur : Format binaire inconnu (Magic invalide).\n");
        fclose(f);
        return false;
    }
    
    // Lecture champ par champ pour garantir la compatibilité
    if (fread(&magic, sizeof(uint32_t), 1, vm->file) != 1) return false;
    if (fread(&size, sizeof(uint32_t), 1, vm->file) != 1) return false;

//    if (magic != 0x584850) {
//        printf("Erreur: Magic invalide ! Lu: 0x%X\n", magic);
//        fclose(vm->file);
//        return false;
//    }
    
    // Nouvelle méthode (Comparaison octet par octet, beaucoup plus fiable)
    if (!(header.magic[0] == 'P' && header.magic[1] == 'H' && 
        header.magic[2] == 'N' && header.magic[3] == 'X')) {
        printf("DEBUG: Magic valide !\n");
        // Le Magic est valide !
    } else {
        printf("Erreur: Magic invalide ! Lu: 0x%02X %02X %02X %02X\n", 
                header.magic[0], header.magic[1], header.magic[2], header.magic[3]);
        fclose(f);
        return false;
    }
        
//    long pos = ftell(vm->file);
//    printf("DEBUG: Curseur après header à la position : %ld\n", pos);
//    printf("DEBUG: Magic lu = 0x%X\n", magic);
    
    // ICI : Le curseur est déjà après le header grâce au fread !
    // On peut commencer à lire le bytecode
    size_t bytes_read = fread(vm->memory, 1, MAX_MEMORY, f);
    fclose(f);
    
    printf("DEBUG: %zu octets de bytecode chargés après le header.\n", bytes_read);
    return true;

    
}
