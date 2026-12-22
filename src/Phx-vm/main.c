#include <stdio.h>
#include <string.h>
#include "vm.h"

extern bool vm_load_binary(VMState *vm, const char *filename);
extern void vm_run(VMState *vm);

int main(int argc, char **argv) {
    if (argc < 2) {
        printf("Usage: phoenix_vm <binary.bin>\n");
        return 1;
    }

    VMState vm;
    memset(&vm, 0, sizeof(VMState));

    char filename[256];
    if (strstr(argv[1], ".bin") == NULL) {
        snprintf(filename, sizeof(filename), "%s.bin", argv[1]);
    } else {
        snprintf(filename, sizeof(filename), "%s", argv[1]);
    }

    if (!vm_load_binary(&vm, filename)) {
        printf("Erreur de chargement du binaire %s\n", filename);
        return 1;
    }

    vm_run(&vm);
    return 0;
}
