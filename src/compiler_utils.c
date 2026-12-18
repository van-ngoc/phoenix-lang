// compiler_utils.c
typedef struct {
    char magic[4];
    unsigned long long timestamp;
} SovereignHeader;
#include <string.h>
#include <time.h>
#include <stdio.h> // Indispensable pour FILE*
#include <time.h>





void write_sovereign_header(FILE* out) {
    SovereignHeader h;
    memset(&h, 0, sizeof(SovereignHeader));
    memcpy(h.magic, "PHNX", 4);
    h.timestamp = (unsigned long long)time(NULL);
    fwrite(&h, sizeof(SovereignHeader), 1, out);
//    printf("DEBUG: 4 octets de bytecode écrits dans le fichier.\n");
}

// Dans compiler_utils.c
void emit_bytecode(FILE *out) {
//    unsigned char code[] = {0x01, 0x41, 0x02, 0xff};
//    size_t written = fwrite(code, 1, 4, out);
//    printf("DEBUG: %zu octets de bytecode écrits dans le fichier.\n", written);
//    printf("DEBUG: 4 octets de bytecode écrits dans le fichier.\n");
    unsigned char program[] = {
        0x01, 0x00, 0x00, 0x00, 0x48, // OP_CONST + Pousse 72
        0x70,                         // OP_PRINT_CHAR
        0x00                          // OP_HALT
    };
    fwrite(program, 1, sizeof(program), out);
    printf("DEBUG: %zu octets écrits.\n", sizeof(program));
//    size_t written = fwrite(program, 1, sizeof(program), out);
//    printf("DEBUG: %zu octets de bytecode écrits.\n", written);
//    fwrite(program, 1, sizeof(program), out);
}
