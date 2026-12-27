//ast.h
#ifndef AST_H
#define AST_H
#include "types.h" // Toujours en premier
#include "opcodes.h"  // Pour les OP_...
#include "compiler.h"


typedef enum { 
    NODE_FUNC, 
    NODE_CALL, 
    NODE_ARG, 
    NODE_IDENTIFIER,
    NODE_BLOCK,
    NODE_WHILE,
    NODE_IF,
    NODE_ASSIGN,
    NODE_LET,
    NODE_RETURN,
    NODE_STRING,
    NODE_BINARY,
    NODE_ARRAY,
    NODE_INDEX,
    NODE_PROGRAM,
    NODE_MODULE,
    NODE_UNARY,
    NODE_MEMBER,
    NODE_IMPORT,
    NODE_VIEW,
    NODE_COMPONENT,
    NODE_WIDGET,
    NODE_PROP,
    NODE_LAMBDA,
    NODE_FLOAT,
    NODE_ADDR,
    NODE_BREAK,
    NODE_CONTINUE,
    NODE_CAST,
    NODE_TRY_PROP,
    NODE_TRY,
    NODE_DEFER
} NodeType;

// Note: struct Node est défini dans types.h (inclus ci-dessus).

// Prototypes uniquement
void dump_ast(Node* node, int depth);

// Fonction de création de nœud
Node* create_node(NodeType type, const char* name, int value);
void add_child(Node* parent, Node* child);

#endif
