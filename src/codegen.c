
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Définition des opcodes x86_64 simplifiés
#define OP_MOV_RAX_IMM 0xB8
#define OP_ADD_RAX     0x05
#define OP_RET         0xC3

typedef struct {
    FILE* output;
} Codegen;

// Initialisation du générateur
Codegen* create_codegen(const char* filename) {
    Codegen* cg = malloc(sizeof(Codegen));
    cg->output = fopen(filename, "wb");
    return cg;
}

// Émission d'une valeur immédiate dans RAX
void emit_mov_rax(Codegen* cg, int value) {
    unsigned char instr[] = { OP_MOV_RAX_IMM };
    fwrite(instr, 1, 1, cg->output);
    fwrite(&value, sizeof(int), 1, cg->output);
}

// Émission d'une addition sur RAX
void emit_add_rax(Codegen* cg, int value) {
    unsigned char instr[] = { OP_ADD_RAX };
    fwrite(instr, 1, 1, cg->output);
    fwrite(&value, sizeof(int), 1, cg->output);
}

// Émission de l'instruction de retour
void emit_ret(Codegen* cg) {
    unsigned char instr[] = { OP_RET };
    fwrite(instr, 1, 1, cg->output);
}

void close_codegen(Codegen* cg) {
    fclose(cg->output);
    free(cg);
}

typedef struct {
    char mnemonic[16];
    unsigned char code;
    int operand_count;
} Opcode;

static const Opcode ISA_TABLE[] = {
    {"MOV_RAX_IMM", OP_MOV_RAX_IMM, 1},
    {"ADD_RAX", OP_ADD_RAX, 1},
    {"RET", OP_RET, 0}
};

// Modification de l'émission dans codegen.c
void cg_emit_instruction(Codegen* cg, const char* mnemonic, int value) {
    for (size_t i = 0; i < sizeof(ISA_TABLE)/sizeof(Opcode); i++) {
        if (strcmp(ISA_TABLE[i].mnemonic, mnemonic) == 0) {
            fwrite(&ISA_TABLE[i].code, 1, 1, cg->output);
            if (ISA_TABLE[i].operand_count > 0) {
                fwrite(&value, sizeof(int), 1, cg->output);
            }
            break;
        }
    }
}