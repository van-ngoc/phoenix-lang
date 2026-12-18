#include <stdio.h>
#include <string.h>
#include "vm.h" // C'est ici que se trouve VMState et MAX_MEMORY

#include <stdbool.h>

// Phx-vm/loader.c
// Dans Phx-vm/loader.c
bool loader_load_binary(VMState *vm, const char *filename) {
    (void)vm;
    FILE *f = fopen(filename, "rb");
//    if (!f) { perror("Erreur ouverture"); return false; }
    if (!f) return false;
    
    // Appelez une seule fonction qui écrit tout le bloc en une seule fois
//    emit_full_bytecode(f); 

    fseek(f, 276, SEEK_SET); // Aller après le Header

    // Aller précisément à l'offset 276
//    if (fseek(f, 276, SEEK_SET) != 0) {
//        perror("Erreur seek");
 //       fclose(f);
//        return false;
//    }

    // Vérifier où nous sommes réellement
//    long pos = ftell(f);
//    printf("DEBUG: Pointeur actuel : %ld\n", pos);

    // Lecture des 4 octets
//    size_t nb_lus = fread(vm->memory, 1, 7, f);
//    if (nb_lus != 4) {
//        printf("Erreur : fread a échoué (lus : %zu). EOF? %d\n", nb_lus, feof(f));
//        fclose(f);
 //       return false;
//    }
    // Lire tout ce qui reste dans la mémoire de la VM (jusqu'à 8192 octets)
    unsigned char memory[8192];
    size_t nb_lus = fread(memory, 1, 7, f); 
    
//    if (nb_lus < 7) {
//        printf("Erreur : Impossible de lire le bytecode.\n");
//        printf("Erreur : Bytecode trop court (%zu lus)\n", nb_lus);
//        return false;
//    }
        
    printf("DEBUG: %zu octets chargés dans la mémoire de la VM.\n", nb_lus);
//    printf("DEBUG: Mémoire[4] = %02x\n", vm->memory[4]); // Devrait afficher 48
    // Vérification visuelle directe de ce qui est en RAM
    printf("DEBUG: RAM[0]=%02x, RAM[4]=%02x, RAM[5]=%02x\n", 
            memory[0], memory[4], memory[5]);

//    printf("SUCCÈS : Bytecode chargé : %02x %02x %02x %02x\n", 
//           vm->memory[0], vm->memory[1], vm->memory[2], vm->memory[3]);

//    printf("DEBUG: Contenu mémoire : %02x %02x %02x %02x %02x %02x %02x\n", 
//    printf("DEBUG: Mémoire VM[0..6] : %02x %02x %02x %02x %02x %02x %02x\n",
//    printf("DEBUG: Mémoire : %02x %02x %02x %02x %02x %02x %02x\n",
//       vm->memory[0], vm->memory[1], vm->memory[2], vm->memory[3],
//       vm->memory[4], vm->memory[5], vm->memory[6]);
           
//    printf("DEBUG: Premier octet en mémoire: %02x\n", vm->memory[0]);
//    printf("DEBUG: Octet 4 (devrait être 48): %02x\n", vm->memory[4]);

    fclose(f);
    return true;
}
