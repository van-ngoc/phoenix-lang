// src/types.h
#ifndef TYPES_H
#define TYPES_H



typedef enum {
    VIS_DEFAULT = 0,
    VIS_PUB     = 1,
    VIS_EXPORT  = 2,
    VIS_PRIV    = 3
} PhxVisibility;

typedef struct Node {
    int type;
    struct Node* block;
    struct Node* else_block;
    struct Node** children;
    int child_count;
    char* name;
    int value;
    int visibility;
    struct Node* condition;
} Node;

typedef struct {
    char* name;
    int type;
} Symbol;

#endif
