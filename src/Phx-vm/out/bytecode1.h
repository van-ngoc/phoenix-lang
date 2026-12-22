#ifndef BYTECODE_H
#define BYTECODE_H

#include <stdint.h>

// Définition des OpCodes (ABI PHX1)
typedef enum {
    // Instructions de gestion de pile (Stack Operations)
    OP_PUSH      = 0x01, // PUSH [valeur]
    OP_POP       = 0x02, // POP
    OP_LOAD      = 0x03, // LOAD [registre]
    OP_STORE     = 0x04, // STORE [registre]

    // Instructions arithmétiques
    OP_ADD       = 0x10, // ADD
    OP_SUB       = 0x11, // SUB
    OP_MUL       = 0x12, // MUL
    OP_DIV       = 0x13, // DIV

    // Instructions de contrôle de flux
    OP_JMP       = 0x20, // JMP [adresse]
    OP_JZ        = 0x21, // JUMP IF ZERO
    OP_CALL      = 0x22, // CALL [adresse]
    OP_RET       = 0x23, // RETURN

    // Instructions Système (Interface noyau)
    OP_SYS_WRITE = 0x30, // Appel SYS_WRITE
    OP_SYS_ALLOC = 0x31, // Appel SYS_ALLOC
    OP_SYS_EXIT  = 0x32, // Appel SYS_EXIT

    // Contrôle d'exécution
    OP_NOP       = 0x00,
    OP_MOV = 0x03, OP_ADD = 0x10, OP_SUB = 0x11,
    OP_JMP = 0x20, OP_CALL = 0x21, OP_SYSCALL = 0x30,
    OP_HALT      = 0xFF  // Arrêt du programme
} OpCode;

// Structure d'une instruction encodée
typedef struct {
    uint32_t raw; // Instruction complète 32 bits
} Instruction;

// Macros pour extraire l'opcode et l'opérande
#define GET_OPCODE(instr)  ((instr) & 0xFF)
#define GET_OPERAND(instr) ((instr) >> 8)

#endif // BYTECODE_H