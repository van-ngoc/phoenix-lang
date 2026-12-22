// src/opcodes.h
#ifndef OPCODES_H
#define OPCODES_H

// 1. Définition des constantes de configuration
#define MAX_OPCODES 256
#define MAX_STACK_SIZE 32768

typedef enum {
    OP_HALT = 0x00,
    OP_PUSH = 0x01,
    OP_JUMP_IF_FALSE = 0x02,
    OP_CALL = 0x03,
    OP_RET = 0x0A,
    OP_ENTRY = 0x0B,
    OP_JUMP = 0x04,
    OP_PUSH_STR = 0x05,
    OP_PUSH_FLOAT = 0x06,
    OP_ADD = 0x10,
    OP_SUB = 0x11,
    OP_MUL = 0x12,
    OP_DIV = 0x13,
    OP_LESS_THAN = 0x14,
    OP_GREATER_THAN = 0x15,
    OP_EQUAL = 0x16,
    OP_NOT_EQUAL = 0x17,
    OP_LESS_EQUAL = 0x18,
    OP_GREATER_EQUAL = 0x19,
    OP_NOT = 0x1A,
    OP_NEG = 0x1B,
    OP_POP = 0x1C,
    OP_MOD = 0x1D,
    OP_AND = 0x1E,
    OP_OR  = 0x1F,
    OP_BIT_AND = 0x22,
    OP_BIT_OR  = 0x23,
    OP_BIT_XOR = 0x24,
    OP_BIT_NOT = 0x25,
    OP_SHL     = 0x26,
    OP_SHR     = 0x27,
    OP_STORE = 0x20,
    OP_LOAD = 0x21,
    OP_GET_PROP = 0x40,
    OP_CALL_NATIVE = 0x41,
    OP_SET_PROP = 0x42,
    OP_NEW_OBJ = 0x43,
    OP_ADDR_LOCAL = 0x44,
    OP_ADDR_PROP = 0x45,
    OP_TO_INT = 0x46,
    OP_TO_FLOAT = 0x47,
    OP_TO_F32_PTR = 0x48,
    OP_DUP = 0x49,
    OP_TRY_PUSH = 0x4A,
    OP_TRY_POP = 0x4B,
    OP_TRY_PROP = 0x4C,
    OP_PRINT = 0x70,
    OP_PRINT_INT = 0x71,
    OP_PRINT_STR = 0x72,
    OP_ALLOC_ARRAY = 0x80,
    OP_LOAD_ELEM = 0x81,
    OP_STORE_ELEM = 0x82
} OpCode;

#endif
