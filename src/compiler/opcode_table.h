#ifndef OPCODE_TABLE_H
#define OPCODE_TABLE_H

// Format: [Mnémonique] [Opcode HEX] [Nombre d'opérandes]
typedef struct {
    char mnemonic[16];
    unsigned char code;
    int operand_count;
} Opcode;

// Table d'instructions x86_64 étendue
static const Opcode ISA_TABLE[] = {
    {"MOV", 0xB8, 1}, // MOV EAX, imm32
    {"ADD", 0x05, 1}, // ADD EAX, imm32
    {"SUB", 0x2D, 1}, // SUB EAX, imm32
    {"PUSH", 0x50, 1},
    {"POP", 0x58, 1},
    {"RET", 0xC3, 0}
};

#endif
