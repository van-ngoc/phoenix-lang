//symbols.h
#ifndef SYMBOLS_H
#define SYMBOLS_H

#include "types.h"

// Déclaration des fonctions utilisées par compiler.c
int get_symbol_index(const char* name);
int add_symbol(const char* name);
int get_symbol_count(void);
void reset_symbols();

#endif
