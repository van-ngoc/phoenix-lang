//vm.h
// Ajoutez ceci au début de vm.h
#ifndef VM_H
#define VM_H

#include "phx_errors.h" // Pour phx_error_t
#include <stdint.h>
#include <stddef.h>

// Handles typés sur la pile 32-bit de la VM
#define PHX_TAG_MASK        0xFFFF0000
#define PHX_STR_TAG         0x53540000
#define PHX_ARR_TAG         0x41520000
#define PHX_AST_TAG         0x41530000
#define PHX_BIN_TAG         0x42490000
#define PHX_WIN_TAG         0x57490000
#define PHX_LAYOUT_TAG      0x4C410000
#define PHX_RESULT_TAG      0x52450000
#define PHX_PTR64_TAG       0x50540000
#define PHX_ARENA_TAG       0x4E410000
#define PHX_OBJ_TAG         0x4F420000
#define PHX_FLT_TAG         0x464C0000
#define PHX_LREF_TAG        0x4C520000
#define PHX_PREF_TAG        0x50520000
#define PHX_FILE_TAG        0x46490000
#define PHX_OPTIONS_HANDLE  0x4F500001
#define PHX_PTR_SIZE        8
#define PHX_RAW_ARENA_SIZE  (1024 * 1024)
#define PHX_MAX_STRINGS     32768
#define PHX_STR_HASH_SIZE   65536
#define PHX_MAX_LOCALS      65536
#define PHX_MAX_HEAP        131072
#define PHX_MAX_FLOATS      65536
#define PHX_MAX_OBJECTS     65536
#define PHX_MAX_PTR64       16384
#define PHX_MAX_FILES       256
#define PHX_OBJ_MAX_FIELDS  32

#define PHX_IS_STR(v)       (((unsigned int)(v) & PHX_TAG_MASK) == PHX_STR_TAG)
#define PHX_MAKE_STR(idx)   ((int)(PHX_STR_TAG | ((idx) & 0xFFFF)))
#define PHX_STR_IDX(v)      ((v) & 0xFFFF)

#define PHX_IS_ARR(v)       (((unsigned int)(v) & PHX_TAG_MASK) == PHX_ARR_TAG)
#define PHX_MAKE_ARR(ptr)   ((int)(PHX_ARR_TAG | ((ptr) & 0xFFFF)))
#define PHX_ARR_PTR(v)      ((v) & 0xFFFF)

#define PHX_IS_AST(v)       (((unsigned int)(v) & PHX_TAG_MASK) == PHX_AST_TAG)
#define PHX_MAKE_AST(idx)   ((int)(PHX_AST_TAG | ((idx) & 0xFFFF)))
#define PHX_AST_IDX(v)      ((v) & 0xFFFF)

#define PHX_IS_BIN(v)       (((unsigned int)(v) & PHX_TAG_MASK) == PHX_BIN_TAG)
#define PHX_MAKE_BIN(idx)   ((int)(PHX_BIN_TAG | ((idx) & 0xFFFF)))
#define PHX_BIN_IDX(v)      ((v) & 0xFFFF)

#define PHX_IS_WIN(v)       (((unsigned int)(v) & PHX_TAG_MASK) == PHX_WIN_TAG)
#define PHX_MAKE_WIN(idx)   ((int)(PHX_WIN_TAG | ((idx) & 0xFFFF)))
#define PHX_WIN_IDX(v)      ((v) & 0xFFFF)

#define PHX_IS_LAYOUT(v)    (((unsigned int)(v) & PHX_TAG_MASK) == PHX_LAYOUT_TAG)
#define PHX_MAKE_LAYOUT(id) ((int)(PHX_LAYOUT_TAG | ((id) & 0xFFFF)))
#define PHX_LAYOUT_IDX(v)   ((v) & 0xFFFF)

#define PHX_IS_RESULT(v)    (((unsigned int)(v) & PHX_TAG_MASK) == PHX_RESULT_TAG)
#define PHX_MAKE_RESULT(id) ((int)(PHX_RESULT_TAG | ((id) & 0xFFFF)))
#define PHX_RESULT_IDX(v)   ((v) & 0xFFFF)

#define PHX_IS_PTR64(v)     (((unsigned int)(v) & PHX_TAG_MASK) == PHX_PTR64_TAG)
#define PHX_MAKE_PTR64(idx) ((int)(PHX_PTR64_TAG | ((idx) & 0xFFFF)))
#define PHX_PTR64_IDX(v)    ((v) & 0xFFFF)

#define PHX_IS_ARENA(v)     (((unsigned int)(v) & PHX_TAG_MASK) == PHX_ARENA_TAG)
#define PHX_MAKE_ARENA(idx) ((int)(PHX_ARENA_TAG | ((idx) & 0xFFFF)))
#define PHX_ARENA_IDX(v)    ((v) & 0xFFFF)

#define PHX_IS_OBJ(v)       (((unsigned int)(v) & PHX_TAG_MASK) == PHX_OBJ_TAG)
#define PHX_MAKE_OBJ(idx)   ((int)(PHX_OBJ_TAG | ((idx) & 0xFFFF)))
#define PHX_OBJ_IDX(v)      ((v) & 0xFFFF)

#define PHX_IS_FLT(v)       (((unsigned int)(v) & 0xF0000000U) == 0x60000000U)
#define PHX_MAKE_FLT(bits)  ((int)(0x60000000U | (((unsigned int)(bits)) >> 4)))
#define PHX_FLT_BITS(v)     ((((unsigned int)(v)) & 0x0FFFFFFFU) << 4)

#define PHX_IS_LREF(v)      (((unsigned int)(v) & PHX_TAG_MASK) == PHX_LREF_TAG)
#define PHX_MAKE_LREF(slot) ((int)(PHX_LREF_TAG | ((slot) & 0xFFFF)))
#define PHX_LREF_SLOT(v)    ((v) & 0xFFFF)

#define PHX_IS_PREF(v)      (((unsigned int)(v) & PHX_TAG_MASK) == PHX_PREF_TAG)
#define PHX_MAKE_PREF(idx)  ((int)(PHX_PREF_TAG | ((idx) & 0xFFFF)))
#define PHX_PREF_IDX(v)     ((v) & 0xFFFF)

#define PHX_IS_FILE(v)      (((unsigned int)(v) & PHX_TAG_MASK) == PHX_FILE_TAG)
#define PHX_MAKE_FILE(idx)  ((int)(PHX_FILE_TAG | ((idx) & 0xFFFF)))
#define PHX_FILE_IDX(v)     ((v) & 0xFFFF)

typedef struct {
    char keys[PHX_OBJ_MAX_FIELDS][48];
    int  vals[PHX_OBJ_MAX_FIELDS];
    int  field_count;
} PhxObject;

typedef struct {
    int obj_id;
    int field_idx;
} PhxPropRef;

typedef struct {
    uint64_t base_addr;
    size_t capacity;
    size_t offset;
    int active;
    uint32_t generation;
} PhxArena;

typedef struct {
    char pred[64];
    char arg1[64];
    char arg2[64];
} PhxLogicFact;

typedef struct {
    int has_errors;
    char errors[512];
} AnalysisResult;

typedef struct {
    char title[128];
    int width;
    int height;
    int rendered;
    void* native_win;
} PhoenixWindow;

typedef struct {
    int kind;
    char text[256];
} PhxPendingWidget;

// Définissez les structures COMPLÈTES ici
typedef struct {
    int opcode;
    int arg;
} Instruction;

typedef struct {
    int ip; // Return Instruction Pointer
    int bp; // Base Pointer (start of locals in stack)
} CallFrame;

typedef struct {
    int catch_ip;
    int frame_count;
    int locals_count;
    int sp;
} TryHandler;

typedef struct {
    int* stack;
    int sp;
    int* code;
    int code_size;
    int ip;
    int running;
    
    // Call frames & try/catch handlers
    CallFrame frames[512];
    int frame_count;
    TryHandler try_stack[64];
    int try_depth;
    
    // Global Memory (dynamiquement allouée dans vm_init pour éviter tout débordement de pile C)
    int* locals;
    int locals_count;
    char** strings;
    int* str_buckets;
    int* str_next;
    int string_count;
    
    // Heap Memory
    int* heap;
    int heap_ptr;

    // Flottants, Objets Struct, Références de champs et Descripteurs FILE*
    double* floats;
    int float_count;
    PhxObject* objects;
    int object_count;
    PhxPropRef* prop_refs;
    int prop_ref_count;
    void* files[PHX_MAX_FILES];
    int cli_argc;
    char** cli_argv;
    
    // System call registers and state
    uint32_t registers[8];
    uint64_t reg64[16];          // Registres 64-bit (8 octets) R0..R15 pour strate SILICON
    uint64_t* ptr64_table;       // Pointeurs natifs 64-bit (8 octets)
    size_t*   ptr64_sizes;       // Taille allouée en octets (sécurité mémoire)
    uint8_t*  ptr64_owned;       // 1 si alloué par malloc(), 0 si arène/dérivé
    uint8_t*  ptr64_elem_kind;   // 0 = u8 (1 octet), 1 = f32 (4 octets)
    int*      ptr64_arena_id;    // Index d'arène propriétaire (-1 si hors arène)
    uint32_t* ptr64_arena_gen;   // Génération de l'arène à l'allocation (invalidation après ARENA.RESET)
    uint8_t*  ptr64_alive;       // 1 = valide, 0 = libéré (protection use-after-free / double-free)
    void**    ptr64_rc_obj;      // Objet refcounté (memory_manager.h) si alloué via MEM.ALLOC_RC
    int       ptr64_count;
    uint8_t* raw_arena;          // Arène mémoire linéaire adressable à l'octet (1 Mo)
    size_t   raw_arena_pos;
    phx_error_t last_error;

    // Build / CLI options exposed via `options` object in Phoenix scripts
    char opt_mode[64];
    char opt_output[256];
    char opt_target[64];
    int opt_skip_deps;

    // Optimizer flags
    char opt_flags[32][128];
    int opt_flag_count;

    // Runtime AST & compiled binary tables (for Parser.parse / Generator.compile_to_binary)
    void* parsed_asts[32];
    int parsed_ast_count;
    unsigned char* binaries[32];
    size_t binary_sizes[32];
    int binary_count;

    // Runtime Window & GPU state
    PhoenixWindow windows[16];
    int window_count;
    PhxPendingWidget pending_widgets[128];
    int pending_widget_count;
    char gpu_device[128];
    char gpu_memory[64];

    // Compiler.analyze / AI.Engine.fix_syntax state
    AnalysisResult analysis_results[64];
    int analysis_result_count;
    int fix_attempts;

    // Sous-systèmes souverains Phoenix Bottom-Up (ARENA 8o, AFX Merkle SHA-256, LOGIC Prolog)
    PhxArena arenas[64];
    int arena_count;
    char afx_last_hash[65];
    int afx_count;
    uint64_t vm_ticks;
    PhxLogicFact logic_facts[256];
    int logic_fact_count;
} VMState;

int vm_intern_string(VMState* vm, const char* s);
const char* vm_get_string(VMState* vm, int handle);
int vm_intern_float(VMState* vm, double d);
double vm_as_double(const VMState* vm, int handle);
int vm_alloc_ptr64(VMState* vm, size_t bytes);
int vm_register_ptr64(VMState* vm, uint64_t addr, size_t bytes, int owned);
int vm_ptr64_is_valid(const VMState* vm, int handle);
uint64_t vm_get_ptr64(const VMState* vm, int handle);
int vm_obj_get(const VMState* vm, int obj_h, const char* key);
void vm_obj_set(VMState* vm, int obj_h, const char* key, int val);
int vm_ref_read(const VMState* vm, int ref_h);
void vm_ref_write(VMState* vm, int ref_h, int val);
void vm_set_cli_args(int argc, char** argv);
char* phx_auto_fix_source(const char* code, const char* err_msg, int* changed);

// Déclarez la table native ici (extern)
typedef void (*NativeFunc)(int*, int);

typedef struct {
    const char* name;
    NativeFunc func;
} NativeFunctionDef;

// 3. Maintenant, vous pouvez déclarer le tableau
extern NativeFunctionDef native_functions[];

// Déclarez aussi vos types ici pour qu'ils soient connus de vm.c
//typedef struct VMState ;
//typedef struct Instruction ;

//NativeFunctionDef native_functions[] {
//    {"draw_rect", my_c_draw_rect_implementation},
//    {"create_window", my_c_window_impl}
//};

void vm_init(VMState* vm);
void vm_load_binary(VMState* vm, const char* filename);
phx_error_t vm_run(VMState* vm);

// Prototypes des fonctions
phx_error_t vm_execute_op(VMState *vm, Instruction instr);
phx_error_t vm_run(VMState* vm);

// Prototypes pour les fonctions natives
void my_c_draw_rect_implementation(int* stack, int val);
void my_c_window_impl(int* stack, int val);

// Ensuite, votre tableau peut les utiliser
//static const NativeFunc native_functions[] {
//NativeFunctionDef native_functions[] = {
//    {"draw_rect", my_c_draw_rect_implementation},
//    {"create_window", my_c_window_impl}
//};

#endif
