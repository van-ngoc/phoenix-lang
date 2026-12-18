//symbols.c
#include "symbols.h"
#include <string.h>
#include <stdio.h>

static Symbol symbol_table[512];
static int symbol_count = 0;

int get_symbol_index(const char* name) {
    if (!name) return -1;
    for (int i = 0; i < symbol_count; i++) {
        if (symbol_table[i].name && strcmp(symbol_table[i].name, name) == 0) {
            return i;
        }
    }
    return -1; // Symbole non trouvé
}

int add_symbol(const char* name) {
    int idx = get_symbol_index(name);
    if (idx != -1) return idx;
    if (symbol_count >= 512) return 511;
    
    symbol_table[symbol_count].name = (char*)name;
    symbol_table[symbol_count].type = symbol_count; // Store index in type field as placeholder
    return symbol_count++;
}

int get_symbol_count(void) {
    return symbol_count;
}

void reset_symbols() {
    symbol_count = 0;
}
