#include <string.h>
typedef struct {
    char name[32];
    int value;
    int is_initialized;
} Symbol;

Symbol global_symbols[100];
int symbol_count = 0;

void st_add_symbol(const char* name, int value) {
    strcpy(global_symbols[symbol_count].name, name);
    global_symbols[symbol_count].value = value;
    global_symbols[symbol_count].is_initialized = 1;
    symbol_count++;
}