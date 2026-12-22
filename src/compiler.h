// src/compiler.h
#ifndef COMPILER_H
#define COMPILER_H
#include "phx_errors.h"
#include "types.h" // Inclut Node
// Centralisation des headers nécessaires pour le compilateur
#include "parser.h"
#include "ast.h"
#include "lexer.h"
#include "vm.h"
#include <stdio.h>

//void emit_instruction(FILE* out, int opcode, int arg);
void emit_condition(FILE* out, Node* cond);
void emit_instruction(FILE* out, int opcode, int arg);

#endif
