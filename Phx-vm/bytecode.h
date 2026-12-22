#ifndef BYTECODE_H
#define BYTECODE_H

#define ERR_INVALID_OPCODE 8
#define ERR_STACK_OVERFLOW 2

typedef enum {
    OP_PUSH     = 0x01,
    OP_MOV      = 0x03,
    OP_ADD      = 0x10,
    OP_SUB      = 0x11,
    OP_JMP      = 0x20,
    OP_CALL     = 0x21,
    OP_CALL_SYS = 0x22,
    OP_SYSCALL  = 0x30,
    OP_HALT     = 0xFF
} OpCode;

typedef enum {
    SYS_WRITE   = 0x01,
    SYS_ALLOC   = 0x02,
    SYS_EXIT    = 0x03
} SysCallCode;

#endif
