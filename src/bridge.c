//bridge.c
#include <stdio.h>
#include "prod_runtime.h"
#include "vm.h" // Assurez-vous que vm.h contient les prototypes

// Implémentation du dessin de rectangle (Bridge vers le système graphique)
void my_c_draw_rect_implementation(int* stack, int val) {
    (void)stack;
    (void)val;
    printf("[BRIDGE] Appel système : Rendu d'un rectangle à l'écran.\n");
    // Ici, vous ajouteriez l'appel à votre bibliothèque graphique (ex: SDL/OpenGL/X11)
}

// Implémentation de la création de fenêtre
void my_c_window_impl(int* stack, int val) {
    (void)stack;
    (void)val;
    printf("[BRIDGE] Appel système : Initialisation de la fenêtre graphique.\n");
    // Ici, logique d'initialisation du contexte fenêtre
}

// --- Fonctions de support pour la VM ---

#include <stdlib.h>
#include <string.h>

void vm_init(VMState* vm) {
    if (vm == NULL) return;
    vm->ip = 0;
    vm->running = 1;
    vm->stack = calloc(32768, sizeof(int));
    vm->sp = 0;
    vm->code = NULL;
    vm->code_size = 0;
    vm->frame_count = 0;
    vm->try_depth = 0;
    vm->locals = calloc(PHX_MAX_LOCALS, sizeof(int));
    vm->locals_count = 0;
    vm->strings = calloc(PHX_MAX_STRINGS, sizeof(char*));
    vm->str_buckets = malloc(PHX_STR_HASH_SIZE * sizeof(int));
    if (vm->str_buckets) memset(vm->str_buckets, -1, PHX_STR_HASH_SIZE * sizeof(int));
    vm->str_next = malloc(PHX_MAX_STRINGS * sizeof(int));
    if (vm->str_next) memset(vm->str_next, -1, PHX_MAX_STRINGS * sizeof(int));
    vm->string_count = 0;
    vm->heap = calloc(PHX_MAX_HEAP, sizeof(int));
    vm->heap_ptr = 0;
    vm->floats = calloc(PHX_MAX_FLOATS, sizeof(double));
    vm->float_count = 0;
    vm->objects = calloc(PHX_MAX_OBJECTS, sizeof(PhxObject));
    vm->object_count = 0;
    vm->prop_refs = calloc(16384, sizeof(PhxPropRef));
    vm->prop_ref_count = 0;
    memset(vm->files, 0, sizeof(vm->files));
    vm->opt_flag_count = 0;
    vm->parsed_ast_count = 0;
    vm->binary_count = 0;
    vm->window_count = 0;
    vm->pending_widget_count = 0;
    vm->gpu_device[0] = '\0';
    vm->gpu_memory[0] = '\0';
    vm->analysis_result_count = 0;
    vm->fix_attempts = 0;
    memset(vm->reg64, 0, sizeof(vm->reg64));
    vm->ptr64_table = calloc(PHX_MAX_PTR64, sizeof(uint64_t));
    vm->ptr64_sizes = calloc(PHX_MAX_PTR64, sizeof(size_t));
    vm->ptr64_owned = calloc(PHX_MAX_PTR64, 1);
    vm->ptr64_elem_kind = calloc(PHX_MAX_PTR64, 1);
    vm->ptr64_arena_id = malloc(PHX_MAX_PTR64 * sizeof(int));
    if (vm->ptr64_arena_id) {
        for (int i = 0; i < PHX_MAX_PTR64; i++) vm->ptr64_arena_id[i] = -1;
    }
    vm->ptr64_arena_gen = calloc(PHX_MAX_PTR64, sizeof(uint32_t));
    vm->ptr64_alive = calloc(PHX_MAX_PTR64, 1);
    vm->ptr64_rc_obj = calloc(PHX_MAX_PTR64, sizeof(void*));
    vm->ptr64_count = 0;
    vm->raw_arena = (uint8_t*)calloc(1, PHX_RAW_ARENA_SIZE);
    vm->raw_arena_pos = 0;
    memset(vm->arenas, 0, sizeof(vm->arenas));
    vm->arena_count = 0;
    memset(vm->afx_last_hash, '0', 64);
    vm->afx_last_hash[64] = '\0';
    vm->afx_count = 0;
    vm->vm_ticks = 1;
    memset(vm->logic_facts, 0, sizeof(vm->logic_facts));
    vm->logic_fact_count = 0;
    vm->last_error = ERR_SUCCESS;
    if (vm->opt_mode[0] == '\0') strcpy(vm->opt_mode, "dev");
    if (vm->opt_output[0] == '\0') strcpy(vm->opt_output, "a.out");
    if (vm->opt_target[0] == '\0') strcpy(vm->opt_target, "linux-x86_64");
    printf("[VM] Initialisation de la mémoire machine.\n");
}

void vm_load_binary(VMState* vm, const char* filename) {
    printf("[VM] Chargement du binaire : %s\n", filename);
    FILE* f = fopen(filename, "rb");
    if (!f) {
        printf("Erreur : Impossible d'ouvrir %s\n", filename);
        vm->running = 0;
        return;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    
    if (size <= 276) {
        fprintf(stderr, "[VM] Erreur : binaire '%s' tronqué ou en-tête incomplet (%ld octets).\n", filename, size);
        vm->last_error = ERR_INVALID_HEADER;
        vm->running = 0;
        fclose(f);
        return;
    }

    unsigned char hdr[276];
    if (fread(hdr, 1, 276, f) != 276) {
        vm->last_error = ERR_INVALID_HEADER;
        vm->running = 0;
        fclose(f);
        return;
    }
    if (memcmp(hdr, "\x7f" "ELF", 4) == 0) {
        size = phx_seek_embedded_bytecode(f, size);
        if (!size || fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
            fprintf(stderr, "[VM] ELF sans bytecode Phoenix valide : %s\n", filename);
            vm->last_error = ERR_INVALID_HEADER;
            vm->running = 0;
            fclose(f);
            return;
        }
        strcpy(vm->opt_mode, "prod");
    }
    int is_phxb = (hdr[0] == 'P' && hdr[1] == 'H' && hdr[2] == 'X' && hdr[3] == 'B');
    int is_legacy = (hdr[0] == 'A' && hdr[1] == 'A' && hdr[2] == 'A' && hdr[3] == 'A');
    if (!is_phxb && !is_legacy) {
        fprintf(stderr, "[VM] Erreur : en-tête binaire invalide dans '%s' (attendu 'PHXB').\n", filename);
        vm->last_error = ERR_INVALID_HEADER;
        vm->running = 0;
        fclose(f);
        return;
    }
    if (is_phxb) {
        uint16_t ver_major = 0;
        uint32_t hdr_size = 0;
        memcpy(&ver_major, hdr + 4, 2);
        memcpy(&hdr_size, hdr + 12, 4);
        if (ver_major != 2 || hdr_size != 276U) {
            fprintf(stderr, "[VM] Erreur : version/taille d'en-tête PHXB non supportée (v%u, hdr=%u).\n",
                    (unsigned)ver_major, (unsigned)hdr_size);
            vm->last_error = ERR_INVALID_HEADER;
            vm->running = 0;
            fclose(f);
            return;
        }
    }

    long bytecode_size = size - 276;
    vm->code = malloc((size_t)bytecode_size);
    vm->code_size = (int)(bytecode_size / (long)sizeof(int));
    if (!vm->code || fread(vm->code, 1, (size_t)bytecode_size, f) != (size_t)bytecode_size) {
        vm->last_error = ERR_BYTECODE_CORRUPT;
        vm->running = 0;
    }
    fclose(f);
}

//phx_error_t vm_run(VMState* vm) {
//    printf("[VM] Exécution du flux binaire...\n");
//    return 0; // 0 signifie PHX_SUCCESS
//}
