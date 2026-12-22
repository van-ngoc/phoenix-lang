
#ifndef SHARED_H
#define SHARED_H
#include <stdint.h>

typedef struct __attribute__((packed)) {
    uint32_t opcode;
    int32_t  arg;
} Instruction;

#define OP_PUSH   0x01
#define OP_CALL   0x10
#define OP_CREATE_WIN 0x20
#define OP_HALT   0x00

#endif