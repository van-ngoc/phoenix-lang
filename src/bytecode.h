
// src/bytecode.h
#ifndef BYTECODE_H
#define BYTECODE_H

#include <stdint.h>

// Codes d'erreur VM
#define ERR_INVALID_OPCODE   8
#define ERR_STACK_OVERFLOW   2
#define ERR_DIVIDE_BY_ZERO  15

// ============================================================================
// 1. OPCODES (Synchronisés avec compiler.c et vm.c)
// ============================================================================
typedef enum {
    // Pile et Données
    OP_PUSH        = 0x01,
    OP_PUSH_STR    = 0x02,
    OP_PUSH_FLOAT  = 0x03,
    OP_POP         = 0x04,
    OP_DUP         = 0x05,
    
    // Mémoire et Variables
    OP_LOAD        = 0x10,
    OP_STORE       = 0x11,
    OP_LOAD_ELEM   = 0x12,
    OP_STORE_ELEM  = 0x13,
    OP_ALLOC_ARRAY = 0x14,
    OP_ADDR_LOCAL  = 0x15,
    OP_ADDR_PROP   = 0x16,
    
    // Arithmétique et Logique
    OP_ADD         = 0x20,
    OP_SUB         = 0x21,
    OP_MUL         = 0x22,
    OP_DIV         = 0x23,
    OP_MOD         = 0x24,
    OP_NEG         = 0x25,
    OP_NOT         = 0x26,
    OP_AND         = 0x27,
    OP_OR          = 0x28,
    OP_BIT_AND     = 0x29,
    OP_BIT_OR      = 0x2A,
    OP_BIT_XOR     = 0x2B,
    OP_BIT_NOT     = 0x2C,
    OP_SHL         = 0x2D,
    OP_SHR         = 0x2E,
    
    // Comparaisons
    OP_LESS_THAN      = 0x30,
    OP_GREATER_THAN   = 0x31,
    OP_LESS_EQUAL     = 0x32,
    OP_GREATER_EQUAL  = 0x33,
    OP_EQUAL          = 0x34,
    OP_NOT_EQUAL      = 0x35,
    
    // Contrôle de flux
    OP_JUMP           = 0x40,
    OP_JUMP_IF_FALSE  = 0x41,
    
    // Appels et Fonctions
    OP_ENTRY          = 0x50,
    OP_CALL           = 0x51,
    OP_CALL_NATIVE    = 0x52,
    OP_RET            = 0x53,
    
    // Propriétés et Objets
    OP_GET_PROP       = 0x60,
    OP_SET_PROP       = 0x61,
    OP_NEW_OBJ        = 0x62,
    OP_TRY_PROP       = 0x63,
    
    // Try / Catch
    OP_TRY_PUSH       = 0x70,
    OP_TRY_POP        = 0x71,
    
    // Conversions
    OP_TO_INT         = 0x80,
    OP_TO_FLOAT       = 0x81,
    OP_TO_F32_PTR     = 0x82,
    
    // Système et Fin
    OP_PRINT          = 0x90,
    OP_PRINT_INT      = 0x91,
    OP_PRINT_STR      = 0x92,
    OP_SYSCALL        = 0xA0,
    OP_HALT           = 0xFF
} OpCode;

// ============================================================================
// 2. Codes d'appels système (Syscall)
// ============================================================================
typedef enum {
    SYS_WRITE  = 0x01,
    SYS_ALLOC  = 0x02,
    SYS_EXIT   = 0x03
} SysCallCode;

#endif // BYTECODE_H