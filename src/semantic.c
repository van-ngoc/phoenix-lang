//semantic.c
#include "ast.h"
#include "phx_errors.h"
#include "symbols.h"
#include "semantic.h"
#include <string.h>
#include <stdio.h>

static int is_abi_symbolic_const(const char* name) {
    if (!name) return 0;
    if (strncmp(name, "SYS_", 4) != 0 && strncmp(name, "ERR_", 4) != 0) return 0;
    if (name[4] == '\0') return 0;
    for (const char* p = name + 4; *p; p++) {
        if (!((*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_')) return 0;
    }
    return 1;
}

static int is_builtin_namespace(const char* name) {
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
           strcmp(name, "Syscall") == 0 ||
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
           strcmp(name, "Std") == 0;
}

static char import_seg_buf[1024][64];
static int import_seg_count = 0;

static void add_global_symbol(const char* name);

static void register_import_segments(const char* path) {
    if (!path || !*path) return;
    add_global_symbol(path);
    const char* p = path;
    while (*p) {
        const char* dot = strchr(p, '.');
        size_t len = dot ? (size_t)(dot - p) : strlen(p);
        if (len > 0 && len < 64 && import_seg_count < 1024) {
            memcpy(import_seg_buf[import_seg_count], p, len);
            import_seg_buf[import_seg_count][len] = '\0';
            add_global_symbol(import_seg_buf[import_seg_count]);
            import_seg_count++;
        }
        if (!dot) break;
        p = dot + 1;
    }
}

static const char* global_symbols[2048];
static int global_symbol_count = 0;
static char priv_symbols[256][192];
static int priv_symbol_count = 0;

static void add_priv_symbol(const char* mod_name, const char* sym_name) {
    if (!mod_name || !sym_name || priv_symbol_count >= 256) return;
    snprintf(priv_symbols[priv_symbol_count++], 192, "%.90s.%.90s", mod_name, sym_name);
}

static int is_priv_symbol(const char* qualified) {
    if (!qualified) return 0;
    for (int i = 0; i < priv_symbol_count; i++) {
        if (strcmp(priv_symbols[i], qualified) == 0) return 1;
    }
    return 0;
}

static void collect_priv_symbols(Node* node) {
    if (!node) return;
    if (node->type == NODE_MODULE && node->name) {
        for (int i = 0; i < node->child_count; i++) {
            Node* ch = node->children[i];
            if (ch && ch->visibility == VIS_PRIV && ch->name) {
                add_priv_symbol(node->name, ch->name);
            }
            collect_priv_symbols(ch);
        }
        return;
    }
    for (int i = 0; i < node->child_count; i++) {
        collect_priv_symbols(node->children[i]);
    }
}

static void add_global_symbol(const char* name) {
    if (!name || global_symbol_count >= 2048) return;
    for (int i = 0; i < global_symbol_count; i++) {
        if (strcmp(global_symbols[i], name) == 0) return;
    }
    global_symbols[global_symbol_count++] = name;
}

static int is_global_symbol(const char* name) {
    if (!name) return 0;
    for (int i = 0; i < global_symbol_count; i++) {
        if (strcmp(global_symbols[i], name) == 0) return 1;
    }
    return 0;
}

static phx_error_t check_semantics_inner(Node* node, const char* current_mod) {
    if (!node) return ERR_SUCCESS;

    if (node->type == NODE_IMPORT || node->type == NODE_FLOAT ||
        node->type == NODE_BREAK || node->type == NODE_CONTINUE) {
        return ERR_SUCCESS;
    }
    if (node->type == NODE_PROGRAM || node->type == NODE_MODULE || node->type == NODE_VIEW) {
        const char* next_mod = (node->type == NODE_MODULE) ? node->name : current_mod;
        for (int i = 0; i < node->child_count; i++) {
            Node* ch = node->children[i];
            if (ch->type == NODE_LET && ch->name) {
                add_global_symbol(ch->name);
            } else if ((ch->type == NODE_IMPORT || ch->type == NODE_MODULE) && ch->name) {
                register_import_segments(ch->name);
            }
        }
        for (int i = 0; i < node->child_count; i++) {
            phx_error_t err = check_semantics_inner(node->children[i], next_mod);
            if (err != ERR_SUCCESS) return err;
        }
        return ERR_SUCCESS;
    }
    else if (node->type == NODE_TRY) {
        if (node->block) {
            phx_error_t err = check_semantics_inner(node->block, current_mod);
            if (err != ERR_SUCCESS) return err;
        }
        if (node->else_block) {
            if (node->name && node->name[0]) add_symbol(node->name);
            phx_error_t err = check_semantics_inner(node->else_block, current_mod);
            if (err != ERR_SUCCESS) return err;
        }
        return ERR_SUCCESS;
    }
    else if (node->type == NODE_CALL) {
        if (node->name && is_priv_symbol(node->name)) {
            int same_mod = 0;
            if (current_mod) {
                size_t mlen = strlen(current_mod);
                if (strncmp(node->name, current_mod, mlen) == 0 && node->name[mlen] == '.') {
                    same_mod = 1;
                }
            }
            if (!same_mod) {
                printf("Erreur Sémantique: Symbole privé '%s' inaccessible hors de son module.\n", node->name);
                return ERR_SCOPE_ERROR;
            }
        }
        for (int i = 0; i < node->child_count; i++) {
            phx_error_t err = check_semantics_inner(node->children[i], current_mod);
            if (err != ERR_SUCCESS) return err;
        }
        if (node->block) {
            phx_error_t err = check_semantics_inner(node->block, current_mod);
            if (err != ERR_SUCCESS) return err;
        }
        return ERR_SUCCESS;
    }
    else if (node->type == NODE_COMPONENT) {
        reset_symbols();
        if (node->block) {
            return check_semantics_inner(node->block, current_mod);
        }
        return ERR_SUCCESS;
    }
    else if (node->type == NODE_LAMBDA) {
        for (int i = 0; i < node->child_count; i++) {
            if (node->children[i]->type == NODE_ARG && node->children[i]->name) {
                add_symbol(node->children[i]->name);
            }
        }
        if (node->block) {
            return check_semantics_inner(node->block, current_mod);
        }
        return ERR_SUCCESS;
    }
    else if (node->type == NODE_FUNC) {
        // Nouvelle fonction : nouveau scope sémantique
        reset_symbols();
        
        // Enregistrer les arguments comme variables définies
        for (int i = 0; i < node->child_count - 1; i++) {
            add_symbol(node->children[i]->name);
        }
        
        // Vérifier le corps de la fonction (le dernier enfant)
        if (node->child_count > 0 && node->children[node->child_count - 1]->type == NODE_BLOCK) {
            phx_error_t err = check_semantics_inner(node->children[node->child_count - 1], current_mod);
            if (err != ERR_SUCCESS) return err;
        }
        return ERR_SUCCESS; // Fin du traitement pour ce noeud FUNC
    }
    else if (node->type == NODE_LET) {
        // Vérifier l'expression d'initialisation avant d'enregistrer le symbole
        for (int i = 0; i < node->child_count; i++) {
            phx_error_t err = check_semantics_inner(node->children[i], current_mod);
            if (err != ERR_SUCCESS) return err;
        }
        add_symbol(node->name);
        return ERR_SUCCESS;
    }
    else if (node->type == NODE_MEMBER) {
        if (node->child_count > 0) {
            Node* base = node->children[0];
            if (base->type == NODE_IDENTIFIER && (is_builtin_namespace(base->name) || is_global_symbol(base->name))) {
                return ERR_SUCCESS;
            }
            return check_semantics_inner(base, current_mod);
        }
        return ERR_SUCCESS;
    }
    else if (node->type == NODE_INDEX && node->name && strcmp(node->name, "[]") == 0) {
        for (int i = 0; i < node->child_count; i++) {
            phx_error_t err = check_semantics_inner(node->children[i], current_mod);
            if (err != ERR_SUCCESS) return err;
        }
        return ERR_SUCCESS;
    }
    else if (node->type == NODE_IDENTIFIER || node->type == NODE_INDEX) {
        if (is_builtin_namespace(node->name) || is_abi_symbolic_const(node->name) ||
            is_global_symbol(node->name) || get_symbol_index(node->name) != -1) {
            for (int i = 0; i < node->child_count; i++) {
                phx_error_t err = check_semantics_inner(node->children[i], current_mod);
                if (err != ERR_SUCCESS) return err;
            }
            return ERR_SUCCESS;
        }
        printf("Erreur Sémantique: Variable '%s' non définie.\n", node->name);
        return ERR_UNDEFINED_VARIABLE; 
    }

    // Parcourt récursivement tous les enfants pour les autres types de noeuds
    for (int i = 0; i < node->child_count; i++) {
        phx_error_t err = check_semantics_inner(node->children[i], current_mod);
        if (err != ERR_SUCCESS) return err;
    }
    
    // Si c'est un bloc ou fonction, vérifier aussi l'intérieur du bloc si existant
    if (node->block) {
        phx_error_t err = check_semantics_inner(node->block, current_mod);
        if (err != ERR_SUCCESS) return err;
    }

    if (node->else_block) {
        phx_error_t err = check_semantics_inner(node->else_block, current_mod);
        if (err != ERR_SUCCESS) return err;
    }
    
    if (node->condition) {
        phx_error_t err = check_semantics_inner(node->condition, current_mod);
        if (err != ERR_SUCCESS) return err;
    }
    
    return ERR_SUCCESS;
}

phx_error_t check_semantics(Node* node) {
    global_symbol_count = 0;
    import_seg_count = 0;
    priv_symbol_count = 0;
    collect_priv_symbols(node);
    return check_semantics_inner(node, NULL);
}
