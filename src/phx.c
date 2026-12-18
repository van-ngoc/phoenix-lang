#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int phx_main(int argc, char *argv[]) {
    if (argc < 3) {
        printf("Usage: phx <source.phx> <output_name>\n");
        return 1;
    }

    char command[300];
    char bin_file[256];
    snprintf(bin_file, sizeof(bin_file), "%s.bin", argv[2]);

    // Étape 1 : Assembler
    snprintf(command, sizeof(command), "./phoenix_vm %s", bin_file);
    if (system(command) != 0) return 1;

    // Étape 2 : Exécuter
    snprintf(command, sizeof(command), "./phoenix_vm %s", bin_file);
    // ... dans phx.c ...
    printf("--- Fin de l'exécution de %s ---\n", argv[1]);
    return system(command);
}
