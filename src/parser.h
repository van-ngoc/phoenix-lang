//parser.h
#ifndef PARSER_H
#define PARSER_H
#include <stddef.h>
#include "ast.h"
#include "lexer.h"

extern Token current_token;

Node* parse_statement(const char** source);
Node* parse_app(const char** source);
void parser_set_base_dir(const char* filepath);
void parser_add_include_dir(const char* dir);
void parser_premark_file(const char* filepath);
const char* parser_get_last_error(void);
void parser_get_last_error_loc(int* line_out, int* col_out, char* file_out, size_t file_sz);
Node* parse_expression(const char** source);
Node* parse_additive(const char** source);
Node* parse_multiplicative(const char** source);
Node* parse_primary(const char** source);
void dump_ast(Node* node, int depth);

#endif
