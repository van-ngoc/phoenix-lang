#ifndef BYTECODE_H
#define BYTECODE_H

#include <stdint.h>

// Définition des OpCodes (ABI PHX1)
typedef enum {
    OP_MOV      = 0x03,
    OP_ADD      = 0x10,
    OP_SUB      = 0x11,
    OP_JMP      = 0x20,
    OP_CALL     = 0x21,
    OP_CALL_SYS = 0x22,
    OP_SYSCALL  = 0x30
    // Ajoutez ceci à votre enum OpCode
    OP_PUSH     = 0x01,
    OP_HALT     = 0xFF,
    // Ajoutez aussi les erreurs manquantes
    ERR_INVALID_OPCODE = 0x01,
    ERR_STACK_OVERFLOW = 0x02
} OpCode;
// Structure d'une instruction encodée
typedef struct {
    uint32_t raw; // Instruction complète 32 bits
} Instruction;

// Macros pour extraire l'opcode et l'opérande
#define GET_OPCODE(instr)  ((instr) & 0xFF)
#define GET_OPERAND(instr) ((instr) >> 8)

#endif // BYTECODE_H
