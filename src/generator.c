#include "ast.h"
#include "opcodes.h" 
#include "compiler.h"

void gen_generate_bytecode(Node* node, FILE* out) {
    if (node->type == NODE_CALL) {
        // 1. D'abord, on génère le code pour les arguments (Reverse order for stack)
        for (int i = node->child_count - 1; i >= 0; i--) {
            gen_generate_bytecode(node->children[i], out);
        }
        
        // 2. Ensuite, on émet l'opcode de la fonction
        //uint32_t op = find_opcode(node->name); // Fonction de lookup que nous avons faite
        //emit_instruction(out, op, 0); 
    }
    else if (node->type == NODE_ARG) {
        // 3. Pour chaque argument, on émet un PUSH
        emit_instruction(out, OP_PUSH, node->value);
    }
}

// Utilisation de la structure PatchStack pour gérer les sauts conditionnels
//void resolve_jump(FILE* out, PatchStack* ps) {
//    long current_pos = ftell(out);
//    long target_pos = ps->patch_addresses[--ps->count];
//    fseek(out, target_pos + 4, SEEK_SET); 
//    fwrite(&current_pos, sizeof(int32_t), 1, out);
//    fseek(out, current_pos, SEEK_SET);
//}