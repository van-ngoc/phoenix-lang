//ast.c
#include <stdlib.h>
#include <string.h>
#include <stdio.h> // Indispensable pour printf
#include "ast.h"

Node* create_node(NodeType type, const char* name, int value) {
    Node* node = (Node*)calloc(1, sizeof(Node));
    if (!node) return NULL;
    
    node->type = type;
    node->value = value;
    node->children = (Node**)calloc(10, sizeof(Node*));
    if (!node->children) {
        free(node);
        return NULL;
    }
    node->child_count = 0;
    if (name) {
        node->name = strdup(name);
    } else {
        node->name = NULL;
    }
    return node;
}

void add_child(Node* parent, Node* child) {
    if (!parent || !child) return;
    Node** next = (Node**)realloc(parent->children, sizeof(Node*) * (size_t)(parent->child_count + 1));
    if (!next) return;
    parent->children = next;
    parent->children[parent->child_count] = child;
    parent->child_count++;
}

static const char* node_type_name(int type) {
    switch (type) {
        case NODE_FUNC:       return "FUNC";
        case NODE_CALL:       return "CALL";
        case NODE_ARG:        return "ARG";
        case NODE_IDENTIFIER: return "IDENT";
        case NODE_BLOCK:      return "BLOCK";
        case NODE_WHILE:      return "WHILE";
        case NODE_IF:         return "IF";
        case NODE_ASSIGN:     return "ASSIGN";
        case NODE_LET:        return "LET";
        case NODE_RETURN:     return "RETURN";
        case NODE_STRING:     return "STRING";
        case NODE_BINARY:     return "BINARY";
        case NODE_ARRAY:      return "ARRAY";
        case NODE_INDEX:      return "INDEX";
        case NODE_PROGRAM:    return "PROGRAM";
        case NODE_MODULE:     return "MODULE";
        case NODE_UNARY:      return "UNARY";
        case NODE_MEMBER:     return "MEMBER";
        case NODE_IMPORT:     return "IMPORT";
        case NODE_VIEW:       return "VIEW";
        case NODE_COMPONENT:  return "COMPONENT";
        case NODE_WIDGET:     return "WIDGET";
        case NODE_PROP:       return "PROP";
        case NODE_LAMBDA:     return "LAMBDA";
        case NODE_FLOAT:      return "FLOAT";
        case NODE_ADDR:       return "ADDR";
        case NODE_BREAK:      return "BREAK";
        case NODE_CONTINUE:   return "CONTINUE";
        case NODE_CAST:       return "CAST";
        case NODE_TRY_PROP:   return "TRY_PROP";
        case NODE_TRY:        return "TRY";
        default:              return "UNKNOWN";
    }
}

void dump_ast(Node* node, int depth) {
    if (!node) return;

    // Indentation pour la hiérarchie
    for (int i = 0; i < depth; i++) printf("  ");

    // Affichage du type de nœud
    printf("- [%s] Nom: %s, Val: %d\n",
           node_type_name(node->type),
           node->name ? node->name : "(null)",
           node->value);

    if (node->condition) {
        for (int i = 0; i < depth + 1; i++) printf("  ");
        printf("[Condition]:\n");
        dump_ast(node->condition, depth + 2);
    }

    if (node->block) {
        for (int i = 0; i < depth + 1; i++) printf("  ");
        printf("[Block]:\n");
        dump_ast(node->block, depth + 2);
    }

    if (node->else_block) {
        for (int i = 0; i < depth + 1; i++) printf("  ");
        printf("[ElseBlock]:\n");
        dump_ast(node->else_block, depth + 2);
    }

    // Récursion sur les enfants
    for (int i = 0; i < node->child_count; i++) {
        dump_ast(node->children[i], depth + 1);
    }
}
