#ifndef COMPILER_H
#define COMPILER_H

#include <stdio.h> // FILE est nécessaire ici aussi

typedef struct __attribute__((packed)) {
    unsigned char magic[4];
    unsigned long long timestamp;
    unsigned char signature[256];
    unsigned long long entry_point;
} SovereignHeader;

void write_sovereign_header(FILE* out);
void emit_bytecode(FILE *out);

#endif  // COMPILER_H
