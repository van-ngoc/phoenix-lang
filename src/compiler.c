//compiler.c
#include <stdio.h>
#include <stdlib.h>
#include "ast.h"
#include "compiler.h"
#include <stdint.h>
#include "vm.h"
#include "symbols.h"
#include <string.h>
#include "proto.h"

typedef struct {
    long patch_addresses[256]; // Positions dans le fichier à corriger
    int count;
} PatchStack;

static PatchStack stack = {0};

static void emit_jump(FILE* out, int opcode, PatchStack* ps) {
    ps->patch_addresses[ps->count++] = ftell(out); // Mémorise la position
    emit_instruction(out, opcode, 0);              // Émet avec adresse bidon
}

void emit_jump_if_false(FILE* out, PatchStack* ps) {
    emit_jump(out, OP_JUMP_IF_FALSE, ps);
}

void resolve_jump(FILE* out, PatchStack* ps) {
    long current_pos = ftell(out);
    long target_pos = ps->patch_addresses[--ps->count];
    
    // Aller à la position du saut et réécrire l'adresse
    fseek(out, target_pos + sizeof(uint32_t), SEEK_SET); // +sizeof(opcode)
    int32_t jump_target = (int32_t)((current_pos - 276) / sizeof(int));
    fwrite(&jump_target, sizeof(int32_t), 1, out);
    
    fseek(out, current_pos, SEEK_SET); // Revenir à la fin
}

static void emit_string_literal(FILE* out, const char* s) {
    if (!s) s = "";
    int len = (int)strlen(s) + 1;
    int int_count = (len + (int)sizeof(int) - 1) / (int)sizeof(int);
    
    emit_instruction(out, OP_PUSH_STR, len);
    
    for (int i = 0; i < int_count; i++) {
        int chunk = 0;
        int offset = i * (int)sizeof(int);
        int remaining = len - offset;
        int to_copy = remaining < (int)sizeof(int) ? remaining : (int)sizeof(int);
        if (to_copy > 0) {
            memcpy(&chunk, s + offset, (size_t)to_copy);
        }
        fwrite(&chunk, sizeof(int), 1, out);
    }
}

typedef struct {
    char name[256];
    long address; // instruction offset
} FunctionEntry;

typedef struct {
    char name[256];
    long file_pos;
} CallPatch;

static FunctionEntry func_table[2048];
static int func_count = 0;

static CallPatch call_patches[8192];
static int call_patch_count = 0;
static Node* g_ast_root = NULL;

typedef struct {
    char name[128];
    int kind; // 1 = int const/global, 2 = string, 3 = namespace
    int int_val;
    char str_val[256];
} CompilerGlobal;

static CompilerGlobal cg_globals[1024];
static int cg_global_count = 0;

static void cg_add_global(const char* name, int kind, int ival, const char* sval) {
    if (!name || !name[0]) return;
    for (int i = 0; i < cg_global_count; i++) {
        if (strcmp(cg_globals[i].name, name) == 0) {
            if (kind == 1 || kind == 2) {
                cg_globals[i].kind = kind;
                cg_globals[i].int_val = ival;
                if (sval) snprintf(cg_globals[i].str_val, sizeof(cg_globals[i].str_val), "%.255s", sval);
            }
            return;
        }
    }
    if (cg_global_count < 1024) {
        snprintf(cg_globals[cg_global_count].name, sizeof(cg_globals[cg_global_count].name), "%.127s", name);
        cg_globals[cg_global_count].kind = kind;
        cg_globals[cg_global_count].int_val = ival;
        cg_globals[cg_global_count].str_val[0] = '\0';
        if (sval) snprintf(cg_globals[cg_global_count].str_val, sizeof(cg_globals[cg_global_count].str_val), "%.255s", sval);
        cg_global_count++;
    }
}

static void cg_add_namespace_segments(const char* path) {
    if (!path || !*path) return;
    cg_add_global(path, 3, 0, path);
    const char* p = path;
    while (*p) {
        const char* dot = strchr(p, '.');
        size_t len = dot ? (size_t)(dot - p) : strlen(p);
        if (len > 0 && len < 128) {
            char seg[128];
            memcpy(seg, p, len);
            seg[len] = '\0';
            cg_add_global(seg, 3, 0, seg);
        }
        if (!dot) break;
        p = dot + 1;
    }
}

static CompilerGlobal* cg_find_global(const char* name) {
    if (!name) return NULL;
    for (int i = 0; i < cg_global_count; i++) {
        if (strcmp(cg_globals[i].name, name) == 0) return &cg_globals[i];
    }
    return NULL;
}

static void collect_compiler_globals(Node* node) {
    if (!node) return;
    if (node->type == NODE_PROGRAM || node->type == NODE_MODULE || node->type == NODE_VIEW) {
        if (node->type == NODE_MODULE && node->name) {
            cg_add_namespace_segments(node->name);
        }
        for (int i = 0; i < node->child_count; i++) {
            Node* ch = node->children[i];
            if (!ch) continue;
            if (ch->type == NODE_LET && ch->name) {
                int iv = 0;
                int k = 1;
                const char* sv = NULL;
                if (ch->child_count > 0 && ch->children[0]) {
                    Node* init = ch->children[0];
                    if (init->type == NODE_ARG) iv = init->value;
                    else if (init->type == NODE_STRING && init->name) { k = 2; sv = init->name; }
                    else if (init->type == NODE_UNARY && init->value == TOK_MINUS &&
                             init->child_count == 1 && init->children[0]->type == NODE_ARG) {
                        iv = -init->children[0]->value;
                    }
                }
                cg_add_global(ch->name, k, iv, sv);
            } else if (ch->type == NODE_IMPORT && ch->name) {
                cg_add_namespace_segments(ch->name);
            } else if (ch->type == NODE_MODULE || ch->type == NODE_VIEW) {
                collect_compiler_globals(ch);
            }
        }
    }
}

typedef struct {
    int start_addr;
    PatchStack breaks;
} LoopFrame;

static LoopFrame loop_stack[32];
static int loop_depth = 0;

static int is_abi_symbolic_const(const char* name, int* out_id) {
    if (!name) return 0;
    int base = 0;
    if (strncmp(name, "SYS_", 4) == 0) base = 0x1000;
    else if (strncmp(name, "ERR_", 4) == 0) base = 0x2000;
    else return 0;
    if (name[4] == '\0') return 0;
    unsigned int h = 2166136261u;
    for (const char* p = name + 4; *p; p++) {
        if (!((*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_')) return 0;
        h ^= (unsigned char)(*p);
        h *= 16777619u;
    }
    if (out_id) *out_id = base + (int)(h & 0x0FFFu);
    return 1;
}

static int is_builtin_namespace_name(const char* name) {
    if (!name) return 0;
    return strcmp(name, "System") == 0 ||
           strcmp(name, "Log") == 0 ||
           strcmp(name, "Parser") == 0 ||
           strcmp(name, "Optimizer") == 0 ||
           strcmp(name, "GPU") == 0 ||
           strcmp(name, "Memory") == 0 ||
           strcmp(name, "Generator") == 0 ||
           strcmp(name, "File") == 0 ||
           strcmp(name, "Window") == 0 ||
           strcmp(name, "WindowManager") == 0 ||
           strcmp(name, "UI") == 0 ||
           strcmp(name, "Workspace") == 0 ||
           strcmp(name, "LeftSidebar") == 0 ||
           strcmp(name, "RightSidebar") == 0 ||
           strcmp(name, "Editor") == 0 ||
           strcmp(name, "Layout") == 0 ||
           strcmp(name, "Menu") == 0 ||
           strcmp(name, "Action") == 0 ||
           strcmp(name, "History") == 0 ||
           strcmp(name, "Model") == 0 ||
           strcmp(name, "Audio") == 0 ||
           strcmp(name, "Store") == 0 ||
           strcmp(name, "FilePicker") == 0 ||
           strcmp(name, "AIEngine") == 0 ||
           strcmp(name, "Color") == 0 ||
           strcmp(name, "Wayland") == 0 ||
           strcmp(name, "OS") == 0 ||
           strcmp(name, "Env") == 0 ||
           strcmp(name, "Vulkan") == 0 ||
           strcmp(name, "EGL") == 0 ||
           strcmp(name, "Display") == 0 ||
           strcmp(name, "Protocol") == 0 ||
           strcmp(name, "Timer") == 0 ||
           strcmp(name, "Backup") == 0 ||
           strcmp(name, "Compiler") == 0 ||
           strcmp(name, "AI") == 0 ||
           strcmp(name, "Debugger") == 0 ||
           strcmp(name, "Production") == 0 ||
           strcmp(name, "MultiCore_Optimized") == 0 ||
           strcmp(name, "Device") == 0 ||
           strcmp(name, "Kernels") == 0 ||
           strcmp(name, "Hardware") == 0 ||
           strcmp(name, "Inference") == 0 ||
           strcmp(name, "RAM") == 0 ||
           strcmp(name, "Ollama") == 0 ||
           strcmp(name, "HF") == 0 ||
           strcmp(name, "Aria2c") == 0 ||
           strcmp(name, "Index") == 0 ||
           strcmp(name, "AutoDetect") == 0 ||
           strcmp(name, "Math") == 0 ||
           strcmp(name, "Net") == 0 ||
           strcmp(name, "PTR") == 0 ||
           strcmp(name, "SILICON") == 0 ||
           strcmp(name, "MATH") == 0 ||
           strcmp(name, "DOMAIN") == 0 ||
           strcmp(name, "ARENA") == 0 ||
           strcmp(name, "VAULT") == 0 ||
           strcmp(name, "AFX") == 0 ||
           strcmp(name, "LOGIC") == 0 ||
           strcmp(name, "Logic") == 0 ||
           strcmp(name, "SYSCALL") == 0 ||
           strcmp(name, "Syscalls") == 0 ||
           strcmp(name, "STR") == 0 ||
           strcmp(name, "NATURAL") == 0 ||
           strcmp(name, "EBNF") == 0 ||
           strcmp(name, "FS") == 0 ||
           strcmp(name, "Precision") == 0 ||
           strcmp(name, "Arena") == 0 ||
           strcmp(name, "ArenaMode") == 0 ||
           strcmp(name, "Bytecode") == 0 ||
           strcmp(name, "FactTable") == 0 ||
           strcmp(name, "Std") == 0 ||
           strcmp(name, "Syscall") == 0;
}

static int is_builtin_ui_widget_name(const char* name) {
    if (!name) return 0;
    return strcmp(name, "Panel") == 0 ||
           strcmp(name, "Section") == 0 ||
           strcmp(name, "Button") == 0 ||
           strcmp(name, "List") == 0 ||
           strcmp(name, "Input") == 0 ||
           strcmp(name, "Dropdown") == 0 ||
           strcmp(name, "ChatDisplay") == 0 ||
           strcmp(name, "PromptBox") == 0 ||
           strcmp(name, "Label") == 0 ||
           strcmp(name, "Text") == 0 ||
           strcmp(name, "ChatBox") == 0 ||
           strcmp(name, "InputBox") == 0;
}

void add_function(const char* name, long address) {
    if (!name) return;
    // Si la fonction existe déjà (ex: process main() après un stub fn main()), mettre à jour son adresse
    for (int i = 0; i < func_count; i++) {
        if (strcmp(func_table[i].name, name) == 0) {
            func_table[i].address = address;
            return;
        }
    }
    if (func_count >= 2048) return;
    strncpy(func_table[func_count].name, name, sizeof(func_table[func_count].name) - 1);
    func_table[func_count].name[sizeof(func_table[func_count].name) - 1] = '\0';
    func_table[func_count].address = address;
    func_count++;
}

long get_function_address(const char* name) {
    if (!name) return -1;
    for (int i = 0; i < func_count; i++) {
        if (strcmp(func_table[i].name, name) == 0) return func_table[i].address;
    }
    return -1;
}

static Node* find_function_in_ast(Node* node, const char* func_name, const char* mod_prefix) {
    if (!node || !func_name) return NULL;
    if (node->type == NODE_IMPORT) {
        return NULL;
    }
    if (node->type == NODE_PROGRAM) {
        for (int i = 0; i < node->child_count; i++) {
            Node* found = find_function_in_ast(node->children[i], func_name, mod_prefix);
            if (found) return found;
        }
    } else if (node->type == NODE_MODULE || node->type == NODE_VIEW) {
        for (int i = 0; i < node->child_count; i++) {
            Node* found = find_function_in_ast(node->children[i], func_name, node->name);
            if (found) return found;
        }
    } else if ((node->type == NODE_FUNC || node->type == NODE_COMPONENT) && node->name) {
        if (strcmp(node->name, func_name) == 0) return node;
        if (mod_prefix) {
            char qualified[256];
            snprintf(qualified, sizeof(qualified), "%s.%s", mod_prefix, node->name);
            if (strcmp(qualified, func_name) == 0) return node;
        }
    }
    return NULL;
}

int ast_has_function(Node* ast, const char* func_name) {
    return find_function_in_ast(ast, func_name, NULL) != NULL;
}

static Node* find_first_function_in_ast(Node* node) {
    if (!node) return NULL;
    if (node->type == NODE_FUNC || node->type == NODE_COMPONENT) return node;
    if (node->type == NODE_PROGRAM || node->type == NODE_MODULE || node->type == NODE_VIEW) {
        for (int i = 0; i < node->child_count; i++) {
            Node* found = find_first_function_in_ast(node->children[i]);
            if (found) return found;
        }
    }
    return NULL;
}

const char* ast_get_first_function(Node* ast) {
    Node* fn = find_first_function_in_ast(ast);
    return (fn && fn->name) ? fn->name : NULL;
}

int ast_get_function_arity(Node* ast, const char* func_name) {
    Node* fn = find_function_in_ast(ast, func_name, NULL);
    if (!fn || fn->type == NODE_COMPONENT || fn->child_count <= 0) return 0;
    return fn->child_count - 1;
}

static int is_struct_literal_node(Node* node) {
    if (!node || node->type != NODE_CALL || !node->name || !node->block) return 0;
    if (node->child_count != 0) return 0;
    if (is_builtin_ui_widget_name(node->name)) return 0;
    if (g_ast_root && ast_has_function(g_ast_root, node->name)) return 0;
    if (node->block->child_count == 0) return 1;
    return node->block->children[0]->type == NODE_PROP;
}

static int is_native_call_node(Node* node) {
    if (!node || node->type != NODE_CALL || !node->name) return 0;
    if (strcmp(node->name, "printf") == 0) return 0;
    if (is_struct_literal_node(node)) return 0;
    if (node->name[0] == '@') return 1;
    if (is_builtin_ui_widget_name(node->name) && get_function_address(node->name) == -1) return 1;
    if (strchr(node->name, '.') != NULL && get_function_address(node->name) == -1 &&
        (!g_ast_root || !ast_has_function(g_ast_root, node->name))) return 1;
    if (g_ast_root && !ast_has_function(g_ast_root, node->name)) return 1;
    return 0;
}

static void compile_node_ctx(Node* node, FILE* out, const char* current_module);

static void compile_expr_block(Node* blk, FILE* out, const char* current_module) {
    if (!blk || blk->child_count == 0) {
        emit_instruction(out, OP_PUSH, 0);
        return;
    }
    for (int i = 0; i < blk->child_count - 1; i++) {
        Node* stmt = blk->children[i];
        compile_node_ctx(stmt, out, current_module);
        if ((stmt->type == NODE_CALL && stmt->name && strcmp(stmt->name, "printf") != 0) ||
            stmt->type == NODE_PROP) {
            emit_instruction(out, OP_POP, 0);
        }
    }
    compile_node_ctx(blk->children[blk->child_count - 1], out, current_module);
}

static void compile_node_ctx(Node* node, FILE* out, const char* current_module) {
    if (node == NULL) return;

    if (node->type == NODE_IMPORT) {
        return;
    }
    if (node->type == NODE_PROGRAM) {
        for (int i = 0; i < node->child_count; i++) {
            compile_node_ctx(node->children[i], out, NULL);
        }
    }
    else if (node->type == NODE_MODULE || node->type == NODE_VIEW) {
        for (int i = 0; i < node->child_count; i++) {
            compile_node_ctx(node->children[i], out, node->name);
        }
    }
    else if (node->type == NODE_COMPONENT) {
        long current_addr = (ftell(out) - 276) / sizeof(int);
        add_function(node->name, current_addr);
        if (current_module && current_module[0] != '\0') {
            char qualified[128];
            snprintf(qualified, sizeof(qualified), "%s.%s", current_module, node->name);
            add_function(qualified, current_addr);
        }
        reset_symbols();
        emit_instruction(out, OP_ENTRY, 0);
        if (node->block) {
            compile_node_ctx(node->block, out, current_module);
        }
        emit_string_literal(out, node->name);
        emit_instruction(out, OP_RET, 0);
    }
    else if (node->type == NODE_WIDGET) {
        for (int i = 0; i < node->child_count; i++) {
            compile_node_ctx(node->children[i], out, current_module);
        }
        emit_string_literal(out, node->name);
        emit_instruction(out, OP_CALL_NATIVE, node->child_count);
        emit_instruction(out, OP_POP, 0);
        if (node->block) {
            compile_node_ctx(node->block, out, current_module);
        }
    }
    else if (node->type == NODE_PROP) {
        if (node->child_count > 0) {
            compile_node_ctx(node->children[0], out, current_module);
        } else {
            emit_instruction(out, OP_PUSH, 0);
        }
    }
    else if (node->type == NODE_LAMBDA) {
        emit_string_literal(out, "<lambda>");
    }
    else if (node->type == NODE_FUNC) {
        // Enregistrer l'adresse de cette fonction (nom court + nom qualifié si dans un module)
        long current_addr = (ftell(out) - 276) / sizeof(int);
        add_function(node->name, current_addr);
        if (current_module && current_module[0] != '\0') {
            char qualified[128];
            snprintf(qualified, sizeof(qualified), "%s.%s", current_module, node->name);
            add_function(qualified, current_addr);
        }
        
        // Reset symbols (locals variables) for this new function frame
        reset_symbols();
        
        int num_args = node->child_count > 0 ? node->child_count - 1 : 0;
        long entry_pos = ftell(out);
        emit_instruction(out, OP_ENTRY, num_args);
        
        // Register arguments as local variables
        // Child 0 to child_count-2 are NODE_ARG
        for (int i = 0; i < node->child_count - 1; i++) {
            add_symbol(node->children[i]->name);
        }
        
        // Compile the block (last child)
        if (node->child_count > 0 && node->children[node->child_count - 1]->type == NODE_BLOCK) {
            compile_node_ctx(node->children[node->child_count - 1], out, current_module);
        }

        // Patch OP_ENTRY with (num_args & 0xFF) | (local_slots << 8)
        int local_slots = get_symbol_count();
        if (local_slots < 32) local_slots = 32;
        long end_pos = ftell(out);
        fseek(out, entry_pos + (long)sizeof(uint32_t), SEEK_SET);
        int32_t packed_entry = (int32_t)((num_args & 0xFF) | ((local_slots & 0xFFFF) << 8));
        fwrite(&packed_entry, sizeof(int32_t), 1, out);
        fseek(out, end_pos, SEEK_SET);
        
        // Toujours émettre une valeur de retour par défaut + RET
        emit_instruction(out, OP_PUSH, 0);
        emit_instruction(out, OP_RET, 0);
    }
    else if (node->type == NODE_BLOCK) {
        for (int i = 0; i < node->child_count; i++) {
            Node* stmt = node->children[i];
            compile_node_ctx(stmt, out, current_module);
            if ((stmt->type == NODE_CALL && stmt->name && strcmp(stmt->name, "printf") != 0) ||
                stmt->type == NODE_PROP ||
                stmt->type == NODE_TRY_PROP ||
                (stmt->type == NODE_IF && stmt->name && strcmp(stmt->name, "if_expr") == 0)) {
                emit_instruction(out, OP_POP, 0);
            }
        }
    }
    else if (node->type == NODE_ASSIGN) {
        Node* target = node->children[0];
        if (target->type == NODE_INDEX) {
            if (target->name && strcmp(target->name, "[]") == 0 && target->child_count >= 2) {
                compile_node_ctx(target->children[0], out, current_module);
                compile_node_ctx(target->children[1], out, current_module);
                compile_node_ctx(node->children[1], out, current_module);
                emit_instruction(out, OP_STORE_ELEM, 0);
            } else {
                int var_idx = get_symbol_index(target->name);
                if (var_idx < 0) var_idx = 0;
                emit_instruction(out, OP_LOAD, var_idx);
                compile_node_ctx(target->children[0], out, current_module); // index
                compile_node_ctx(node->children[1], out, current_module);   // value
                emit_instruction(out, OP_STORE_ELEM, 0);
            }
        } else if (target->type == NODE_MEMBER && target->child_count >= 1) {
            compile_node_ctx(target->children[0], out, current_module);
            emit_string_literal(out, target->name);
            compile_node_ctx(node->children[1], out, current_module);
            emit_instruction(out, OP_SET_PROP, 0);
        } else if (target->type == NODE_CALL && target->name && strcmp(target->name, "PTR.READ64") == 0 && target->child_count >= 1) {
            compile_node_ctx(target->children[0], out, current_module);
            emit_instruction(out, OP_PUSH, 0);
            compile_node_ctx(node->children[1], out, current_module);
            emit_string_literal(out, "PTR.WRITE64");
            emit_instruction(out, OP_CALL_NATIVE, 3);
            emit_instruction(out, OP_POP, 0);
        } else {
            char* var_name = target->name;
            int var_idx = add_symbol(var_name);
            compile_node_ctx(node->children[1], out, current_module);
            emit_instruction(out, OP_STORE, var_idx);
        }
    }
    else if (node->type == NODE_IDENTIFIER) {
        int idx = get_symbol_index(node->name);
        int abi_id = 0;
        if (idx != -1) {
            emit_instruction(out, OP_LOAD, idx);
        } else if (is_builtin_namespace_name(node->name)) {
            emit_string_literal(out, node->name);
        } else if (is_abi_symbolic_const(node->name, &abi_id)) {
            emit_instruction(out, OP_PUSH, abi_id);
        } else {
            CompilerGlobal* g = cg_find_global(node->name);
            if (g) {
                if (g->kind == 1) emit_instruction(out, OP_PUSH, g->int_val);
                else emit_string_literal(out, g->str_val[0] ? g->str_val : node->name);
            } else {
                printf("Erreur de compilation: variable '%s' non définie.\n", node->name);
                emit_instruction(out, OP_LOAD, 0);
            }
        }
    }
    else if (node->type == NODE_MEMBER) {
        if (node->child_count > 0) {
            compile_node_ctx(node->children[0], out, current_module);
            emit_string_literal(out, node->name);
            emit_instruction(out, OP_GET_PROP, 0);
        }
    }
    else if (node->type == NODE_ARRAY) {
        int size = node->child_count;
        for (int i = 0; i < size; i++) {
            compile_node_ctx(node->children[i], out, current_module);
        }
        emit_instruction(out, OP_ALLOC_ARRAY, size);
    }
    else if (node->type == NODE_INDEX) {
        if (node->name && strcmp(node->name, "[]") == 0 && node->child_count >= 2) {
            compile_node_ctx(node->children[0], out, current_module);
            compile_node_ctx(node->children[1], out, current_module);
            emit_instruction(out, OP_LOAD_ELEM, 0);
        } else {
            int var_idx = get_symbol_index(node->name);
            if (var_idx < 0) var_idx = 0;
            emit_instruction(out, OP_LOAD, var_idx);
            compile_node_ctx(node->children[0], out, current_module);
            emit_instruction(out, OP_LOAD_ELEM, 0);
        }
    }
    else if (node->type == NODE_ARG) {
        emit_instruction(out, OP_PUSH, node->value);
    }
    else if (node->type == NODE_FLOAT) {
        float fv = node->name ? strtof(node->name, NULL) : 0.0f;
        int32_t bits = 0;
        memcpy(&bits, &fv, sizeof(int32_t));
        emit_instruction(out, OP_PUSH_FLOAT, bits);
    }
    else if (node->type == NODE_TRY_PROP) {
        if (node->child_count > 0) {
            compile_node_ctx(node->children[0], out, current_module);
            emit_instruction(out, OP_TRY_PROP, 0);
        }
    }
    else if (node->type == NODE_TRY) {
        PatchStack catch_ps = {0};
        PatchStack end_ps = {0};
        emit_jump(out, OP_TRY_PUSH, &catch_ps);
        if (node->block) compile_node_ctx(node->block, out, current_module);
        emit_instruction(out, OP_TRY_POP, 0);
        emit_jump(out, OP_JUMP, &end_ps);
        resolve_jump(out, &catch_ps);
        if (node->else_block) {
            int err_var_idx = add_symbol((node->name && node->name[0]) ? node->name : "_err");
            emit_instruction(out, OP_STORE, err_var_idx);
            compile_node_ctx(node->else_block, out, current_module);
        } else {
            emit_instruction(out, OP_POP, 0);
        }
        resolve_jump(out, &end_ps);
    }
    else if (node->type == NODE_CAST) {
        if (node->child_count > 0) {
            compile_node_ctx(node->children[0], out, current_module);
            if (node->value == 1) emit_instruction(out, OP_TO_INT, 0);
            else if (node->value == 2) emit_instruction(out, OP_TO_FLOAT, 0);
            else if (node->value == 3) emit_instruction(out, OP_TO_F32_PTR, 0);
        }
    }
    else if (node->type == NODE_ADDR) {
        if (node->child_count > 0) {
            Node* inner = node->children[0];
            if (inner->type == NODE_IDENTIFIER) {
                int idx = get_symbol_index(inner->name);
                if (idx >= 0) emit_instruction(out, OP_ADDR_LOCAL, idx);
                else emit_instruction(out, OP_PUSH, 0);
            } else if (inner->type == NODE_MEMBER && inner->child_count >= 1) {
                compile_node_ctx(inner->children[0], out, current_module);
                emit_string_literal(out, inner->name);
                emit_instruction(out, OP_ADDR_PROP, 0);
            } else if (inner->type == NODE_INDEX) {
                if (inner->name && strcmp(inner->name, "[]") == 0 && inner->child_count >= 2) {
                    compile_node_ctx(inner->children[0], out, current_module);
                    compile_node_ctx(inner->children[1], out, current_module);
                    emit_instruction(out, OP_ADD, 0);
                } else {
                    int idx = get_symbol_index(inner->name);
                    if (idx < 0) idx = 0;
                    emit_instruction(out, OP_LOAD, idx);
                    if (inner->child_count > 0) {
                        compile_node_ctx(inner->children[0], out, current_module);
                        emit_instruction(out, OP_ADD, 0);
                    }
                }
            } else {
                compile_node_ctx(inner, out, current_module);
            }
        } else {
            emit_instruction(out, OP_PUSH, 0);
        }
    }
    else if (node->type == NODE_BREAK) {
        if (loop_depth > 0) {
            emit_jump(out, OP_JUMP, &loop_stack[loop_depth - 1].breaks);
        }
    }
    else if (node->type == NODE_CONTINUE) {
        if (loop_depth > 0) {
            emit_instruction(out, OP_JUMP, loop_stack[loop_depth - 1].start_addr);
        }
    }
    else if (node->type == NODE_STRING) {
        emit_string_literal(out, node->name);
    }
    else if (node->type == NODE_UNARY) {
        if (node->child_count > 0) {
            compile_node_ctx(node->children[0], out, current_module);
            if (node->value == TOK_BANG) emit_instruction(out, OP_NOT, 0);
            else if (node->value == TOK_MINUS) emit_instruction(out, OP_NEG, 0);
            else if (node->value == TOK_TILDE) emit_instruction(out, OP_BIT_NOT, 0);
        }
    }
    else if (node->type == NODE_CALL) {
        if (is_struct_literal_node(node)) {
            int nprops = 0;
            for (int i = 0; i < node->block->child_count; i++) {
                Node* ch = node->block->children[i];
                if (ch->type == NODE_PROP && ch->name) {
                    emit_string_literal(out, ch->name);
                    if (ch->child_count > 0) compile_node_ctx(ch->children[0], out, current_module);
                    else emit_instruction(out, OP_PUSH, 0);
                    nprops++;
                }
            }
            emit_instruction(out, OP_NEW_OBJ, nprops);
        } else if (strcmp(node->name, "printf") == 0) {
            // Compilation des arguments (printf spécifique)
            if (node->child_count > 0 && node->children[0]->type == NODE_STRING) {
                char* str = node->children[0]->name;
                int len = (int)strlen(str);
                int arg_idx = 1;
                for (int i = 0; i < len; i++) {
                    if (str[i] == '%' && (str[i+1] == 'c' || str[i+1] == 'd' || str[i+1] == 's')) {
                        if (arg_idx < node->child_count) {
                            compile_node_ctx(node->children[arg_idx], out, current_module);
                            if (str[i+1] == 'd') emit_instruction(out, OP_PRINT_INT, 0);
                            else if (str[i+1] == 's') emit_instruction(out, OP_PRINT_STR, 0);
                            else emit_instruction(out, OP_PRINT, 0);
                            arg_idx++;
                        }
                        i++; // skip 'c', 'd' or 's'
                    } else {
                        emit_instruction(out, OP_PUSH, (unsigned char)str[i]);
                        emit_instruction(out, OP_PRINT, 0);
                    }
                }
            }
        } else if (is_native_call_node(node)) {
            if (node->name[0] == '@') {
                // Appel de méthode chaîné ex: Compiler.analyze(fixed_code).has_errors()
                for (int i = 0; i < node->child_count; i++) {
                    compile_node_ctx(node->children[i], out, current_module);
                }
                emit_string_literal(out, node->name);
                emit_instruction(out, OP_CALL_NATIVE, node->child_count);
            } else {
                // Vérifier s'il s'agit d'un appel de méthode sur une variable locale (ex: app.render(...), result.has_errors())
                const char* dot = strchr(node->name, '.');
                int var_idx = -1;
                if (dot) {
                    char base[128];
                    size_t blen = (size_t)(dot - node->name);
                    if (blen < sizeof(base)) {
                        memcpy(base, node->name, blen);
                        base[blen] = '\0';
                        var_idx = get_symbol_index(base);
                    }
                }
                if (var_idx != -1 && dot) {
                    emit_instruction(out, OP_LOAD, var_idx);
                    for (int i = 0; i < node->child_count; i++) {
                        compile_node_ctx(node->children[i], out, current_module);
                    }
                    char method_name[128];
                    snprintf(method_name, sizeof(method_name), "@%s", dot + 1);
                    emit_string_literal(out, method_name);
                    emit_instruction(out, OP_CALL_NATIVE, node->child_count + 1);
                } else {
                    // Appel de fonction native statique (ex: System.check_dependencies, Panel, Section, Layout.grid)
                    for (int i = 0; i < node->child_count; i++) {
                        compile_node_ctx(node->children[i], out, current_module);
                    }
                    emit_string_literal(out, node->name);
                    emit_instruction(out, OP_CALL_NATIVE, node->child_count);
                    if (node->block) {
                        // Appliquer les propriétés clé: val du ui_block sur le handle retourné (Window / Widget)
                        // tout en conservant le handle parent au sommet de la pile
                        for (int i = 0; i < node->block->child_count; i++) {
                            Node* ch = node->block->children[i];
                            if (ch->type == NODE_PROP && ch->name) {
                                emit_instruction(out, OP_DUP, 0);
                                emit_string_literal(out, ch->name);
                                if (ch->child_count > 0) compile_node_ctx(ch->children[0], out, current_module);
                                else emit_instruction(out, OP_PUSH, 0);
                                emit_instruction(out, OP_SET_PROP, 0);
                            } else {
                                compile_node_ctx(ch, out, current_module);
                                if ((ch->type == NODE_CALL && ch->name && strcmp(ch->name, "printf") != 0) ||
                                    ch->type == NODE_TRY_PROP) {
                                    emit_instruction(out, OP_POP, 0);
                                }
                            }
                        }
                    }
                }
            }
        } else {
            // Appel de fonction utilisateur
            for (int i = 0; i < node->child_count; i++) {
                compile_node_ctx(node->children[i], out, current_module);
            }
            long addr = get_function_address(node->name);
            if (addr == -1 && call_patch_count < 8192) {
                strncpy(call_patches[call_patch_count].name, node->name, sizeof(call_patches[call_patch_count].name) - 1);
                call_patches[call_patch_count].name[sizeof(call_patches[call_patch_count].name) - 1] = '\0';
                call_patches[call_patch_count].file_pos = ftell(out);
                call_patch_count++;
                emit_instruction(out, OP_CALL, 0);
            } else {
                emit_instruction(out, OP_CALL, (int)addr);
            }
        }
    }
    else if (node->type == NODE_LET) {
        int var_idx = add_symbol(node->name);
        if (node->child_count > 0) compile_node_ctx(node->children[0], out, current_module);
        else emit_instruction(out, OP_PUSH, 0);
        emit_instruction(out, OP_STORE, var_idx);
    }
    else if (node->type == NODE_RETURN) {
        if (node->child_count > 0) compile_node_ctx(node->children[0], out, current_module);
        else emit_instruction(out, OP_PUSH, 0);
        emit_instruction(out, OP_RET, 0);
    }
    else if (node->type == NODE_WHILE) {
        long start_pos = ftell(out);
        long start_addr = (start_pos - 276) / sizeof(int);
        int my_loop = -1;
        if (loop_depth < 32) {
            my_loop = loop_depth++;
            loop_stack[my_loop].start_addr = (int)start_addr;
            loop_stack[my_loop].breaks.count = 0;
        }
        if (node->condition) compile_node_ctx(node->condition, out, current_module);
        emit_jump_if_false(out, &stack);
        if (node->block) compile_node_ctx(node->block, out, current_module);
        emit_instruction(out, OP_JUMP, (int)start_addr);
        resolve_jump(out, &stack);
        if (my_loop >= 0) {
            while (loop_stack[my_loop].breaks.count > 0) {
                resolve_jump(out, &loop_stack[my_loop].breaks);
            }
            loop_depth--;
        }
    }
    else if (node->type == NODE_IF) {
        int is_expr = (node->name && strcmp(node->name, "if_expr") == 0);
        if (node->condition) compile_node_ctx(node->condition, out, current_module);
        emit_jump_if_false(out, &stack);
        if (is_expr) {
            compile_expr_block(node->block, out, current_module);
        } else if (node->block) {
            compile_node_ctx(node->block, out, current_module);
        }
        if (node->else_block) {
            PatchStack else_end = {0};
            emit_jump(out, OP_JUMP, &else_end);
            resolve_jump(out, &stack);
            if (is_expr) {
                compile_expr_block(node->else_block, out, current_module);
            } else {
                compile_node_ctx(node->else_block, out, current_module);
            }
            resolve_jump(out, &else_end);
        } else {
            if (is_expr) {
                PatchStack else_end = {0};
                emit_jump(out, OP_JUMP, &else_end);
                resolve_jump(out, &stack);
                emit_instruction(out, OP_PUSH, 0);
                resolve_jump(out, &else_end);
            } else {
                resolve_jump(out, &stack);
            }
        }
    }
    else if (node->type == NODE_BINARY) {
        if (node->child_count == 2) {
            compile_node_ctx(node->children[0], out, current_module);
            compile_node_ctx(node->children[1], out, current_module);
            if (node->value == TOK_PLUS) emit_instruction(out, OP_ADD, 0);
            else if (node->value == TOK_MINUS) emit_instruction(out, OP_SUB, 0);
            else if (node->value == TOKEN_ASTERISK) emit_instruction(out, OP_MUL, 0);
            else if (node->value == TOK_SLASH) emit_instruction(out, OP_DIV, 0);
            else if (node->value == TOK_PERCENT) emit_instruction(out, OP_MOD, 0);
            else if (node->value == TOK_AND_AND) emit_instruction(out, OP_AND, 0);
            else if (node->value == TOK_OR_OR) emit_instruction(out, OP_OR, 0);
            else if (node->value == TOK_AMP) emit_instruction(out, OP_BIT_AND, 0);
            else if (node->value == TOK_PIPE) emit_instruction(out, OP_BIT_OR, 0);
            else if (node->value == TOK_CARET) emit_instruction(out, OP_BIT_XOR, 0);
            else if (node->value == TOK_SHL) emit_instruction(out, OP_SHL, 0);
            else if (node->value == TOK_SHR) emit_instruction(out, OP_SHR, 0);
            else if (node->value == TOK_LT) emit_instruction(out, OP_LESS_THAN, 0);
            else if (node->value == TOK_GT) emit_instruction(out, OP_GREATER_THAN, 0);
            else if (node->value == TOK_LE) emit_instruction(out, OP_LESS_EQUAL, 0);
            else if (node->value == TOK_GE) emit_instruction(out, OP_GREATER_EQUAL, 0);
            else if (node->value == TOK_EQ) emit_instruction(out, OP_EQUAL, 0);
            else if (node->value == TOK_NEQ) emit_instruction(out, OP_NOT_EQUAL, 0);
        }
    }
}

void compile_node(Node* node, FILE* out) {
    compile_node_ctx(node, out, NULL);
}

int generate_bytecode_with_entry(Node* node, FILE* out, const char* entry_func, const char* entry_source_arg, int pass_options) {
    if (node == NULL || out == NULL) return -1;

    // Réinitialiser les tables de compilation (indispensable pour appels récursifs/imbriqués)
    g_ast_root = node;
    func_count = 0;
    call_patch_count = 0;
    stack.count = 0;
    loop_depth = 0;
    cg_global_count = 0;
    collect_compiler_globals(node);

    unsigned char header[276];
    for (int i = 0; i < 276; i++) header[i] = 'A';
    fwrite(header, 1, 276, out);

    // Module sans fonction (déclarations struct/enum/const ou script top-level)
    if (entry_func == NULL || entry_func[0] == '\0') {
        compile_node_ctx(node, out, NULL);
        emit_instruction(out, OP_HALT, 0);
        for (int i = 0; i < call_patch_count; i++) {
            long target = get_function_address(call_patches[i].name);
            if (target != -1) {
                fseek(out, call_patches[i].file_pos + sizeof(int), SEEK_SET);
                int32_t addr32 = (int32_t)target;
                fwrite(&addr32, sizeof(int32_t), 1, out);
            }
        }
        fseek(out, 0, SEEK_END);
        return 0;
    }

    // Déterminer l'arité du point d'entrée pour empiler les arguments CLI si nécessaire
    Node* entry_node = find_function_in_ast(node, entry_func, NULL);
    int entry_arity = (entry_node && entry_node->child_count > 0) ? (entry_node->child_count - 1) : 0;

    if (entry_arity >= 1) {
        emit_string_literal(out, entry_source_arg ? entry_source_arg : "");
    }
    if (entry_arity >= 2) {
        emit_instruction(out, OP_PUSH, pass_options ? PHX_OPTIONS_HANDLE : 0);
    }

    // Bootstrap : CALL entry_func puis HALT
    PatchStack entry_patch = {0};
    entry_patch.patch_addresses[entry_patch.count++] = ftell(out);
    emit_instruction(out, OP_CALL, 0); // Patché après compilation de l'AST
    emit_instruction(out, OP_HALT, 0);

    // Compilation de l'AST entier
    compile_node_ctx(node, out, NULL);

    // Résolution des appels forward éventuels
    for (int i = 0; i < call_patch_count; i++) {
        long target = get_function_address(call_patches[i].name);
        if (target != -1) {
            fseek(out, call_patches[i].file_pos + sizeof(int), SEEK_SET);
            int32_t addr32 = (int32_t)target;
            fwrite(&addr32, sizeof(int32_t), 1, out);
        }
    }

    // Patch du saut vers le point d'entrée
    long entry_addr = get_function_address(entry_func);
    if (entry_addr == -1) {
        printf("Erreur critique: fonction '%s' manquante.\n", entry_func);
        return -1;
    }

    long target_pos = entry_patch.patch_addresses[0];
    fseek(out, target_pos + sizeof(int), SEEK_SET); // +sizeof(opcode)
    int32_t jump_target = (int32_t)entry_addr;
    fwrite(&jump_target, sizeof(int32_t), 1, out);
    fseek(out, 0, SEEK_END);

    return 0;
}

void generate_bytecode(Node* node, FILE* out) {
    generate_bytecode_with_entry(node, out, "main", NULL, 0);
}
