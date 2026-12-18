//src/instructions.c
#include <stdio.h>
#include "compiler.h"

// Assurez-vous d'avoir une structure pour stocker vos instructions générées
void emit_instruction(FILE* out, int opcode, int arg) {
    // Écriture binaire des instructions
    fwrite(&opcode, sizeof(int), 1, out);
    fwrite(&arg, sizeof(int), 1, out);
}

void emit_condition(FILE* out, Node* cond) {
    if (cond == NULL) return;
    // Logique pour générer l'instruction de saut conditionnel
    emit_instruction(out, 10, 0); // Opcode d'exemple
}
