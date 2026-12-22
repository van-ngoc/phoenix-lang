#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include "opcodes.h"
#include "vm.h" // For Instruction struct

int assembler_main(int argc, char** argv) {
    if (argc < 3) {
        printf("Usage: phxc --asm <input.asm> <output.bin>\n");
        return 1;
    }

    FILE *in = fopen(argv[1], "r");
    FILE *out = fopen(argv[2], "wb");

    if (!in || !out) {
        perror("Erreur d'ouverture de fichier");
        if (in) fclose(in);
        if (out) fclose(out);
        return 1;
    }

    // 1. Écriture du header (276 octets de 'A')
    unsigned char header[276];
    for (int i = 0; i < 276; i++) {
        header[i] = 'A';
    }
    fwrite(header, 1, 276, out);

    // 2. Lecture et traduction
    char instr_str[32];
    while (fscanf(in, "%s", instr_str) != EOF) {
        Instruction instr = {0};
        
        if (strcmp(instr_str, "PUSH") == 0) {
            instr.opcode = OP_PUSH;
            fscanf(in, "%d", &instr.arg);
        } else if (strcmp(instr_str, "ADD") == 0) {
            instr.opcode = OP_ADD;
        } else if (strcmp(instr_str, "SUB") == 0) {
            instr.opcode = OP_SUB;
        } else if (strcmp(instr_str, "MUL") == 0) {
            instr.opcode = OP_MUL;
        } else if (strcmp(instr_str, "DIV") == 0) {
            instr.opcode = OP_DIV;
        } else if (strcmp(instr_str, "LT") == 0) {
            instr.opcode = OP_LESS_THAN;
        } else if (strcmp(instr_str, "GT") == 0) {
            instr.opcode = OP_GREATER_THAN;
        } else if (strcmp(instr_str, "EQ") == 0) {
            instr.opcode = OP_EQUAL;
        } else if (strcmp(instr_str, "LOAD") == 0) {
            instr.opcode = OP_LOAD;
            fscanf(in, "%d", &instr.arg);
        } else if (strcmp(instr_str, "STORE") == 0) {
            instr.opcode = OP_STORE;
            fscanf(in, "%d", &instr.arg);
        } else if (strcmp(instr_str, "JMP") == 0) {
            instr.opcode = OP_JUMP;
            fscanf(in, "%d", &instr.arg);
        } else if (strcmp(instr_str, "JMPF") == 0) {
            instr.opcode = OP_JUMP_IF_FALSE;
            fscanf(in, "%d", &instr.arg);
        } else if (strcmp(instr_str, "PRINT") == 0) {
            instr.opcode = OP_PRINT;
        } else if (strcmp(instr_str, "PRINT_INT") == 0) {
            instr.opcode = OP_PRINT_INT;
        } else if (strcmp(instr_str, "HALT") == 0) {
            instr.opcode = OP_HALT;
        } else {
            printf("Instruction inconnue : %s\n", instr_str);
            continue;
        }
        
        fwrite(&instr, sizeof(Instruction), 1, out);
    }

    printf("Assemblage terminé : %s -> %s\n", argv[1], argv[2]);
    fclose(in);
    fclose(out);
    return 0;
}
