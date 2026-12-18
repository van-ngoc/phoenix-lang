#include <stdio.h>
#include <stdint.h>

static inline int register_file_handle(FILE* f) { return (int)(intptr_t)f; }

// Wrapper sécurisé pour fopen
void native_file_open(int* stack, int count) {
    (void)count;
    char* path = (char*)(intptr_t)stack[0];
    char* mode = (char*)(intptr_t)stack[1];
    FILE* f = fopen(path, mode);
    // On retourne l'index du fichier dans la table de la VM
    stack[0] = register_file_handle(f); 
}