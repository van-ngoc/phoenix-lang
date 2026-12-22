// src/utils.c
#include <string.h>
int has_flag(char** argv, const char* flag) {
    for (int i = 0; argv[i] != NULL; i++) {
        if (strcmp(argv[i], flag) == 0) return 1;
    }
    return 0;
}
