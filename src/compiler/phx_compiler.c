#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../../compiler/compiler.h"


// 1. Définissez la fonction d'émission proprement
void emit_bytecode(FILE *out) {
    unsigned char instructions[] = { 0x01, 0x41, 0x02, 0xFF }; 
//    size_t written = fwrite(instructions, sizeof(unsigned char), 4, out);
//    printf("DEBUG: Bytes écrits dans le bytecode: %zu\n", written);
//    fflush(out); // Force typedef struct {
//    l'écriture sur le disque
    fwrite(instructions, 1, 4, out);
}

// 2. Fonctions utilitaires
void write_sovereign_header(FILE* out) {
    SovereignHeader h;
    memset(&h, 0, sizeof(SovereignHeader)); // Initialiser à 0 pour la propreté
    memcpy(h.magic, "PHNX", 4);
    h.timestamp = (unsigned long long)time(NULL);
    fwrite(&h, sizeof(SovereignHeader), 1, out);
}

// Dans phx_compiler.c, simplifiez le main :
int main(int argc, char *argv[]) {
    (void)argv;
    if (argc < 2) return 1;

    char *output_filename = "hello1.bin"; // Forçons le nom pour le test
    FILE *out = fopen(output_filename, "wb");
    if (!out) return 1;

    // 1. Header (276 octets de 'A')
    unsigned char header[276];
    memset(header, 'A', 276); 
    fwrite(header, 1, 276, out);

    // 2. Bytecode (4 octets forcés)
    unsigned char instructions[] = { 0x01, 0x41, 0x02, 0xFF }; 
    fwrite(instructions, 1, 4, out);

    fclose(out);
    printf("Fichier écrit avec succès.\n");
    return 0;
}
