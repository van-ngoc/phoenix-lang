//proto.h
#ifndef PROTO_H
#define PROTO_H
#include "types.h"
#include "vm.h"
#include "phx_errors.h"

void generate_bytecode(Node* ast, FILE* out);
int generate_bytecode_with_entry(Node* ast, FILE* out, const char* entry_func, const char* entry_source_arg, int pass_options);
int ast_has_function(Node* ast, const char* func_name);
const char* ast_get_first_function(Node* ast);
int ast_get_function_arity(Node* ast, const char* func_name);
void log_error(phx_error_t err);
int has_flag(char** argv, const char* flag);
// ... autres prototypes manquants
#endif
