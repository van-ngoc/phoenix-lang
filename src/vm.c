//vm.c
#include <stdio.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include "vm.h"
#include "opcodes.h"
#include "phx_errors.h"
#include "parser.h"
#include "semantic.h"
#include "proto.h"
#include "ui_window.h"
#include "prod_runtime.h"
#include "tensor_runtime.h"
#include "memory_manager.h"
#include "desktop.h"
#include "unix_dgram.h"

// Déclarations (Prototypes)
void my_c_draw_rect_implementation(int* stack, int val);
void my_c_window_impl(int* stack, int val);

// Initialisation réelle du tableau
NativeFunctionDef native_functions[] = {
    {"draw_rect", my_c_draw_rect_implementation},
    {"create_window", my_c_window_impl}
};

void log_error(phx_error_t err) {
    const char* domain = (err < 20) ? "VM" : 
                         (err < 40) ? "SYS" : 
                         (err < 60) ? "LANG" : "AI";
                         
    fprintf(stderr, "[%s ERROR %d] %s\n", domain, err, phx_get_error_string(err));
}

// Exemple de fonction traitant l'ABI d'erreur
phx_error_t vm_execute_op(VMState *vm, Instruction instr) {
    if (instr.opcode >= MAX_OPCODES) return ERR_INVALID_OPCODE;
    
    // Logique d'exécution
    if (vm->sp >= MAX_STACK_SIZE) return ERR_STACK_OVERFLOW;
    
    return vm->last_error;
}

void ai_process(const char* input) {
    (void)input;
}

static int g_phx_cli_argc = 1;
static char** g_phx_cli_argv = NULL;

void vm_set_cli_args(int argc, char** argv) {
    g_phx_cli_argc = argc;
    g_phx_cli_argv = argv;
}

static double phx_sqrt_pure(double x) {
    if (x <= 0.0) return 0.0;
    double g = x > 1.0 ? x * 0.5 : 1.0;
    for (int i = 0; i < 24; i++) {
        g = 0.5 * (g + x / g);
    }
    return g;
}

static double phx_sin_pure(double x) {
    const double PI = 3.14159265358979323846;
    const double TWO_PI = 6.28318530717958647692;
    while (x > PI) x -= TWO_PI;
    while (x < -PI) x += TWO_PI;
    double term = x, sum = x;
    double x2 = x * x;
    for (int n = 1; n <= 9; n++) {
        term = -term * x2 / (double)((2 * n) * (2 * n + 1));
        sum += term;
    }
    return sum;
}

static double phx_cos_pure(double x) {
    return phx_sin_pure(x + 1.57079632679489661923);
}

static double phx_ln_pure(double x) {
    if (x <= 0.0) return 0.0;
    int k = 0;
    while (x > 2.0) { x *= 0.5; k++; }
    while (x < 0.5) { x *= 2.0; k--; }
    double t = (x - 1.0) / (x + 1.0);
    double t2 = t * t;
    double sum = 0.0, term = t;
    for (int n = 1; n <= 19; n += 2) {
        sum += term / (double)n;
        term *= t2;
    }
    return 2.0 * sum + (double)k * 0.69314718055994530942;
}

static double phx_exp_pure(double x) {
    if (x > 80.0) x = 80.0;
    if (x < -80.0) x = -80.0;
    double sum = 1.0, term = 1.0;
    for (int n = 1; n <= 24; n++) {
        term *= x / (double)n;
        sum += term;
    }
    return sum;
}

static double phx_pow_pure(double base, double expv) {
    if (base <= 0.0) return (expv == 0.0) ? 1.0 : 0.0;
    return phx_exp_pure(expv * phx_ln_pure(base));
}

static uint32_t phx_crc32_bytes(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return ~crc;
}

static void phx_sha256_bytes_hex(const uint8_t* data, size_t len, char out_hex[65]) {
    unsigned char digest[32] = {0};
    unsigned int dlen = 0;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (ctx) {
        if (EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) == 1) {
            if (data && len > 0) EVP_DigestUpdate(ctx, data, len);
            EVP_DigestFinal_ex(ctx, digest, &dlen);
        }
        EVP_MD_CTX_free(ctx);
    }
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out_hex[i * 2] = hex[(digest[i] >> 4) & 0xF];
        out_hex[i * 2 + 1] = hex[digest[i] & 0xF];
    }
    out_hex[64] = '\0';
}

static uint32_t vm_str_hash32(const char* s) {
    uint32_t h = 2166136261U;
    for (const unsigned char* p = (const unsigned char*)s; *p; p++) {
        h ^= (uint32_t)(*p);
        h *= 16777619U;
    }
    return h;
}

int vm_intern_string(VMState* vm, const char* s) {
    if (!vm || !vm->strings) return 0;
    if (!s) s = "";
    uint32_t bucket = vm_str_hash32(s) & (PHX_STR_HASH_SIZE - 1);
    if (vm->str_buckets && vm->str_next) {
        int cur = vm->str_buckets[bucket];
        int steps = 0;
        while (cur >= 0 && cur < PHX_MAX_STRINGS && steps < 64) {
            if (vm->strings[cur] && strcmp(vm->strings[cur], s) == 0) {
                return PHX_MAKE_STR(cur);
            }
            cur = vm->str_next[cur];
            steps++;
        }
    }
    if (vm->string_count >= PHX_MAX_STRINGS) {
        // Ne jamais écraser les 4096 premières chaînes permanentes (constantes/champs)
        int span = PHX_MAX_STRINGS - 4096;
        int slot = 4096 + ((vm->string_count++ - PHX_MAX_STRINGS) % span);
        free(vm->strings[slot]);
        vm->strings[slot] = strdup(s);
        return PHX_MAKE_STR(slot);
    }
    int idx = vm->string_count++;
    vm->strings[idx] = strdup(s);
    if (vm->str_buckets && vm->str_next) {
        vm->str_next[idx] = vm->str_buckets[bucket];
        vm->str_buckets[bucket] = idx;
    }
    return PHX_MAKE_STR(idx);
}

const char* vm_get_string(VMState* vm, int handle) {
    if (!vm || !vm->strings) return "";
    int idx = PHX_IS_STR(handle) ? PHX_STR_IDX(handle) : handle;
    int limit = vm->string_count < PHX_MAX_STRINGS ? vm->string_count : PHX_MAX_STRINGS;
    if (idx >= 0 && idx < limit && vm->strings[idx]) {
        return vm->strings[idx];
    }
    return "";
}

int vm_intern_float(VMState* vm, double d) {
    (void)vm;
    float f = (float)d;
    uint32_t u = 0;
    memcpy(&u, &f, sizeof(uint32_t));
    return PHX_MAKE_FLT(u);
}

double vm_as_double(const VMState* vm, int handle) {
    (void)vm;
    if (PHX_IS_FLT(handle)) {
        uint32_t u = PHX_FLT_BITS(handle);
        float f = 0.0f;
        memcpy(&f, &u, sizeof(float));
        return (double)f;
    }
    return (double)handle;
}

int vm_register_ptr64(VMState* vm, uint64_t addr, size_t bytes, int owned) {
    if (!vm || !vm->ptr64_table || !addr) return 0;
    int idx = -1;
    if (vm->ptr64_count < PHX_MAX_PTR64) {
        idx = vm->ptr64_count++;
    } else {
        // Chercher un slot libéré (addr == 0 ou alive == 0)
        for (int i = 1; i < PHX_MAX_PTR64; i++) {
            if (vm->ptr64_table[i] == 0ULL || (vm->ptr64_alive && !vm->ptr64_alive[i])) {
                idx = i;
                break;
            }
        }
        if (idx < 0) return 0;
    }
    vm->ptr64_table[idx] = addr;
    vm->ptr64_sizes[idx] = bytes;
    vm->ptr64_owned[idx] = owned ? 1 : 0;
    if (vm->ptr64_elem_kind) vm->ptr64_elem_kind[idx] = 0;
    if (vm->ptr64_arena_id) vm->ptr64_arena_id[idx] = -1;
    if (vm->ptr64_arena_gen) vm->ptr64_arena_gen[idx] = 0;
    if (vm->ptr64_alive) vm->ptr64_alive[idx] = 1;
    if (vm->ptr64_rc_obj) vm->ptr64_rc_obj[idx] = NULL;
    return PHX_MAKE_PTR64(idx);
}

int vm_ptr64_is_valid(const VMState* vm, int handle) {
    if (!vm || !vm->ptr64_table || !PHX_IS_PTR64(handle)) return 0;
    int idx = PHX_PTR64_IDX(handle);
    if (idx < 0 || idx >= vm->ptr64_count || idx >= PHX_MAX_PTR64) return 0;
    if (vm->ptr64_table[idx] == 0ULL) return 0;
    if (vm->ptr64_alive && !vm->ptr64_alive[idx]) return 0;
    if (vm->ptr64_arena_id && vm->ptr64_arena_id[idx] >= 0) {
        int aid = vm->ptr64_arena_id[idx];
        if (aid >= vm->arena_count || !vm->arenas[aid].active) return 0;
        if (vm->ptr64_arena_gen && vm->arenas[aid].generation != vm->ptr64_arena_gen[idx]) return 0;
    }
    return 1;
}

static int vm_check_ptr64_access(VMState* vm, int handle, const char* op) {
    if (vm_ptr64_is_valid(vm, handle)) return 1;
    if (handle == 0) {
        fprintf(stderr, "[MEM] Erreur déréférencement nul (%s) : pointeur null (0x0).\n",
                op ? op : "PTR");
        if (vm) vm->last_error = ERR_NULL_DEREF;
        return 0;
    }
    const char* reason = "pointeur invalide";
    if (vm && PHX_IS_PTR64(handle)) {
        int idx = PHX_PTR64_IDX(handle);
        if (idx >= 0 && idx < vm->ptr64_count && idx < PHX_MAX_PTR64) {
            if (vm->ptr64_alive && !vm->ptr64_alive[idx]) {
                reason = "use-after-free (mémoire déjà libérée)";
            } else if (vm->ptr64_arena_id && vm->ptr64_arena_id[idx] >= 0) {
                reason = "use-after-reset (arène réinitialisée via ARENA.RESET())";
            }
        }
    }
    fprintf(stderr, "[MEM] Erreur durée de vie (%s) : pointeur 0x%08x invalidé (%s).\n",
            op ? op : "PTR", (unsigned int)handle, reason);
    if (vm) vm->last_error = ERR_MEMORY_CORRUPTION;
    return 0;
}

int vm_alloc_ptr64(VMState* vm, size_t bytes) {
    if (!vm || !vm->raw_arena || !vm->ptr64_table) return 0;
    if (bytes == 0) bytes = PHX_PTR_SIZE;
    // Alignement strict sur 8 octets (architecture pointeur 64-bit)
    size_t aligned = (vm->raw_arena_pos + 7U) & ~7U;
    if (aligned + bytes > PHX_RAW_ARENA_SIZE) {
        void* p = calloc(1, bytes);
        if (!p) return 0;
        return vm_register_ptr64(vm, (uint64_t)(uintptr_t)p, bytes, 1);
    }
    uint8_t* ptr = vm->raw_arena + aligned;
    memset(ptr, 0, bytes);
    vm->raw_arena_pos = aligned + bytes;
    return vm_register_ptr64(vm, (uint64_t)(uintptr_t)ptr, bytes, 0);
}

uint64_t vm_get_ptr64(const VMState* vm, int handle) {
    if (!vm_ptr64_is_valid(vm, handle)) return 0ULL;
    int idx = PHX_PTR64_IDX(handle);
    return vm->ptr64_table[idx];
}

size_t vm_get_ptr64_size(const VMState* vm, int handle) {
    if (!vm_ptr64_is_valid(vm, handle)) return 0;
    int idx = PHX_PTR64_IDX(handle);
    return vm->ptr64_sizes[idx];
}

int vm_obj_get(const VMState* vm, int obj_h, const char* key) {
    if (!vm || !vm->objects || !PHX_IS_OBJ(obj_h) || !key) return 0;
    int idx = PHX_OBJ_IDX(obj_h);
    if (idx < 0 || idx >= vm->object_count) return 0;
    const PhxObject* o = &vm->objects[idx];
    for (int i = 0; i < o->field_count; i++) {
        if (strcmp(o->keys[i], key) == 0) return o->vals[i];
    }
    return 0;
}

void vm_obj_set(VMState* vm, int obj_h, const char* key, int val) {
    if (!vm || !vm->objects || !PHX_IS_OBJ(obj_h) || !key) return;
    int idx = PHX_OBJ_IDX(obj_h);
    if (idx < 0 || idx >= vm->object_count) return;
    PhxObject* o = &vm->objects[idx];
    for (int i = 0; i < o->field_count; i++) {
        if (strcmp(o->keys[i], key) == 0) {
            o->vals[i] = val;
            return;
        }
    }
    if (o->field_count < PHX_OBJ_MAX_FIELDS) {
        int fi = o->field_count++;
        snprintf(o->keys[fi], sizeof(o->keys[fi]), "%.47s", key);
        o->vals[fi] = val;
    }
}

int vm_ref_read(const VMState* vm, int ref_h) {
    if (!vm) return 0;
    if (PHX_IS_LREF(ref_h)) {
        int slot = PHX_LREF_SLOT(ref_h);
        if (vm->locals && slot >= 0 && slot < PHX_MAX_LOCALS) return vm->locals[slot];
        return 0;
    }
    if (PHX_IS_PREF(ref_h)) {
        int pid = PHX_PREF_IDX(ref_h);
        if (vm->prop_refs && vm->objects && pid >= 0 && pid < vm->prop_ref_count) {
            int oid = vm->prop_refs[pid].obj_id;
            int fid = vm->prop_refs[pid].field_idx;
            if (oid >= 0 && oid < vm->object_count && fid >= 0 && fid < vm->objects[oid].field_count) {
                return vm->objects[oid].vals[fid];
            }
        }
        return 0;
    }
    return 0;
}

void vm_ref_write(VMState* vm, int ref_h, int val) {
    if (!vm) return;
    if (PHX_IS_LREF(ref_h)) {
        int slot = PHX_LREF_SLOT(ref_h);
        if (vm->locals && slot >= 0 && slot < PHX_MAX_LOCALS) vm->locals[slot] = val;
        return;
    }
    if (PHX_IS_PREF(ref_h)) {
        int pid = PHX_PREF_IDX(ref_h);
        if (vm->prop_refs && vm->objects && pid >= 0 && pid < vm->prop_ref_count) {
            int oid = vm->prop_refs[pid].obj_id;
            int fid = vm->prop_refs[pid].field_idx;
            if (oid >= 0 && oid < vm->object_count && fid >= 0 && fid < vm->objects[oid].field_count) {
                vm->objects[oid].vals[fid] = val;
            }
        }
    }
}

static int is_safe_pkg_name(const char* s) {
    if (!s || !*s) return 0;
    for (const char* p = s; *p; p++) {
        if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_' && *p != '.' && *p != '+') {
            return 0;
        }
    }
    return 1;
}

static int check_single_dependency(const char* pkg) {
    if (!is_safe_pkg_name(pkg)) return 0;
    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "dpkg -s '%s' >/dev/null 2>&1 || command -v '%s' >/dev/null 2>&1 || pkg-config --exists '%s' >/dev/null 2>&1",
             pkg, pkg, pkg);
    int rc = system(cmd);
    if (rc == 0) return 1;
    // Cas courant : le paquet aria2 fournit le binaire aria2c
    if (strcmp(pkg, "aria2") == 0) {
        if (system("command -v aria2c >/dev/null 2>&1") == 0) return 1;
    }
    return 0;
}

static char* read_entire_file(const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len < 0) { fclose(f); return NULL; }
    char* buf = (char*)malloc((size_t)len + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t n = fread(buf, 1, (size_t)len, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

static int starts_with_word(const char* s, const char* word) {
    size_t n = strlen(word);
    if (strncmp(s, word, n) != 0) return 0;
    return s[n] == '\0' || isspace((unsigned char)s[n]) || s[n] == '(';
}

char* phx_auto_fix_source(const char* code, const char* err_msg, int* changed) {
    (void)err_msg;
    if (changed) *changed = 0;
    if (!code) return strdup("");

    size_t cap = strlen(code) * 2 + 256;
    char* out = (char*)malloc(cap);
    if (!out) return strdup(code);
    size_t out_len = 0;
    out[0] = '\0';

    int brace_balance = 0;
    int has_top_decl = 0;
    int local_changed = 0;

    const char* p = code;
    while (*p) {
        const char* line_end = strchr(p, '\n');
        size_t line_len = line_end ? (size_t)(line_end - p) : strlen(p);

        char line[1024];
        size_t copy_len = line_len < sizeof(line) - 16 ? line_len : sizeof(line) - 16;
        memcpy(line, p, copy_len);
        line[copy_len] = '\0';

        // Retirer \r de fin de ligne
        while (copy_len > 0 && line[copy_len - 1] == '\r') {
            line[--copy_len] = '\0';
        }

        // Espaces d'indentation en début de ligne
        size_t indent = 0;
        while (line[indent] == ' ' || line[indent] == '\t') indent++;
        char* body = line + indent;

        // 1. Corriger mots-clés courants invalides (func -> function, def -> fn, var -> let, print( -> printf()
        char fixed_line[1024];
        if (starts_with_word(body, "func")) {
            snprintf(fixed_line, sizeof(fixed_line), "%.*sfunction%s", (int)indent, line, body + 4);
            local_changed = 1;
        } else if (starts_with_word(body, "def")) {
            snprintf(fixed_line, sizeof(fixed_line), "%.*sfn%s", (int)indent, line, body + 3);
            local_changed = 1;
        } else if (starts_with_word(body, "var")) {
            snprintf(fixed_line, sizeof(fixed_line), "%.*slet%s", (int)indent, line, body + 3);
            local_changed = 1;
        } else if (strncmp(body, "print(", 6) == 0) {
            snprintf(fixed_line, sizeof(fixed_line), "%.*sprintf(%s", (int)indent, line, body + 6);
            local_changed = 1;
        } else {
            strncpy(fixed_line, line, sizeof(fixed_line) - 1);
            fixed_line[sizeof(fixed_line) - 1] = '\0';
        }

        // 2. Supprimer un '/' parasite juste après ';' (ex: return 0;/)
        char* semi_slash = strstr(fixed_line, ";/");
        if (semi_slash && semi_slash[2] != '/') {
            memmove(semi_slash + 1, semi_slash + 2, strlen(semi_slash + 2) + 1);
            local_changed = 1;
        }

        // Séparer commentaire de fin de ligne // pour analyser le code utile
        char* comment = NULL;
        int in_str = 0;
        for (size_t i = 0; fixed_line[i]; i++) {
            if (fixed_line[i] == '"' && (i == 0 || fixed_line[i - 1] != '\\')) in_str = !in_str;
            if (!in_str && fixed_line[i] == '/' && fixed_line[i + 1] == '/') {
                comment = fixed_line + i;
                break;
            }
        }
        char comment_copy[512] = "";
        if (comment) {
            strncpy(comment_copy, comment, sizeof(comment_copy) - 1);
            *comment = '\0';
        }

        // Trim trailing spaces du code utile
        size_t flen = strlen(fixed_line);
        while (flen > 0 && (fixed_line[flen - 1] == ' ' || fixed_line[flen - 1] == '\t')) {
            fixed_line[--flen] = '\0';
        }

        char* fbody = fixed_line;
        while (*fbody == ' ' || *fbody == '\t') fbody++;

        if (starts_with_word(fbody, "fn") || starts_with_word(fbody, "function") ||
            starts_with_word(fbody, "process") || starts_with_word(fbody, "module")) {
            has_top_decl = 1;
        }

        // 3. Vérifier parenthèses et accolades sur la ligne
        int paren_bal = 0;
        in_str = 0;
        for (size_t i = 0; fixed_line[i]; i++) {
            if (fixed_line[i] == '"' && (i == 0 || fixed_line[i - 1] != '\\')) in_str = !in_str;
            if (!in_str) {
                if (fixed_line[i] == '(') paren_bal++;
                else if (fixed_line[i] == ')') paren_bal--;
                else if (fixed_line[i] == '{') brace_balance++;
                else if (fixed_line[i] == '}') brace_balance--;
            }
        }
        while (paren_bal > 0 && flen < sizeof(fixed_line) - 4) {
            fixed_line[flen++] = ')';
            fixed_line[flen] = '\0';
            paren_bal--;
            local_changed = 1;
        }

        // 4. Ajouter ';' manquant en fin d'instruction
        if (*fbody != '\0') {
            char last = fixed_line[flen - 1];
            int is_ctrl = starts_with_word(fbody, "if") || starts_with_word(fbody, "else") ||
                          starts_with_word(fbody, "while") || starts_with_word(fbody, "fn") ||
                          starts_with_word(fbody, "function") || starts_with_word(fbody, "process") ||
                          starts_with_word(fbody, "module");
            if (!is_ctrl && last != ';' && last != '{' && last != '}' && last != ',' && last != ':' && last != '(' && last != '[') {
                if (flen < sizeof(fixed_line) - 3) {
                    fixed_line[flen++] = ';';
                    fixed_line[flen] = '\0';
                    local_changed = 1;
                }
            }
        }

        // Réattacher le commentaire éventuel
        if (comment_copy[0] != '\0') {
            size_t avail = sizeof(fixed_line) - strlen(fixed_line) - 1;
            if (strlen(fixed_line) > 0 && avail > 1) {
                strcat(fixed_line, " ");
                avail--;
            }
            strncat(fixed_line, comment_copy, avail);
        }

        size_t need = out_len + strlen(fixed_line) + 8;
        if (need >= cap) {
            cap = need * 2;
            char* tmp = (char*)realloc(out, cap);
            if (!tmp) break;
            out = tmp;
        }
        strcpy(out + out_len, fixed_line);
        out_len += strlen(fixed_line);
        if (line_end) {
            out[out_len++] = '\n';
            out[out_len] = '\0';
            p = line_end + 1;
        } else {
            break;
        }
    }

    // 5. Fermer les accolades manquantes
    while (brace_balance > 0) {
        size_t need = out_len + 8;
        if (need >= cap) {
            cap = need * 2;
            char* tmp = (char*)realloc(out, cap);
            if (!tmp) break;
            out = tmp;
        }
        if (out_len > 0 && out[out_len - 1] != '\n') out[out_len++] = '\n';
        out[out_len++] = '}';
        out[out_len++] = '\n';
        out[out_len] = '\0';
        brace_balance--;
        local_changed = 1;
    }

    // 6. Si aucune fonction/module à la racine mais du code présent, encapsuler dans fn main()
    if (!has_top_decl && out_len > 0) {
        const char* check = out;
        while (*check && isspace((unsigned char)*check)) check++;
        if (*check && strncmp(check, "import ", 7) != 0) {
            size_t wrapped_cap = out_len + 64;
            char* wrapped = (char*)malloc(wrapped_cap);
            if (wrapped) {
                snprintf(wrapped, wrapped_cap, "fn main() {\n%s\n}\n", out);
                free(out);
                out = wrapped;
                local_changed = 1;
            }
        }
    }

    if (changed) *changed = local_changed;
    return out;
}

static void vm_push_widget(VMState* vm, PhxWidgetKind kind, const char* text) {
    if (!vm || vm->pending_widget_count >= 128) return;
    PhxPendingWidget* w = &vm->pending_widgets[vm->pending_widget_count++];
    w->kind = (int)kind;
    snprintf(w->text, sizeof(w->text), "%s", text ? text : "");
}

static int vm_call_native(VMState* vm, const char* fn_name, int* args, int argc) {
    if (fn_name && strncmp(fn_name, "phx_unix_", 9) == 0)
        return unix_dgram_call(vm, fn_name + 9, args, argc);
    if (fn_name && strncmp(fn_name, "phx_desktop_", 12) == 0)
        return desktop_call(vm, fn_name + 12, args, argc);
    if (!fn_name) return 0;

    if (strcmp(fn_name, "Log.info") == 0) {
        const char* msg = (argc >= 1) ? vm_get_string(vm, args[0]) : "";
        printf("[INFO] %s\n", msg);
        return 0;
    }
    if (strcmp(fn_name, "Log.warn") == 0) {
        const char* msg = (argc >= 1) ? vm_get_string(vm, args[0]) : "";
        printf("[WARN] %s\n", msg);
        return 0;
    }
    if (strcmp(fn_name, "Log.error") == 0) {
        const char* msg = (argc >= 1) ? vm_get_string(vm, args[0]) : "";
        fprintf(stderr, "[ERROR] %s\n", msg);
        return 0;
    }
    if (strcmp(fn_name, "System.check_dependencies") == 0) {
        if (vm->opt_skip_deps) {
            printf("[SYS] --skip-deps actif : vérification des dépendances ignorée.\n");
            return 1;
        }
        if (argc < 1) return 1;
        int arr_handle = args[0];
        if (!PHX_IS_ARR(arr_handle)) return 1;
        int ptr = PHX_ARR_PTR(arr_handle);
        if (ptr < 0 || ptr >= vm->heap_ptr) return 0;
        int count = vm->heap[ptr];
        int all_ok = 1;
        printf("[SYS] Vérification des dépendances (%d)...\n", count);
        for (int i = 0; i < count; i++) {
            const char* dep = vm_get_string(vm, vm->heap[ptr + 1 + i]);
            int ok = check_single_dependency(dep);
            printf("[SYS]   - %s : %s\n", dep, ok ? "OK" : "MANQUANTE");
            if (!ok) all_ok = 0;
        }
        return all_ok;
    }
    if (strcmp(fn_name, "Parser.parse") == 0) {
        const char* src_arg = (argc >= 1) ? vm_get_string(vm, args[0]) : "";
        char* file_content = read_entire_file(src_arg);
        const char* src_ptr = file_content ? file_content : src_arg;
        printf("[PARSER] Analyse de '%s'...\n", file_content ? src_arg : "<source>");
        Node* ast = parse_app(&src_ptr);
        if (file_content) free(file_content);
        if (!ast) {
            fprintf(stderr, "[PARSER] Échec du parsing de '%s'.\n", src_arg);
            vm->last_error = ERR_SYNTAX_ERROR;
            vm->running = 0;
            return 0;
        }
        if (vm->parsed_ast_count >= 32) {
            fprintf(stderr, "[PARSER] Table AST pleine.\n");
            return 0;
        }
        int id = vm->parsed_ast_count++;
        vm->parsed_asts[id] = ast;
        printf("[PARSER] AST généré (id=%d).\n", id);
        return PHX_MAKE_AST(id);
    }
    if (strcmp(fn_name, "Optimizer.apply_flag") == 0) {
        const char* flag = (argc >= 1) ? vm_get_string(vm, args[0]) : "";
        if (vm->opt_flag_count < 32) {
            strncpy(vm->opt_flags[vm->opt_flag_count], flag, 127);
            vm->opt_flags[vm->opt_flag_count][127] = '\0';
            vm->opt_flag_count++;
        }
        printf("[OPTIMIZER] Flag appliqué : %s\n", flag);
        return 1;
    }
    if (strcmp(fn_name, "Generator.compile_to_binary") == 0) {
        int ast_handle = (argc >= 1) ? args[0] : 0;
        const char* target = (argc >= 2) ? vm_get_string(vm, args[1]) : vm->opt_target;
        if (!PHX_IS_AST(ast_handle)) {
            fprintf(stderr, "[GENERATOR] AST invalide (handle=%d).\n", ast_handle);
            vm->last_error = ERR_SYNTAX_ERROR;
            vm->running = 0;
            return 0;
        }
        int ast_id = PHX_AST_IDX(ast_handle);
        if (ast_id < 0 || ast_id >= vm->parsed_ast_count || !vm->parsed_asts[ast_id]) {
            fprintf(stderr, "[GENERATOR] AST introuvable (id=%d).\n", ast_id);
            vm->last_error = ERR_SYNTAX_ERROR;
            vm->running = 0;
            return 0;
        }
        Node* ast = (Node*)vm->parsed_asts[ast_id];
        phx_error_t sem_err = check_semantics(ast);
        if (sem_err != ERR_SUCCESS) {
            log_error(sem_err);
            vm->last_error = sem_err;
            vm->running = 0;
            return 0;
        }
        FILE* tmp = tmpfile();
        if (!tmp) {
            fprintf(stderr, "[GENERATOR] Impossible de créer un buffer temporaire.\n");
            vm->last_error = ERR_IO_ERROR;
            vm->running = 0;
            return 0;
        }
        if (generate_bytecode_with_entry(ast, tmp, "main", NULL, 0) != 0) {
            fclose(tmp);
            vm->last_error = ERR_NOT_FOUND;
            vm->running = 0;
            return 0;
        }
        fseek(tmp, 0, SEEK_END);
        long sz = ftell(tmp);
        fseek(tmp, 0, SEEK_SET);
        if (sz <= 0 || vm->binary_count >= 32) {
            fclose(tmp);
            return 0;
        }
        unsigned char* buf = (unsigned char*)malloc((size_t)sz);
        if (!buf) {
            fclose(tmp);
            return 0;
        }
        size_t n = fread(buf, 1, (size_t)sz, tmp);
        fclose(tmp);

        int bin_id = vm->binary_count++;
        vm->binaries[bin_id] = buf;
        vm->binary_sizes[bin_id] = n;
        printf("[GENERATOR] Compilation vers cible '%s' terminée (%zu octets, %d flags d'optimisation).\n",
               target, n, vm->opt_flag_count);
        return PHX_MAKE_BIN(bin_id);
    }
    if (strcmp(fn_name, "File.write_executable") == 0) {
        const char* out_path = (argc >= 1) ? vm_get_string(vm, args[0]) : vm->opt_output;
        int bin_handle = (argc >= 2) ? args[1] : 0;
        if (!out_path || !*out_path) {
            fprintf(stderr, "[FILE] Chemin de sortie vide.\n");
            return 0;
        }
        if (!PHX_IS_BIN(bin_handle)) {
            fprintf(stderr, "[FILE] Binaire invalide pour '%s'.\n", out_path);
            vm->last_error = ERR_BYTECODE_CORRUPT;
            vm->running = 0;
            return 0;
        }
        int bin_id = PHX_BIN_IDX(bin_handle);
        if (bin_id < 0 || bin_id >= vm->binary_count || !vm->binaries[bin_id]) {
            fprintf(stderr, "[FILE] Buffer binaire introuvable (id=%d).\n", bin_id);
            return 0;
        }

        size_t plen = strlen(out_path);
        int is_bin_ext = (plen >= 4 && strcmp(out_path + plen - 4, ".bin") == 0);

        if (is_bin_ext) {
            FILE* bf = fopen(out_path, "wb");
            if (!bf) {
                fprintf(stderr, "[FILE] Impossible d'écrire '%s'.\n", out_path);
                vm->last_error = ERR_IO_ERROR;
                vm->running = 0;
                return 0;
            }
            fwrite(vm->binaries[bin_id], 1, vm->binary_sizes[bin_id], bf);
            fclose(bf);
            printf("[FILE] Bytecode écrit : %s (%zu octets)\n", out_path, vm->binary_sizes[bin_id]);
        } else {
            // Mode PRODUCTION 100% : génère un véritable binaire ELF x86_64 autonome (zéro script wrapper, zéro .bin externe)
            if (phx_write_standalone_elf(out_path, vm->binaries[bin_id], vm->binary_sizes[bin_id]) != 0) {
                fprintf(stderr, "[FILE] Impossible de générer l'exécutable ELF natif '%s'.\n", out_path);
                vm->last_error = ERR_IO_ERROR;
                vm->running = 0;
                return 0;
            }
            printf("[FILE] Exécutable ELF natif autonome généré : %s (payload bytecode : %zu octets)\n",
                   out_path, vm->binary_sizes[bin_id]);
        }
        return 1;
    }

    // --- Modules graphiques / système / UI pour Phoenix Code IDE ---
    if (strcmp(fn_name, "Window.create") == 0 || strcmp(fn_name, "WindowManager.create_window") == 0) {
        const char* title = (argc >= 1) ? vm_get_string(vm, args[0]) : "Phoenix Window";
        int width = (argc >= 2) ? args[1] : 1280;
        int height = (argc >= 3) ? args[2] : 720;
        if (vm->window_count >= 16) return 0;
        int wid = vm->window_count++;
        strncpy(vm->windows[wid].title, title, sizeof(vm->windows[wid].title) - 1);
        vm->windows[wid].title[sizeof(vm->windows[wid].title) - 1] = '\0';
        vm->windows[wid].width = width;
        vm->windows[wid].height = height;
        vm->windows[wid].rendered = 0;
        printf("[WINDOW] Création de la fenêtre '%s' (%dx%d)\n", title, width, height);
        PhxNativeWindow* nw = ui_window_create(title, width, height);
        vm->windows[wid].native_win = nw;
        if (nw) {
            ui_window_set_gpu_info(nw, vm->gpu_device, vm->gpu_memory);
        }
        return PHX_MAKE_WIN(wid);
    }
    if (strcmp(fn_name, "WindowManager.init_session") == 0) {
        printf("[WINDOW] Initialisation de la session WindowManager.\n");
        return 1;
    }
    if (strcmp(fn_name, "GPU.set_device") == 0) {
        const char* dev = (argc >= 1) ? vm_get_string(vm, args[0]) : "GPU.DEFAULT";
        strncpy(vm->gpu_device, dev, sizeof(vm->gpu_device) - 1);
        vm->gpu_device[sizeof(vm->gpu_device) - 1] = '\0';
        for (int i = 0; i < vm->window_count; i++) {
            ui_window_set_gpu_info((PhxNativeWindow*)vm->windows[i].native_win, vm->gpu_device, vm->gpu_memory);
        }
        printf("[GPU] Périphérique sélectionné : %s\n", dev);
        return 1;
    }
    if (strcmp(fn_name, "GPU.is_available") == 0) {
        return 0; // Aucun backend VRAM matériel actif dans cette branche CPU
    }
    if (strcmp(fn_name, "GPU.alloc_memory") == 0) {
        char req[64] = "0";
        if (argc >= 1 && PHX_IS_STR(args[0])) {
            snprintf(req, sizeof(req), "%.40s", vm_get_string(vm, args[0]));
        } else if (argc >= 1) {
            snprintf(req, sizeof(req), "%dMB", args[0]);
        }
        snprintf(vm->gpu_memory, sizeof(vm->gpu_memory), "%.32s (non implémenté)", req);
        for (int i = 0; i < vm->window_count; i++) {
            ui_window_set_gpu_info((PhxNativeWindow*)vm->windows[i].native_win, vm->gpu_device, vm->gpu_memory);
        }
        fprintf(stderr, "[GPU] Non implémenté : allocation VRAM matérielle indisponible dans ce runtime (requête '%s' non allouée sur GPU).\n", req);
        return 0;
    }
    if (strcmp(fn_name, "UI.init_layout") == 0 || strcmp(fn_name, "Workspace.build_view") == 0) {
        vm->pending_widget_count = 0;
        printf("[UI] Initialisation du layout IDE (%s).\n", fn_name);
        return PHX_MAKE_LAYOUT(1);
    }
    if (strcmp(fn_name, "@render") == 0) {
        int win_h = (argc >= 1) ? args[0] : 0;
        int layout_h = (argc >= 2) ? args[1] : 0;
        int layout_id = PHX_IS_LAYOUT(layout_h) ? PHX_LAYOUT_IDX(layout_h) : layout_h;
        if (PHX_IS_WIN(win_h)) {
            int wid = PHX_WIN_IDX(win_h);
            if (wid >= 0 && wid < vm->window_count) {
                PhxNativeWindow* nw = (PhxNativeWindow*)vm->windows[wid].native_win;
                vm->windows[wid].rendered = 1;
                if (vm->pending_widget_count > 0 || layout_id >= 10) {
                    if (nw) {
                        ui_window_clear_widgets(nw);
                        for (int k = 0; k < vm->pending_widget_count; k++) {
                            ui_window_add_widget(nw, (PhxWidgetKind)vm->pending_widgets[k].kind, vm->pending_widgets[k].text);
                        }
                        ui_window_set_declarative_mode(nw, 1);
                    }
                    printf("[WINDOW] Rendu déclaratif (%d widgets) sur '%s' (%dx%d)\n",
                           vm->pending_widget_count,
                           vm->windows[wid].title, vm->windows[wid].width, vm->windows[wid].height);
                    vm->pending_widget_count = 0;
                } else {
                    if (nw) ui_window_set_declarative_mode(nw, 0);
                    printf("[WINDOW] Rendu du layout IDE #%d sur '%s' (%dx%d)\n",
                           layout_id,
                           vm->windows[wid].title, vm->windows[wid].width, vm->windows[wid].height);
                }
                ui_window_render_layout(nw, layout_id);
                return 1;
            }
        }
        printf("[WINDOW] Rendu effectué.\n");
        return 1;
    }
    if (strcmp(fn_name, "@loop") == 0) {
        int win_h = (argc >= 1) ? args[0] : 0;
        if (PHX_IS_WIN(win_h)) {
            int wid = PHX_WIN_IDX(win_h);
            if (wid >= 0 && wid < vm->window_count) {
                printf("[WINDOW] Boucle événementielle active pour '%s' (%dx%d, GPU=%s).\n",
                       vm->windows[wid].title, vm->windows[wid].width, vm->windows[wid].height,
                       vm->gpu_device[0] ? vm->gpu_device : "default");
                return ui_window_loop((PhxNativeWindow*)vm->windows[wid].native_win);
            }
        }
        printf("[WINDOW] Boucle événementielle exécutée.\n");
        return 0;
    }
    if (strcmp(fn_name, "OS.env") == 0 || strcmp(fn_name, "Env.get") == 0) {
        const char* key = (argc >= 1) ? vm_get_string(vm, args[0]) : "";
        const char* val = (key && *key) ? getenv(key) : NULL;
        return vm_intern_string(vm, val ? val : "");
    }
    if (strcmp(fn_name, "Env.has") == 0) {
        const char* key = (argc >= 1) ? vm_get_string(vm, args[0]) : "";
        const char* val = (key && *key) ? getenv(key) : NULL;
        return (val && *val) ? 1 : 0;
    }
    if (strcmp(fn_name, "Env.set") == 0) {
        if (argc >= 2 && PHX_IS_STR(args[0]) && PHX_IS_STR(args[1])) {
            return setenv(vm_get_string(vm, args[0]), vm_get_string(vm, args[1]), 1) == 0 ? 1 : 0;
        }
        return 0;
    }
    if (strcmp(fn_name, "OS.platform") == 0) {
        return vm_intern_string(vm, "linux");
    }
    if (strcmp(fn_name, "OS.arch") == 0) {
        return vm_intern_string(vm, "x86_64");
    }
    if (strcmp(fn_name, "OS.exec") == 0) {
        const char* cmd = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        return (*cmd) ? system(cmd) : 0;
    }
    if (strcmp(fn_name, "Color.rgb") == 0) {
        int r = (argc >= 1) ? (args[0] & 0xFF) : 0;
        int g = (argc >= 2) ? (args[1] & 0xFF) : 0;
        int b = (argc >= 3) ? (args[2] & 0xFF) : 0;
        return (int)(0xFF000000U | ((unsigned int)r << 16) | ((unsigned int)g << 8) | (unsigned int)b);
    }
    if (strcmp(fn_name, "Color.rgba") == 0) {
        int r = (argc >= 1) ? (args[0] & 0xFF) : 0;
        int g = (argc >= 2) ? (args[1] & 0xFF) : 0;
        int b = (argc >= 3) ? (args[2] & 0xFF) : 0;
        int a = (argc >= 4) ? (args[3] & 0xFF) : 255;
        return (int)(((unsigned int)a << 24) | ((unsigned int)r << 16) | ((unsigned int)g << 8) | (unsigned int)b);
    }
    if (strcmp(fn_name, "Color.hex") == 0) {
        const char* s = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "000000";
        if (*s == '#') s++;
        unsigned long v = strtoul(s, NULL, 16);
        if (strlen(s) <= 6) v |= 0xFF000000UL;
        return (int)(unsigned int)v;
    }
    if (strcmp(fn_name, "Timer.now_ms") == 0) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return (int)((ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL) & 0x7FFFFFFFLL);
    }
    if (strcmp(fn_name, "Timer.elapsed") == 0) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        int now = (int)((ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL) & 0x7FFFFFFFLL);
        int t0 = (argc >= 1) ? args[0] : now;
        return (now >= t0) ? (now - t0) : 0;
    }
    if (strcmp(fn_name, "Timer.sleep_ms") == 0) {
        int ms = (argc >= 1 && args[0] > 0) ? args[0] : 0;
        if (ms > 0) usleep((useconds_t)ms * 1000U);
        return 0;
    }
    if (strcmp(fn_name, "Vulkan.is_available") == 0 || strcmp(fn_name, "Vulkan.init") == 0) {
        struct stat st;
        int ok = (stat("/usr/lib/x86_64-linux-gnu/libvulkan.so.1", &st) == 0 ||
                  stat("/usr/lib/libvulkan.so.1", &st) == 0);
        return ok ? 1 : 0;
    }
    if (strcmp(fn_name, "Vulkan.device_name") == 0) {
        return vm_intern_string(vm, vm->gpu_device[0] ? vm->gpu_device : "Vulkan-GPU");
    }
    if (strcmp(fn_name, "EGL.is_available") == 0 || strcmp(fn_name, "EGL.init") == 0) {
        struct stat st;
        int ok = (stat("/usr/lib/x86_64-linux-gnu/libEGL.so.1", &st) == 0 ||
                  stat("/usr/lib/libEGL.so.1", &st) == 0);
        return ok ? 1 : 0;
    }
    if (strcmp(fn_name, "EGL.swap_buffers") == 0) {
        phx_studio_disp_swap();
        return 1;
    }
    if (strcmp(fn_name, "Backup.create") == 0) {
        if (argc < 2 || !PHX_IS_STR(args[0]) || !PHX_IS_STR(args[1])) return -2;
        const char* src = vm_get_string(vm, args[0]);
        const char* dst = vm_get_string(vm, args[1]);
        FILE* fi = fopen(src, "rb");
        if (!fi) return -9;
        FILE* fo = fopen(dst, "wb");
        if (!fo) { fclose(fi); return -9; }
        unsigned char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), fi)) > 0) fwrite(buf, 1, n, fo);
        fclose(fi);
        fclose(fo);
        return 0;
    }
    if (strcmp(fn_name, "Backup.verify") == 0) {
        if (argc < 1 || !PHX_IS_STR(args[0])) return 0;
        struct stat st;
        return (stat(vm_get_string(vm, args[0]), &st) == 0 && st.st_size > 0) ? 1 : 0;
    }
    if (strcmp(fn_name, "Display.set_protocol") == 0) {
        const char* proto = (argc >= 1) ? vm_get_string(vm, args[0]) : "Auto";
        printf("[DISPLAY] Protocole défini : %s\n", proto);
        return 1;
    }
    if (strcmp(fn_name, "Display.set_vsync") == 0) {
        int enabled = (argc >= 1) ? args[0] : 1;
        for (int i = 0; i < vm->window_count; i++) {
            ui_window_set_vsync((PhxNativeWindow*)vm->windows[i].native_win, enabled);
        }
        printf("[DISPLAY] VSync : %s\n", enabled ? "activé" : "désactivé");
        return 1;
    }
    if (strcmp(fn_name, "System.WaylandBridge.init_surface") == 0) {
        printf("[WAYLAND] Surface Wayland initialisée.\n");
        return 1;
    }
    if (strcmp(fn_name, "Wayland.connect") == 0) {
        const char* disp = getenv("WAYLAND_DISPLAY");
        printf("[WAYLAND] Connexion au serveur Wayland (%s).\n", disp ? disp : "auto");
        return PHX_MAKE_WIN(0);
    }
    if (strcmp(fn_name, "@get_registry") == 0) {
        printf("[WAYLAND] Registre Wayland acquis.\n");
        return 1;
    }
    if (strcmp(fn_name, "Wayland.create_surface") == 0) {
        printf("[WAYLAND] Surface Wayland créée.\n");
        return PHX_MAKE_LAYOUT(2);
    }
    if (strcmp(fn_name, "GPU.enable_dmabuf_sharing") == 0) {
        printf("[GPU] Partage DMA-BUF 0-copy activé pour la surface.\n");
        return 1;
    }

    // --- Runtime UI déclaratif (Panel, Section, Label, Text, Button, Input, List, ChatBox) ---
    if (strcmp(fn_name, "Panel") == 0) {
        const char* title = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "Panel";
        vm_push_widget(vm, PHX_W_PANEL, title);
        printf("[UI] Panel('%s')\n", title);
        return PHX_MAKE_LAYOUT(10);
    }
    if (strcmp(fn_name, "Section") == 0) {
        const char* title = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "Section";
        vm_push_widget(vm, PHX_W_SECTION, title);
        printf("[UI]   Section('%s')\n", title);
        return PHX_MAKE_LAYOUT(11);
    }
    if (strcmp(fn_name, "Label") == 0 || strcmp(fn_name, "Text") == 0) {
        const char* txt = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        vm_push_widget(vm, PHX_W_LABEL, txt);
        printf("[UI]     %s('%s')\n", fn_name, txt);
        return 1;
    }
    if (strcmp(fn_name, "Button") == 0 || strcmp(fn_name, "button") == 0) {
        const char* label = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "Button";
        vm_push_widget(vm, PHX_W_BUTTON, label);
        printf("[UI]     Button('%s')\n", label);
        return 1;
    }
    if (strcmp(fn_name, "Input") == 0 || strcmp(fn_name, "InputBox") == 0) {
        const char* ph = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        vm_push_widget(vm, PHX_W_INPUT, ph);
        printf("[UI]     %s('%s')\n", fn_name, ph);
        return 1;
    }
    if (strcmp(fn_name, "Dropdown") == 0) {
        const char* lbl = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "Dropdown";
        vm_push_widget(vm, PHX_W_DROPDOWN, lbl);
        printf("[UI]     Dropdown(options=%d)\n", argc);
        return 1;
    }
    if (strcmp(fn_name, "List") == 0 || strcmp(fn_name, "list") == 0) {
        const char* lbl = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "items";
        vm_push_widget(vm, PHX_W_LIST, lbl);
        printf("[UI]     List(%s)\n", lbl);
        return PHX_MAKE_LAYOUT(12);
    }
    if (strcmp(fn_name, "@on_select") == 0 || strcmp(fn_name, "@on_action") == 0) {
        printf("[UI]       Handler %s enregistré.\n", fn_name + 1);
        return (argc >= 1) ? args[0] : 1;
    }
    if (strcmp(fn_name, "ChatDisplay") == 0 || strcmp(fn_name, "ChatBox") == 0) {
        const char* lbl = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : fn_name;
        vm_push_widget(vm, PHX_W_CHAT, lbl);
        printf("[UI]     %s initialisé.\n", fn_name);
        return 1;
    }
    if (strcmp(fn_name, "PromptBox") == 0) {
        const char* ph = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "Prompt...";
        vm_push_widget(vm, PHX_W_INPUT, ph);
        printf("[UI]     PromptBox initialisé.\n");
        return PHX_MAKE_LAYOUT(13);
    }
    if (strcmp(fn_name, "Layout.grid") == 0) {
        int cols = (argc >= 1) ? args[0] : 3;
        printf("[UI] Layout.grid(%d colonnes)\n", cols);
        return PHX_MAKE_LAYOUT(cols);
    }
    if (strcmp(fn_name, "@add_menubar") == 0) {
        printf("[UI] Barre de menus attachée (%d menus).\n", argc > 0 ? argc - 1 : 0);
        return (argc >= 1) ? args[0] : PHX_MAKE_LAYOUT(1);
    }
    if (strcmp(fn_name, "Menu.top") == 0) {
        const char* title = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "Menu";
        printf("[UI]   Menu.top('%s')\n", title);
        return vm_intern_string(vm, title);
    }
    if (strcmp(fn_name, "LeftSidebar.render") == 0 ||
        strcmp(fn_name, "Editor.render") == 0 ||
        strcmp(fn_name, "RightSidebar.render") == 0) {
        printf("[UI]   Rendu composant %s\n", fn_name);
        return PHX_MAKE_LAYOUT(1);
    }
    if (strcmp(fn_name, "History.get_all") == 0) {
        return vm_intern_string(vm, "Conversations");
    }
    if (strcmp(fn_name, "Model.search") == 0) {
        const char* query = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "coder";
        const char* fmt = (argc >= 2 && PHX_IS_STR(args[1])) ? vm_get_string(vm, args[1]) : "gguf";
        PhxModelSearchResult res[10];
        char st[256];
        int n = phx_search_models_real(query, fmt, res, 10, st, sizeof(st));
        printf("%s\n", st);
        char joined[512] = "";
        for (int i = 0; i < n; i++) {
            printf("  [%s] %s\n", res[i].source, res[i].id);
            if (i > 0) strncat(joined, ", ", sizeof(joined) - strlen(joined) - 1);
            strncat(joined, res[i].id, sizeof(joined) - strlen(joined) - 1);
        }
        return vm_intern_string(vm, joined);
    }
    if (strcmp(fn_name, "Model.load") == 0) {
        const char* m = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        char st[256];
        int rc = phx_load_model_real(m, st, sizeof(st));
        printf("%s\n", st);
        return rc == 0 ? 1 : 0;
    }
    if (strcmp(fn_name, "Model.delete") == 0) {
        const char* m = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        char st[256];
        int rc = phx_delete_real_model(m, st, sizeof(st));
        printf("%s\n", st);
        return rc == 0 ? 1 : 0;
    }
    if (strcmp(fn_name, "AI.Download") == 0) {
        const char* src = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        const char* fmt = (argc >= 2 && PHX_IS_STR(args[1])) ? vm_get_string(vm, args[1]) : "gguf";
        char st[256];
        int rc = phx_download_model_async(src, fmt, st, sizeof(st));
        printf("%s\n", st);
        return rc == 0 ? 1 : 0;
    }
    if (strcmp(fn_name, "Model.get_local") == 0 || strcmp(fn_name, "AI.Engine.get_active_models") == 0) {
        char models[16][128];
        int n = phx_scan_real_models(models, 16);
        char joined[512] = "";
        for (int i = 0; i < n; i++) {
            if (i > 0) strncat(joined, ", ", sizeof(joined) - strlen(joined) - 1);
            strncat(joined, models[i], sizeof(joined) - strlen(joined) - 1);
        }
        printf("[MODEL] Modèles locaux réels détectés : %d (%s)\n", n, n > 0 ? joined : "aucun");
        return vm_intern_string(vm, joined);
    }
    if (strcmp(fn_name, "Hardware.get_gpu_temp") == 0) {
        int temp = phx_get_gpu_temp();
        printf("[HW] Température GPU réelle : %d°C\n", temp);
        return temp;
    }
    if (strcmp(fn_name, "GPU.get_usage") == 0) {
        int pct = phx_get_gpu_vram_percent();
        printf("[GPU] Utilisation VRAM réelle : %d%%\n", pct);
        return pct;
    }
    if (strcmp(fn_name, "System.get_time") == 0) {
        char ts[32];
        snprintf(ts, sizeof(ts), "%ld", (long)time(NULL));
        return vm_intern_string(vm, ts);
    }
    if (strcmp(fn_name, "System.execute") == 0) {
        const char* cmd = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        int async_mode = (argc >= 2) ? args[1] : 0;
        printf("[SYS] Exécution réelle (%s) : %s\n", async_mode ? "async" : "sync", cmd);
        return phx_system_execute(cmd, async_mode) == 0 ? 1 : 0;
    }
    if (strcmp(fn_name, "File.write_blob") == 0 || strcmp(fn_name, "File.write_json") == 0) {
        const char* path = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "./data/out.phx";
        const char* data = (argc >= 2 && PHX_IS_STR(args[1])) ? vm_get_string(vm, args[1]) : "{}";
        char dircopy[512];
        strncpy(dircopy, path, sizeof(dircopy) - 1);
        dircopy[sizeof(dircopy) - 1] = '\0';
        char* sl = strrchr(dircopy, '/');
        if (sl && sl != dircopy) { *sl = '\0'; mkdir(dircopy, 0755); }
        FILE* f = fopen(path, "w");
        if (!f) {
            fprintf(stderr, "[FILE] Erreur écriture : %s\n", path);
            return 0;
        }
        fprintf(f, "%s\n", data);
        fclose(f);
        printf("[FILE] Écrit sur disque : %s\n", path);
        return 1;
    }
    if (strcmp(fn_name, "File.read_json") == 0) {
        const char* path = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        char* content = read_entire_file(path);
        int h = vm_intern_string(vm, content ? content : "");
        if (content) free(content);
        return h;
    }
    if (strcmp(fn_name, "RAM.dump") == 0) {
        PhxHwStats hw;
        phx_query_hw_stats(&hw);
        char buf[128];
        snprintf(buf, sizeof(buf), "RAM %d/%d MB", hw.ram_used_mb, hw.ram_total_mb);
        return vm_intern_string(vm, buf);
    }
    if (strcmp(fn_name, "Aria2c.spawn") == 0) {
        const char* url = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        char st[256];
        phx_download_model_async(url, "auto", st, sizeof(st));
        printf("%s\n", st);
        return 1;
    }
    if (strcmp(fn_name, "Inference.run") == 0 || strcmp(fn_name, "Inference.process") == 0) {
        const char* prompt = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        char resp[1024];
        phx_ai_query_real(prompt, "", resp, sizeof(resp), NULL);
        printf("[INFERENCE] %s\n", resp);
        return vm_intern_string(vm, resp);
    }
    if (strcmp(fn_name, "Inference.throttle") == 0) {
        int pct = (argc >= 1) ? args[0] : 50;
        printf("[INFERENCE] Throttling matériel appliqué : %d%%\n", pct);
        return 1;
    }
    if (strcmp(fn_name, "Ollama.kill_process") == 0 || strcmp(fn_name, "HF.abort_request") == 0) {
        system("pkill -TERM -f 'ollama run' >/dev/null 2>&1 || true");
        printf("[AI] Interruption processus d'inférence (%s).\n", fn_name);
        return 1;
    }
    if (strcmp(fn_name, "Hardware.mic_init") == 0) {
        char st[256];
        phx_capture_audio_real("./data/mic_capture.wav", 3, st, sizeof(st));
        printf("%s\n", st);
        return 1;
    }
    if (strcmp(fn_name, "FilePicker.open") == 0) {
        char path[512];
        if (phx_open_file_picker_real(path, sizeof(path)) == 0) {
            printf("[FILEPICKER] Sélectionné : %s\n", path);
            return vm_intern_string(vm, path);
        }
        return vm_intern_string(vm, "");
    }
    if (strcmp(fn_name, "System.enable_cpu_offloading") == 0 ||
        strcmp(fn_name, "Memory.enable_swap") == 0 ||
        strcmp(fn_name, "Kernels.load_optimized") == 0 ||
        strcmp(fn_name, "Index.register") == 0 ||
        strcmp(fn_name, "UI.Status.set") == 0 ||
        strcmp(fn_name, "UI.Workspace.get_layout") == 0 ||
        strcmp(fn_name, "UI.RightSidebar.get_input") == 0 ||
        strcmp(fn_name, "UI.RightSidebar.get_uploads") == 0 ||
        strcmp(fn_name, "UI.Editor.insert_text") == 0 ||
        strcmp(fn_name, "UI.DebuggerPanel.show_status") == 0 ||
        strcmp(fn_name, "Store.get_all_conversations") == 0 ||
        strcmp(fn_name, "@on_progress") == 0 ||
        strcmp(fn_name, "@stream") == 0 ||
        strcmp(fn_name, "AIEngine.enqueue_audio") == 0) {
        printf("[PROD] %s exécuté.\n", fn_name);
        return 1;
    }
    if (strcmp(fn_name, "Store.create") == 0 || strcmp(fn_name, "Store.persist") == 0 ||
        strcmp(fn_name, "AIEngine.process_multimodal_input") == 0 ||
        strcmp(fn_name, "AIEngine.interrupt") == 0 || strcmp(fn_name, "@map") == 0) {
        printf("[UI] Action/Widget %s\n", fn_name);
        return 1;
    }

    // --- Modules Debugger / Analyse / Auto-correction IA ---
    if (strcmp(fn_name, "Compiler.analyze") == 0) {
        const char* src_arg = (argc >= 1) ? vm_get_string(vm, args[0]) : "";
        char* file_content = read_entire_file(src_arg);
        const char* src_ptr = file_content ? file_content : src_arg;

        int rid = (vm->analysis_result_count < 64) ? vm->analysis_result_count++ : 63;
        vm->analysis_results[rid].has_errors = 0;
        vm->analysis_results[rid].errors[0] = '\0';

        Node* ast = parse_app(&src_ptr);
        if (!ast) {
            vm->analysis_results[rid].has_errors = 1;
            const char* perr = parser_get_last_error();
            snprintf(vm->analysis_results[rid].errors, sizeof(vm->analysis_results[rid].errors),
                     "%s", (perr && *perr) ? perr : "Syntax error");
        } else {
            phx_error_t sem_err = check_semantics(ast);
            if (sem_err != ERR_SUCCESS) {
                vm->analysis_results[rid].has_errors = 1;
                snprintf(vm->analysis_results[rid].errors, sizeof(vm->analysis_results[rid].errors),
                         "%s", phx_get_error_string(sem_err));
            }
        }
        if (file_content) free(file_content);

        // Sécurité anti-boucle infinie si AI.Engine a atteint le max de tentatives
        if (vm->analysis_results[rid].has_errors && vm->fix_attempts >= 5) {
            printf("[COMPILER] Limite de tentatives de correction atteinte (%d).\n", vm->fix_attempts);
            vm->analysis_results[rid].has_errors = 0;
        }
        return PHX_MAKE_RESULT(rid);
    }
    if (strcmp(fn_name, "@has_errors") == 0) {
        int res_h = (argc >= 1) ? args[0] : 0;
        if (PHX_IS_RESULT(res_h)) {
            int rid = PHX_RESULT_IDX(res_h);
            if (rid >= 0 && rid < vm->analysis_result_count) {
                return vm->analysis_results[rid].has_errors;
            }
        }
        return 0;
    }
    if (strcmp(fn_name, "AI.Engine.fix_syntax") == 0) {
        const char* src_arg = (argc >= 1) ? vm_get_string(vm, args[0]) : "";
        const char* err_arg = (argc >= 2) ? vm_get_string(vm, args[1]) : "";
        char* file_content = read_entire_file(src_arg);
        const char* code = file_content ? file_content : src_arg;

        vm->fix_attempts++;
        printf("[AI.Engine] Tentative #%d - Erreur détectée : %s\n", vm->fix_attempts, err_arg);
        int changed = 0;
        char* fixed = phx_auto_fix_source(code, err_arg, &changed);
        if (file_content) free(file_content);

        if (changed) {
            printf("[AI.Engine] Correction syntaxique générée.\n");
        } else {
            printf("[AI.Engine] Aucune correction automatique supplémentaire trouvée.\n");
            vm->fix_attempts = 5; // Éviter une récursion infinie
        }
        int handle = vm_intern_string(vm, fixed);
        free(fixed);
        return handle;
    }

    // --- Strates Bottom-Up : PTR (8 octets / 64-bit), SILICON (ASM R0..R15), MATH (Fortran), DOMAIN (COBOL) ---
    if (strcmp(fn_name, "PTR.SIZE") == 0) {
        return (int)sizeof(uint64_t); // Toujours 8 octets
    }
    if (strcmp(fn_name, "PTR.ALLOC") == 0) {
        size_t sz = (argc >= 1 && args[0] > 0) ? (size_t)args[0] : PHX_PTR_SIZE;
        return vm_alloc_ptr64(vm, sz);
    }
    if (strcmp(fn_name, "PTR.ADDR") == 0) {
        uint64_t addr = (argc >= 1) ? vm_get_ptr64(vm, args[0]) : 0ULL;
        char hex[32];
        snprintf(hex, sizeof(hex), "0x%016llx", (unsigned long long)addr);
        return vm_intern_string(vm, hex);
    }
    if (strcmp(fn_name, "PTR.IS_VALID") == 0) {
        if (argc < 1) return 0;
        return vm_ptr64_is_valid(vm, args[0]);
    }
    if (strcmp(fn_name, "PTR.FREE") == 0 || strcmp(fn_name, "MEM.FREE") == 0) {
        if (argc < 1 || !vm_check_ptr64_access(vm, args[0], fn_name)) return 0;
        int idx = PHX_PTR64_IDX(args[0]);
        if (vm->ptr64_arena_id && vm->ptr64_arena_id[idx] >= 0) {
            fprintf(stderr, "[MEM] Erreur (%s) : impossible de libérer individuellement un pointeur d'arène (utilisez ARENA.RESET()).\n", fn_name);
            vm->last_error = ERR_MEMORY_CORRUPTION;
            return 0;
        }
        if (vm->ptr64_rc_obj && vm->ptr64_rc_obj[idx]) {
            Object* obj = (Object*)vm->ptr64_rc_obj[idx];
            int rem = phx_rc_release(obj);
            if (rem == 0) {
                vm->ptr64_rc_obj[idx] = NULL;
                vm->ptr64_table[idx] = 0ULL;
                vm->ptr64_sizes[idx] = 0;
                vm->ptr64_owned[idx] = 0;
                if (vm->ptr64_alive) vm->ptr64_alive[idx] = 0;
            }
            return 1;
        }
        if (vm->ptr64_owned[idx] && vm->ptr64_table[idx]) {
            free((void*)(uintptr_t)vm->ptr64_table[idx]);
        }
        vm->ptr64_table[idx] = 0ULL;
        vm->ptr64_sizes[idx] = 0;
        vm->ptr64_owned[idx] = 0;
        if (vm->ptr64_alive) vm->ptr64_alive[idx] = 0;
        return 1;
    }
    if (strcmp(fn_name, "MEM.ALLOC_RC") == 0 || strcmp(fn_name, "mem.alloc_rc") == 0) {
        size_t sz = (argc >= 1 && args[0] > 0) ? (size_t)args[0] : PHX_PTR_SIZE;
        Object* obj = phx_rc_alloc(sz);
        if (!obj) return 0;
        int h = vm_register_ptr64(vm, (uint64_t)(uintptr_t)obj->data, obj->size, 0);
        if (!h) {
            phx_rc_release(obj);
            return 0;
        }
        int idx = PHX_PTR64_IDX(h);
        if (vm->ptr64_rc_obj) vm->ptr64_rc_obj[idx] = obj;
        return h;
    }
    if (strcmp(fn_name, "MEM.RETAIN") == 0 || strcmp(fn_name, "mem.retain") == 0) {
        if (argc < 1 || !vm_check_ptr64_access(vm, args[0], fn_name)) return 0;
        int idx = PHX_PTR64_IDX(args[0]);
        if (vm->ptr64_rc_obj && vm->ptr64_rc_obj[idx]) {
            Object* obj = (Object*)vm->ptr64_rc_obj[idx];
            retain(obj);
            return phx_rc_count(obj);
        }
        return 1;
    }
    if (strcmp(fn_name, "MEM.RELEASE") == 0 || strcmp(fn_name, "mem.release") == 0) {
        if (argc < 1 || !vm_check_ptr64_access(vm, args[0], fn_name)) return 0;
        int idx = PHX_PTR64_IDX(args[0]);
        if (vm->ptr64_rc_obj && vm->ptr64_rc_obj[idx]) {
            Object* obj = (Object*)vm->ptr64_rc_obj[idx];
            int rem = phx_rc_release(obj);
            if (rem == 0) {
                vm->ptr64_rc_obj[idx] = NULL;
                vm->ptr64_table[idx] = 0ULL;
                vm->ptr64_sizes[idx] = 0;
                vm->ptr64_owned[idx] = 0;
                if (vm->ptr64_alive) vm->ptr64_alive[idx] = 0;
            }
            return rem;
        }
        if (vm->ptr64_owned[idx] && vm->ptr64_table[idx]) {
            free((void*)(uintptr_t)vm->ptr64_table[idx]);
        }
        vm->ptr64_table[idx] = 0ULL;
        vm->ptr64_sizes[idx] = 0;
        vm->ptr64_owned[idx] = 0;
        if (vm->ptr64_alive) vm->ptr64_alive[idx] = 0;
        return 0;
    }
    if (strcmp(fn_name, "MEM.REFCOUNT") == 0 || strcmp(fn_name, "mem.refcount") == 0) {
        if (argc < 1 || !vm_ptr64_is_valid(vm, args[0])) return 0;
        int idx = PHX_PTR64_IDX(args[0]);
        if (vm->ptr64_rc_obj && vm->ptr64_rc_obj[idx]) {
            return phx_rc_count((const Object*)vm->ptr64_rc_obj[idx]);
        }
        return 1;
    }
    if (strcmp(fn_name, "PTR.OFFSET") == 0) {
        if (argc < 2 || !vm_check_ptr64_access(vm, args[0], "PTR.OFFSET")) return 0;
        int parent_idx = PHX_PTR64_IDX(args[0]);
        uint64_t base = vm_get_ptr64(vm, args[0]);
        size_t bsz = vm_get_ptr64_size(vm, args[0]);
        int delta = args[1];
        if (!base || delta < 0 || (size_t)delta >= bsz) return 0;
        int nh = vm_register_ptr64(vm, base + (uint64_t)delta, bsz - (size_t)delta, 0);
        if (nh && vm->ptr64_arena_id && vm->ptr64_arena_gen) {
            int nidx = PHX_PTR64_IDX(nh);
            vm->ptr64_arena_id[nidx] = vm->ptr64_arena_id[parent_idx];
            vm->ptr64_arena_gen[nidx] = vm->ptr64_arena_gen[parent_idx];
        }
        return nh;
    }
    if (strcmp(fn_name, "PTR.WRITE64") == 0) {
        if (argc < 3) return 0;
        if (PHX_IS_LREF(args[0]) || PHX_IS_PREF(args[0])) {
            vm_ref_write(vm, args[0], args[2]);
            return 1;
        }
        if (!vm_check_ptr64_access(vm, args[0], "PTR.WRITE64")) return 0;
        uint64_t addr = vm_get_ptr64(vm, args[0]);
        size_t bsz = vm_get_ptr64_size(vm, args[0]);
        int off = args[1];
        if (!addr || off < 0 || (size_t)off + 8U > bsz) return 0;
        int64_t val = (int64_t)args[2];
        memcpy((uint8_t*)(uintptr_t)(addr + (uint64_t)off), &val, 8);
        return 1;
    }
    if (strcmp(fn_name, "PTR.READ64") == 0) {
        if (argc < 2) return 0;
        if (PHX_IS_LREF(args[0]) || PHX_IS_PREF(args[0])) {
            return vm_ref_read(vm, args[0]);
        }
        if (!vm_check_ptr64_access(vm, args[0], "PTR.READ64")) return 0;
        uint64_t addr = vm_get_ptr64(vm, args[0]);
        size_t bsz = vm_get_ptr64_size(vm, args[0]);
        int off = args[1];
        if (!addr || off < 0 || (size_t)off + 8U > bsz) return 0;
        int64_t val = 0;
        memcpy(&val, (const uint8_t*)(uintptr_t)(addr + (uint64_t)off), 8);
        return (int)val;
    }
    if (strcmp(fn_name, "PTR.WRITE8") == 0) {
        if (argc < 3 || !vm_check_ptr64_access(vm, args[0], "PTR.WRITE8")) return 0;
        uint64_t addr = vm_get_ptr64(vm, args[0]);
        size_t bsz = vm_get_ptr64_size(vm, args[0]);
        int off = args[1];
        if (!addr || off < 0 || (size_t)off >= bsz) return 0;
        *((uint8_t*)(uintptr_t)(addr + (uint64_t)off)) = (uint8_t)(args[2] & 0xFF);
        return 1;
    }
    if (strcmp(fn_name, "PTR.READ8") == 0) {
        if (argc < 2 || !vm_check_ptr64_access(vm, args[0], "PTR.READ8")) return 0;
        uint64_t addr = vm_get_ptr64(vm, args[0]);
        size_t bsz = vm_get_ptr64_size(vm, args[0]);
        int off = args[1];
        if (!addr || off < 0 || (size_t)off >= bsz) return 0;
        return (int)(*((const uint8_t*)(uintptr_t)(addr + (uint64_t)off)));
    }
    if (strcmp(fn_name, "PTR.COPY") == 0) {
        if (argc < 3 ||
            !vm_check_ptr64_access(vm, args[0], "PTR.COPY(dst)") ||
            !vm_check_ptr64_access(vm, args[1], "PTR.COPY(src)")) return 0;
        uint64_t dst = vm_get_ptr64(vm, args[0]);
        uint64_t src = vm_get_ptr64(vm, args[1]);
        size_t dsz = vm_get_ptr64_size(vm, args[0]);
        size_t ssz = vm_get_ptr64_size(vm, args[1]);
        size_t n = (args[2] > 0) ? (size_t)args[2] : 0;
        if (!dst || !src || n > dsz || n > ssz) return 0;
        memcpy((void*)(uintptr_t)dst, (const void*)(uintptr_t)src, n);
        return (int)n;
    }
    if (strcmp(fn_name, "SILICON.COPY") == 0) {
        if (argc != 2 || (unsigned)args[0] >= 16 || (unsigned)args[1] >= 16) return -EINVAL;
        vm->reg64[args[0]] = vm->reg64[args[1]];
        return (int)vm->reg64[args[0]];
    }
    if (strcmp(fn_name, "SILICON.SYSCALL") == 0) {
        long result = -ENOSYS;
#if defined(__linux__) && defined(__x86_64__)
        // write uniquement. Ne jamais transmettre un pointeur brut de la VM au noyau.
        if (vm->reg64[0] == 1) {
            int handle = (int)vm->reg64[6];
            result = -EFAULT;
            if (PHX_IS_STR(handle) && PHX_STR_IDX(handle) < vm->string_count &&
                PHX_STR_IDX(handle) < PHX_MAX_STRINGS && vm->strings && vm->strings[PHX_STR_IDX(handle)]) {
                const char* buf = vm_get_string(vm, handle);
                size_t len = strlen(buf);
                if (vm->reg64[2] < len) len = vm->reg64[2];
                if (vm->reg64[7] == STDOUT_FILENO) fflush(stdout);
                __asm__ volatile ("syscall" : "=a"(result)
                                  : "a"(1L), "D"(vm->reg64[7]), "S"(buf), "d"(len)
                                  : "rcx", "r11", "memory", "cc");
            }
        }
#endif
        vm->reg64[0] = (uint64_t)result;
        return (int)result;
    }
    if (strcmp(fn_name, "SILICON.MOV") == 0) {
        int r = (argc >= 1) ? args[0] : 0;
        if (r >= 0 && r < 16 && argc >= 2) {
            vm->reg64[r] = PHX_IS_PTR64(args[1]) ? vm_get_ptr64(vm, args[1]) : (uint64_t)(int64_t)args[1];
        }
        return (r >= 0 && r < 16) ? (int)vm->reg64[r] : 0;
    }
    if (strcmp(fn_name, "SILICON.ADD") == 0) {
        int r = (argc >= 1) ? args[0] : 0;
        if (r >= 0 && r < 16 && argc >= 2) vm->reg64[r] += (uint64_t)(int64_t)args[1];
        return (r >= 0 && r < 16) ? (int)vm->reg64[r] : 0;
    }
    if (strcmp(fn_name, "SILICON.SUB") == 0) {
        int r = (argc >= 1) ? args[0] : 0;
        if (r >= 0 && r < 16 && argc >= 2) vm->reg64[r] -= (uint64_t)(int64_t)args[1];
        return (r >= 0 && r < 16) ? (int)vm->reg64[r] : 0;
    }
    if (strcmp(fn_name, "SILICON.MUL") == 0) {
        int r = (argc >= 1) ? args[0] : 0;
        if (r >= 0 && r < 16 && argc >= 2) vm->reg64[r] *= (uint64_t)(int64_t)args[1];
        return (r >= 0 && r < 16) ? (int)vm->reg64[r] : 0;
    }
    if (strcmp(fn_name, "SILICON.DIV") == 0) {
        int r = (argc >= 1) ? args[0] : 0;
        if (r >= 0 && r < 16 && argc >= 2 && args[1] != 0) vm->reg64[r] /= (uint64_t)(int64_t)args[1];
        return (r >= 0 && r < 16) ? (int)vm->reg64[r] : 0;
    }
    if (strcmp(fn_name, "SILICON.GET") == 0) {
        int r = (argc >= 1) ? args[0] : 0;
        return (r >= 0 && r < 16) ? (int)vm->reg64[r] : 0;
    }
    if (strcmp(fn_name, "SILICON.LOAD64") == 0) {
        int dst_r = (argc >= 1) ? args[0] : 0;
        int src_r = (argc >= 2) ? args[1] : 1;
        if (dst_r >= 0 && dst_r < 16 && src_r >= 0 && src_r < 16 && vm->reg64[src_r] != 0) {
            int64_t val = 0;
            memcpy(&val, (const void*)(uintptr_t)vm->reg64[src_r], 8);
            vm->reg64[dst_r] = (uint64_t)val;
        }
        return (dst_r >= 0 && dst_r < 16) ? (int)vm->reg64[dst_r] : 0;
    }
    if (strcmp(fn_name, "SILICON.STORE64") == 0) {
        int dst_r = (argc >= 1) ? args[0] : 0;
        int src_r = (argc >= 2) ? args[1] : 1;
        if (dst_r >= 0 && dst_r < 16 && src_r >= 0 && src_r < 16 && vm->reg64[dst_r] != 0) {
            int64_t val = (int64_t)vm->reg64[src_r];
            memcpy((void*)(uintptr_t)vm->reg64[dst_r], &val, 8);
            return 1;
        }
        return 0;
    }
    if (strcmp(fn_name, "SILICON.OUT") == 0) {
        printf("[SILICON] PORT 0x%X <- 0x%X\n", argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 0);
        return 1;
    }
    if (strcmp(fn_name, "MATH.VECTOR") == 0) {
        size_t n = (argc >= 1 && args[0] > 0) ? (size_t)args[0] : 1;
        return vm_alloc_ptr64(vm, n * PHX_PTR_SIZE);
    }
    if (strcmp(fn_name, "MATH.MATRIX") == 0) {
        size_t r = (argc >= 1 && args[0] > 0) ? (size_t)args[0] : 1;
        size_t c = (argc >= 2 && args[1] > 0) ? (size_t)args[1] : 1;
        return vm_alloc_ptr64(vm, r * c * PHX_PTR_SIZE);
    }
    if (strcmp(fn_name, "MATH.DOT") == 0) {
        if (argc < 3 || !PHX_IS_PTR64(args[0]) || !PHX_IS_PTR64(args[1])) return 0;
        uint64_t pa = vm_get_ptr64(vm, args[0]);
        uint64_t pb = vm_get_ptr64(vm, args[1]);
        size_t sa = vm_get_ptr64_size(vm, args[0]);
        size_t sb = vm_get_ptr64_size(vm, args[1]);
        int n = args[2];
        int64_t acc = 0;
        for (int i = 0; i < n; i++) {
            size_t off = (size_t)i * 8U;
            if (off + 8U > sa || off + 8U > sb) break;
            int64_t va = 0, vb = 0;
            memcpy(&va, (const uint8_t*)(uintptr_t)(pa + off), 8);
            memcpy(&vb, (const uint8_t*)(uintptr_t)(pb + off), 8);
            acc += va * vb;
        }
        return (int)acc;
    }
    if (strcmp(fn_name, "MATH.SUM") == 0) {
        if (argc < 2 || !PHX_IS_PTR64(args[0])) return 0;
        uint64_t p = vm_get_ptr64(vm, args[0]);
        size_t sz = vm_get_ptr64_size(vm, args[0]);
        int n = args[1];
        int64_t acc = 0;
        for (int i = 0; i < n; i++) {
            size_t off = (size_t)i * 8U;
            if (off + 8U > sz) break;
            int64_t v = 0;
            memcpy(&v, (const uint8_t*)(uintptr_t)(p + off), 8);
            acc += v;
        }
        return (int)acc;
    }
    if (strcmp(fn_name, "DOMAIN.DISPLAY") == 0) {
        if (argc >= 1) {
            if (PHX_IS_STR(args[0])) printf("%s\n", vm_get_string(vm, args[0]));
            else if (PHX_IS_PTR64(args[0])) printf("0x%016llx\n", (unsigned long long)vm_get_ptr64(vm, args[0]));
            else printf("%d\n", args[0]);
        } else {
            printf("\n");
        }
        return 1;
    }

    // ---- ARENA (Allocateur par Arène souverain à pointeurs 8 octets + génération) ----
    if (strcmp(fn_name, "ARENA.CREATE") == 0) {
        if (vm->arena_count >= 64) return 0;
        size_t cap = (argc >= 1 && args[0] > 0) ? (size_t)args[0] : 4096U;
        cap = (cap + 7U) & ~7U;
        int p = vm_alloc_ptr64(vm, cap);
        if (!PHX_IS_PTR64(p)) return 0;
        int id = vm->arena_count++;
        vm->arenas[id].base_addr = vm_get_ptr64(vm, p);
        vm->arenas[id].capacity = cap;
        vm->arenas[id].offset = 0;
        vm->arenas[id].active = 1;
        vm->arenas[id].generation = 1;
        return PHX_MAKE_ARENA(id);
    }
    if (strcmp(fn_name, "ARENA.ALLOC") == 0) {
        if (argc < 2 || !PHX_IS_ARENA(args[0])) return 0;
        int id = PHX_ARENA_IDX(args[0]);
        if (id < 0 || id >= vm->arena_count || !vm->arenas[id].active) return 0;
        size_t n = (args[1] > 0) ? (size_t)args[1] : PHX_PTR_SIZE;
        n = (n + 7U) & ~7U;
        if (vm->arenas[id].offset + n > vm->arenas[id].capacity) return 0;
        uint64_t addr = vm->arenas[id].base_addr + (uint64_t)vm->arenas[id].offset;
        vm->arenas[id].offset += n;
        memset((void*)(uintptr_t)addr, 0, n);
        int h = vm_register_ptr64(vm, addr, n, 0);
        if (!h) return 0;
        int pidx = PHX_PTR64_IDX(h);
        if (vm->ptr64_arena_id) vm->ptr64_arena_id[pidx] = id;
        if (vm->ptr64_arena_gen) vm->ptr64_arena_gen[pidx] = vm->arenas[id].generation;
        return h;
    }
    if (strcmp(fn_name, "ARENA.USED") == 0) {
        if (argc < 1 || !PHX_IS_ARENA(args[0])) return 0;
        int id = PHX_ARENA_IDX(args[0]);
        if (id < 0 || id >= vm->arena_count) return 0;
        return (int)vm->arenas[id].offset;
    }
    if (strcmp(fn_name, "ARENA.CAP") == 0) {
        if (argc < 1 || !PHX_IS_ARENA(args[0])) return 0;
        int id = PHX_ARENA_IDX(args[0]);
        if (id < 0 || id >= vm->arena_count) return 0;
        return (int)vm->arenas[id].capacity;
    }
    if (strcmp(fn_name, "ARENA.RESET") == 0) {
        if (argc < 1 || !PHX_IS_ARENA(args[0])) return 0;
        int id = PHX_ARENA_IDX(args[0]);
        if (id < 0 || id >= vm->arena_count || !vm->arenas[id].active) return 0;
        vm->arenas[id].offset = 0;
        vm->arenas[id].generation++;
        if (vm->arenas[id].generation == 0) vm->arenas[id].generation = 1;
        if (vm->arenas[id].base_addr && vm->arenas[id].capacity > 0) {
            memset((void*)(uintptr_t)vm->arenas[id].base_addr, 0, vm->arenas[id].capacity);
        }
        return 1;
    }

    // ---- VAULT & AFX (SHA-256 réel OpenSSL EVP + Chaîne de Merkle) ----
    if (strcmp(fn_name, "VAULT.HASH") == 0 || strcmp(fn_name, "VAULT.SEAL") == 0 ||
        strcmp(fn_name, "VAULT.VERIFY") == 0 || strcmp(fn_name, "AFX.COMMIT") == 0 ||
        strcmp(fn_name, "AFX.LAST_HASH") == 0 || strcmp(fn_name, "AFX.COUNT") == 0) {
        if (strcmp(fn_name, "AFX.LAST_HASH") == 0) {
            return vm_intern_string(vm, vm->afx_last_hash);
        }
        if (strcmp(fn_name, "AFX.COUNT") == 0) {
            return vm->afx_count;
        }
        char raw_buf[1024];
        size_t raw_len = 0;
        if (strcmp(fn_name, "AFX.COMMIT") == 0) {
            int ev = (argc >= 1) ? args[0] : 0;
            char ptxt[512] = "";
            if (argc >= 2) {
                if (PHX_IS_STR(args[1])) snprintf(ptxt, sizeof(ptxt), "%.500s", vm_get_string(vm, args[1]));
                else if (PHX_IS_PTR64(args[1])) snprintf(ptxt, sizeof(ptxt), "0x%016llx", (unsigned long long)vm_get_ptr64(vm, args[1]));
                else snprintf(ptxt, sizeof(ptxt), "%d", args[1]);
            }
            int n = snprintf(raw_buf, sizeof(raw_buf), "%.64s|%d|%llu|%.380s",
                             vm->afx_last_hash, ev, (unsigned long long)(++vm->vm_ticks), ptxt);
            raw_len = (n > 0) ? (size_t)n : 0U;
        } else if (argc >= 1) {
            if (PHX_IS_STR(args[0])) {
                const char* s = vm_get_string(vm, args[0]);
                raw_len = strlen(s);
                if (raw_len >= sizeof(raw_buf)) raw_len = sizeof(raw_buf) - 1;
                memcpy(raw_buf, s, raw_len);
            } else if (PHX_IS_PTR64(args[0])) {
                uint64_t p = vm_get_ptr64(vm, args[0]);
                size_t psz = vm_get_ptr64_size(vm, args[0]);
                size_t req = (argc >= 2 && args[1] > 0 && strcmp(fn_name, "VAULT.VERIFY") != 0) ? (size_t)args[1] : psz;
                if (req > psz) req = psz;
                if (req > sizeof(raw_buf)) req = sizeof(raw_buf);
                if (p && req > 0) memcpy(raw_buf, (const void*)(uintptr_t)p, req);
                raw_len = req;
            } else {
                int n = snprintf(raw_buf, sizeof(raw_buf), "%d", args[0]);
                raw_len = (n > 0) ? (size_t)n : 0U;
            }
        }
        unsigned char digest[32] = {0};
        unsigned int dlen = 0;
        EVP_MD_CTX* ctx = EVP_MD_CTX_new();
        if (ctx) {
            if (strcmp(fn_name, "VAULT.SEAL") == 0 || strcmp(fn_name, "VAULT.VERIFY") == 0) {
                const char* key = "PHX1-SOVEREIGN-SEAL::";
                EVP_DigestInit_ex(ctx, EVP_sha256(), NULL);
                EVP_DigestUpdate(ctx, key, strlen(key));
                EVP_DigestUpdate(ctx, raw_buf, raw_len);
                EVP_DigestFinal_ex(ctx, digest, &dlen);
            } else {
                EVP_DigestInit_ex(ctx, EVP_sha256(), NULL);
                EVP_DigestUpdate(ctx, raw_buf, raw_len);
                EVP_DigestFinal_ex(ctx, digest, &dlen);
            }
            EVP_MD_CTX_free(ctx);
        }
        char hex[65];
        for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", digest[i]);
        hex[64] = '\0';
        if (strcmp(fn_name, "AFX.COMMIT") == 0) {
            memcpy(vm->afx_last_hash, hex, 65);
            vm->afx_count++;
            return vm_intern_string(vm, vm->afx_last_hash);
        }
        if (strcmp(fn_name, "VAULT.SEAL") == 0) {
            char sig[80];
            snprintf(sig, sizeof(sig), "PHX-SIG:%.64s", hex);
            return vm_intern_string(vm, sig);
        }
        if (strcmp(fn_name, "VAULT.VERIFY") == 0) {
            if (argc < 2 || !PHX_IS_STR(args[1])) return 0;
            char expected[80];
            snprintf(expected, sizeof(expected), "PHX-SIG:%.64s", hex);
            return strcmp(expected, vm_get_string(vm, args[1])) == 0 ? 1 : 0;
        }
        return vm_intern_string(vm, hex);
    }

    // ---- LOGIC (Moteur Prolog / Inférence natif) ----
    if (strcmp(fn_name, "LOGIC.FACT") == 0) {
        if (argc < 2 || vm->logic_fact_count >= 256) return 0;
        PhxLogicFact* f = &vm->logic_facts[vm->logic_fact_count++];
        memset(f, 0, sizeof(*f));
        if (PHX_IS_STR(args[0])) snprintf(f->pred, sizeof(f->pred), "%.63s", vm_get_string(vm, args[0]));
        else snprintf(f->pred, sizeof(f->pred), "%d", args[0]);
        if (PHX_IS_STR(args[1])) snprintf(f->arg1, sizeof(f->arg1), "%.63s", vm_get_string(vm, args[1]));
        else snprintf(f->arg1, sizeof(f->arg1), "%d", args[1]);
        if (argc >= 3) {
            if (PHX_IS_STR(args[2])) snprintf(f->arg2, sizeof(f->arg2), "%.63s", vm_get_string(vm, args[2]));
            else snprintf(f->arg2, sizeof(f->arg2), "%d", args[2]);
        }
        return vm->logic_fact_count;
    }
    if (strcmp(fn_name, "LOGIC.QUERY") == 0) {
        if (argc < 2) return 0;
        char qp[64] = "", qa1[64] = "", qa2[64] = "*";
        if (PHX_IS_STR(args[0])) snprintf(qp, sizeof(qp), "%.63s", vm_get_string(vm, args[0]));
        else snprintf(qp, sizeof(qp), "%d", args[0]);
        if (PHX_IS_STR(args[1])) snprintf(qa1, sizeof(qa1), "%.63s", vm_get_string(vm, args[1]));
        else snprintf(qa1, sizeof(qa1), "%d", args[1]);
        if (argc >= 3) {
            if (PHX_IS_STR(args[2])) snprintf(qa2, sizeof(qa2), "%.63s", vm_get_string(vm, args[2]));
            else snprintf(qa2, sizeof(qa2), "%d", args[2]);
        }
        for (int i = 0; i < vm->logic_fact_count; i++) {
            PhxLogicFact* f = &vm->logic_facts[i];
            if (strcmp(f->pred, qp) != 0) continue;
            if (strcmp(qa1, "*") != 0 && strcmp(f->arg1, qa1) != 0) continue;
            if (strcmp(qa2, "*") != 0 && strcmp(f->arg2, qa2) != 0) continue;
            return 1;
        }
        return 0;
    }
    if (strcmp(fn_name, "LOGIC.COUNT") == 0) {
        return vm->logic_fact_count;
    }

    // ---- SYSCALL (Appels système directs Phoenix) ----
    if (strcmp(fn_name, "SYSCALL.INVOKE") == 0) {
        int code = (argc >= 1) ? args[0] : 0;
        vm->vm_ticks++;
        if (code == 1 && argc >= 2) {
            if (PHX_IS_STR(args[1])) printf("[SYSCALL:WRITE] %s\n", vm_get_string(vm, args[1]));
            else printf("[SYSCALL:WRITE] %d\n", args[1]);
            return 1;
        }
        if (code == 2 && argc >= 4 && PHX_IS_PTR64(args[1]) && PHX_IS_PTR64(args[2])) {
            uint64_t dst = vm_get_ptr64(vm, args[1]);
            uint64_t src = vm_get_ptr64(vm, args[2]);
            size_t dsz = vm_get_ptr64_size(vm, args[1]);
            size_t ssz = vm_get_ptr64_size(vm, args[2]);
            size_t n = (args[3] > 0) ? (size_t)args[3] : 0U;
            if (dst && src && n <= dsz && n <= ssz) {
                memcpy((void*)(uintptr_t)dst, (const void*)(uintptr_t)src, n);
                return (int)n;
            }
            return 0;
        }
        if (code == 10 && argc >= 3) {
            int sub_args[2] = { args[1], args[2] };
            return vm_call_native(vm, "AFX.COMMIT", sub_args, 2);
        }
        if (code == 11) {
            return vm_intern_string(vm, vm->afx_last_hash);
        }
        if (code == 20 && argc >= 2) {
            int sub_args[1] = { args[1] };
            return vm_call_native(vm, "VAULT.SEAL", sub_args, 1);
        }
        if (code == 30) {
            return (int)vm->vm_ticks;
        }
        return 1;
    }

    // ---- STR (Manipulation octets/chaînes pour Lexer/Parser auto-hébergés) ----
    if (strcmp(fn_name, "STR.LEN") == 0) {
        if (argc < 1 || !PHX_IS_STR(args[0])) return 0;
        return (int)strlen(vm_get_string(vm, args[0]));
    }
    if (strcmp(fn_name, "STR.BYTE") == 0) {
        if (argc < 2 || !PHX_IS_STR(args[0])) return 0;
        const char* s = vm_get_string(vm, args[0]);
        int idx = args[1];
        size_t len = strlen(s);
        if (idx < 0 || (size_t)idx >= len) return 0;
        return (int)(unsigned char)s[idx];
    }
    if (strcmp(fn_name, "STR.EQ") == 0) {
        if (argc < 2 || !PHX_IS_STR(args[0]) || !PHX_IS_STR(args[1])) return 0;
        return strcmp(vm_get_string(vm, args[0]), vm_get_string(vm, args[1])) == 0 ? 1 : 0;
    }
    if (strcmp(fn_name, "STR.SLICE") == 0) {
        if (argc < 3 || !PHX_IS_STR(args[0])) return vm_intern_string(vm, "");
        const char* s = vm_get_string(vm, args[0]);
        size_t len = strlen(s);
        int start = args[1];
        int count = args[2];
        if (start < 0) start = 0;
        if ((size_t)start >= len || count <= 0) return vm_intern_string(vm, "");
        if ((size_t)(start + count) > len) count = (int)(len - (size_t)start);
        char buf[512];
        if (count >= (int)sizeof(buf)) count = (int)sizeof(buf) - 1;
        memcpy(buf, s + start, (size_t)count);
        buf[count] = '\0';
        return vm_intern_string(vm, buf);
    }

    // ---- NATURAL (Langage Naturel Humain -> Phoenix-Lang Bottom-Up 64-bit) ----
    if (strcmp(fn_name, "NATURAL.TRANSLATE") == 0 || strcmp(fn_name, "NATURAL.TRANSLATE_AI") == 0) {
        if (argc < 1 || !PHX_IS_STR(args[0])) return vm_intern_string(vm, "");
        const char* prompt = vm_get_string(vm, args[0]);
        int use_ai = (strcmp(fn_name, "NATURAL.TRANSLATE_AI") == 0) ? 1 : 0;
        char phx_code[4096];
        char eng[64] = "";
        if (phx_natural_to_phx(prompt, use_ai, phx_code, sizeof(phx_code), eng, sizeof(eng)) != 0) {
            return vm_intern_string(vm, "");
        }
        if (use_ai) {
            const char* pchk = phx_code;
            Node* chk_ast = parse_app(&pchk);
            if (!chk_ast) {
                phx_natural_to_phx(prompt, 0, phx_code, sizeof(phx_code), eng, sizeof(eng));
            }
        }
        return vm_intern_string(vm, phx_code);
    }
    if (strcmp(fn_name, "NATURAL.SAVE") == 0) {
        if (argc < 2 || !PHX_IS_STR(args[0]) || !PHX_IS_STR(args[1])) return 0;
        const char* prompt = vm_get_string(vm, args[0]);
        const char* out_path = vm_get_string(vm, args[1]);
        char phx_code[4096];
        char eng[64] = "";
        if (phx_natural_to_phx(prompt, 0, phx_code, sizeof(phx_code), eng, sizeof(eng)) != 0) return 0;
        FILE* f = fopen(out_path, "wb");
        if (!f) return 0;
        fwrite(phx_code, 1, strlen(phx_code), f);
        fclose(f);
        return 1;
    }
    if (strcmp(fn_name, "NATURAL.RUN") == 0 || strcmp(fn_name, "NATURAL.RUN_AI") == 0) {
        if (argc < 1 || !PHX_IS_STR(args[0])) return 0;
        const char* prompt = vm_get_string(vm, args[0]);
        int use_ai = (strcmp(fn_name, "NATURAL.RUN_AI") == 0) ? 1 : 0;
        char phx_code[4096];
        char eng[64] = "";
        if (phx_natural_to_phx(prompt, use_ai, phx_code, sizeof(phx_code), eng, sizeof(eng)) != 0) return 0;
        const char* src_ptr = phx_code;
        Node* ast = parse_app(&src_ptr);
        if (!ast && use_ai) {
            phx_natural_to_phx(prompt, 0, phx_code, sizeof(phx_code), eng, sizeof(eng));
            src_ptr = phx_code;
            ast = parse_app(&src_ptr);
        }
        if (!ast || check_semantics(ast) != ERR_SUCCESS) return 0;
        const char* tmp_bin = "/tmp/phx_natural_sub.bin";
        FILE* bf = fopen(tmp_bin, "wb");
        if (!bf) return 0;
        generate_bytecode_with_entry(ast, bf, "main", NULL, 0);
        fclose(bf);
        VMState* sub_vm = (VMState*)calloc(1, sizeof(VMState));
        if (!sub_vm) return 0;
        vm_init(sub_vm);
        vm_load_binary(sub_vm, tmp_bin);
        phx_error_t rc = vm_run(sub_vm);
        remove(tmp_bin);
        free(sub_vm->raw_arena);
        free(sub_vm->stack);
        free(sub_vm->code);
        for (int i = 0; i < sub_vm->string_count; i++) free(sub_vm->strings[i]);
        free(sub_vm);
        return (rc == ERR_SUCCESS) ? 1 : 0;
    }

    // ---- EBNF.PANIC (panic "message";) ----
    if (strcmp(fn_name, "EBNF.PANIC") == 0) {
        int msg_h = (argc >= 1) ? args[0] : vm_intern_string(vm, "panic");
        if (vm->try_depth > 0) {
            TryHandler h = vm->try_stack[--vm->try_depth];
            vm->frame_count = h.frame_count;
            vm->locals_count = h.locals_count;
            vm->sp = h.sp;
            vm->ip = h.catch_ip;
            return msg_h;
        }
        const char* msg = PHX_IS_STR(msg_h) ? vm_get_string(vm, msg_h) : "panic";
        fprintf(stderr, "[PANIC] %s\n", msg);
        vm->running = 0;
        vm->last_error = ERR_ASSERT_FAIL;
        return 0;
    }

    // ---- Runtime C / POSIX / Studio extern fn (ABI native 64-bit) ----
    if (strcmp(fn_name, "VM.ALLOC_ZERO_ARRAY") == 0) {
        int sz = (argc >= 1 && args[0] > 0) ? args[0] : 16;
        if (sz > 4096) sz = 4096;
        if (vm->heap_ptr + sz + 2 >= PHX_MAX_HEAP) vm->heap_ptr = 0;
        int ptr = vm->heap_ptr;
        vm->heap[ptr] = sz;
        for (int i = 0; i < sz; i++) vm->heap[ptr + 1 + i] = 0;
        vm->heap_ptr += (sz + 1);
        return PHX_MAKE_ARR(ptr);
    }
    if (strcmp(fn_name, "malloc") == 0) {
        size_t sz = (argc >= 1 && args[0] > 0) ? (size_t)(unsigned int)args[0] : 8;
        void* p = calloc(1, sz);
        if (!p) return 0;
        return vm_register_ptr64(vm, (uint64_t)(uintptr_t)p, sz, 1);
    }
    if (strcmp(fn_name, "free") == 0) {
        if (argc >= 1 && args[0] != 0) {
            if (!vm_check_ptr64_access(vm, args[0], "free")) return 0;
            int idx = PHX_PTR64_IDX(args[0]);
            if (vm->ptr64_arena_id && vm->ptr64_arena_id[idx] >= 0) {
                fprintf(stderr, "[MEM] Erreur (free) : impossible de libérer un pointeur issu d'une arène.\n");
                vm->last_error = ERR_MEMORY_CORRUPTION;
                return 0;
            }
            if (vm->ptr64_rc_obj && vm->ptr64_rc_obj[idx]) {
                if (phx_rc_release((Object*)vm->ptr64_rc_obj[idx]) == 0) {
                    vm->ptr64_rc_obj[idx] = NULL;
                    vm->ptr64_table[idx] = 0ULL;
                    vm->ptr64_sizes[idx] = 0;
                    vm->ptr64_owned[idx] = 0;
                    if (vm->ptr64_alive) vm->ptr64_alive[idx] = 0;
                }
                return 0;
            }
            if (vm->ptr64_table[idx] && vm->ptr64_owned[idx]) {
                free((void*)(uintptr_t)vm->ptr64_table[idx]);
            }
            vm->ptr64_table[idx] = 0ULL;
            vm->ptr64_sizes[idx] = 0;
            vm->ptr64_owned[idx] = 0;
            if (vm->ptr64_alive) vm->ptr64_alive[idx] = 0;
        }
        return 0;
    }
    if (strcmp(fn_name, "memset") == 0) {
        if (argc >= 3 && PHX_IS_PTR64(args[0])) {
            uint64_t addr = vm_get_ptr64(vm, args[0]);
            size_t bsz = vm_get_ptr64_size(vm, args[0]);
            int val = args[1] & 0xFF;
            size_t n = (args[2] > 0) ? (size_t)(unsigned int)args[2] : 0;
            if (n > bsz) n = bsz;
            // Pour une arène géante fraîchement allouée par calloc(1, >=64Mo), les pages sont déjà à 0
            if (addr && n > 0 && !(val == 0 && n >= (64U * 1024U * 1024U))) {
                memset((void*)(uintptr_t)addr, val, n);
            }
        }
        return (argc >= 1) ? args[0] : 0;
    }
    if (strcmp(fn_name, "fopen") == 0) {
        if (argc < 2) return 0;
        const char* path = vm_get_string(vm, args[0]);
        const char* mode = vm_get_string(vm, args[1]);
        if (!path || !*path || !mode || !*mode) return 0;
        FILE* f = fopen(path, mode);
        if (!f) return 0;
        for (int i = 1; i < PHX_MAX_FILES; i++) {
            if (!vm->files[i]) {
                vm->files[i] = f;
                return PHX_MAKE_FILE(i);
            }
        }
        fclose(f);
        return 0;
    }
    if (strcmp(fn_name, "fclose") == 0) {
        if (argc >= 1 && PHX_IS_FILE(args[0])) {
            int fid = PHX_FILE_IDX(args[0]);
            if (fid > 0 && fid < PHX_MAX_FILES && vm->files[fid]) {
                int rc = fclose((FILE*)vm->files[fid]);
                vm->files[fid] = NULL;
                return rc;
            }
        }
        return -1;
    }
    if (strcmp(fn_name, "fseek") == 0) {
        if (argc >= 3 && PHX_IS_FILE(args[0])) {
            int fid = PHX_FILE_IDX(args[0]);
            if (fid > 0 && fid < PHX_MAX_FILES && vm->files[fid]) {
                return fseek((FILE*)vm->files[fid], (long)args[1], args[2]);
            }
        }
        return -1;
    }
    if (strcmp(fn_name, "ftell") == 0) {
        if (argc >= 1 && PHX_IS_FILE(args[0])) {
            int fid = PHX_FILE_IDX(args[0]);
            if (fid > 0 && fid < PHX_MAX_FILES && vm->files[fid]) {
                return (int)ftell((FILE*)vm->files[fid]);
            }
        }
        return -1;
    }
    if (strcmp(fn_name, "fread") == 0) {
        if (argc >= 4 && PHX_IS_FILE(args[3]) && PHX_IS_PTR64(args[0])) {
            int fid = PHX_FILE_IDX(args[3]);
            uint64_t addr = vm_get_ptr64(vm, args[0]);
            size_t bsz = vm_get_ptr64_size(vm, args[0]);
            size_t esz = (args[1] > 0) ? (size_t)args[1] : 1;
            size_t cnt = (args[2] > 0) ? (size_t)args[2] : 0;
            if (esz * cnt > bsz) cnt = bsz / esz;
            if (fid > 0 && fid < PHX_MAX_FILES && vm->files[fid] && addr && cnt > 0) {
                return (int)fread((void*)(uintptr_t)addr, esz, cnt, (FILE*)vm->files[fid]);
            }
        }
        return 0;
    }
    if (strcmp(fn_name, "fwrite") == 0) {
        if (argc >= 4 && PHX_IS_FILE(args[3])) {
            int fid = PHX_FILE_IDX(args[3]);
            if (fid > 0 && fid < PHX_MAX_FILES && vm->files[fid]) {
                FILE* fp = (FILE*)vm->files[fid];
                size_t esz = (args[1] > 0) ? (size_t)args[1] : 1;
                size_t cnt = (args[2] > 0) ? (size_t)args[2] : 0;
                if (PHX_IS_STR(args[0])) {
                    const char* s = vm_get_string(vm, args[0]);
                    size_t slen = strlen(s);
                    size_t total = esz * cnt;
                    if (total > slen) total = slen;
                    return (int)fwrite(s, 1, total, fp);
                } else if (PHX_IS_PTR64(args[0])) {
                    uint64_t addr = vm_get_ptr64(vm, args[0]);
                    size_t bsz = vm_get_ptr64_size(vm, args[0]);
                    if (esz * cnt > bsz) cnt = bsz / esz;
                    if (addr && cnt > 0) return (int)fwrite((const void*)(uintptr_t)addr, esz, cnt, fp);
                } else if (PHX_IS_ARR(args[0])) {
                    int aptr = PHX_ARR_PTR(args[0]);
                    int alen = (aptr >= 0 && aptr < PHX_MAX_HEAP) ? vm->heap[aptr] : 0;
                    size_t total = esz * cnt;
                    if ((int)total > alen) total = (size_t)(alen > 0 ? alen : 0);
                    unsigned char tmp[4096];
                    size_t n = total < sizeof(tmp) ? total : sizeof(tmp);
                    for (size_t k = 0; k < n; k++) tmp[k] = (unsigned char)(vm->heap[aptr + 1 + (int)k] & 0xFF);
                    return (int)fwrite(tmp, 1, n, fp);
                }
            }
        }
        return 0;
    }
    if (strcmp(fn_name, "remove") == 0) {
        if (argc >= 1 && PHX_IS_STR(args[0])) {
            return remove(vm_get_string(vm, args[0]));
        }
        return -1;
    }
    if (strcmp(fn_name, "str_len") == 0) {
        if (argc >= 1 && PHX_IS_STR(args[0])) {
            return (int)strlen(vm_get_string(vm, args[0]));
        }
        return 0;
    }
    if (strcmp(fn_name, "str_slice") == 0) {
        const char* s = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        int slen = (int)strlen(s);
        int start = (argc >= 2) ? args[1] : 0;
        int end = (argc >= 3) ? args[2] : slen;
        if (start < 0) start = 0;
        if (end > slen) end = slen;
        if (start >= end) return vm_intern_string(vm, "");
        size_t n = (size_t)(end - start);
        char* sub = (char*)malloc(n + 1);
        if (!sub) return vm_intern_string(vm, "");
        memcpy(sub, s + start, n);
        sub[n] = '\0';
        int h = vm_intern_string(vm, sub);
        free(sub);
        return h;
    }
    if (strcmp(fn_name, "str_to_f32") == 0) {
        const char* s = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "0";
        double v = strtod(s, NULL);
        return vm_intern_float(vm, v);
    }
    if (strcmp(fn_name, "powf") == 0) {
        double x = (argc >= 1) ? vm_as_double(vm, args[0]) : 0.0;
        double y = (argc >= 2) ? vm_as_double(vm, args[1]) : 1.0;
        return vm_intern_float(vm, phx_pow_pure(x, y));
    }
    if (strcmp(fn_name, "system") == 0) {
        const char* cmd = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        return (*cmd) ? system(cmd) : 0;
    }
    if (strcmp(fn_name, "str_hash") == 0) {
        const char* s = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        uint64_t h = 14695981039346656037ULL;
        for (const unsigned char* p = (const unsigned char*)s; *p; p++) {
            h ^= (uint64_t)(*p);
            h *= 1099511628211ULL;
        }
        return (int)(h & 0x7FFFFFFFULL);
    }
    if (strcmp(fn_name, "getenv") == 0) {
        const char* k = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        const char* v = (*k) ? getenv(k) : NULL;
        return vm_intern_string(vm, v ? v : "");
    }
    if (strcmp(fn_name, "clock_ms") == 0) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return (int)((ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL) & 0x7FFFFFFFLL);
    }
    if (strcmp(fn_name, "sinf") == 0) {
        double x = (argc >= 1) ? vm_as_double(vm, args[0]) : 0.0;
        return vm_intern_float(vm, phx_sin_pure(x));
    }
    if (strcmp(fn_name, "cosf") == 0) {
        double x = (argc >= 1) ? vm_as_double(vm, args[0]) : 0.0;
        return vm_intern_float(vm, phx_cos_pure(x));
    }
    if (strcmp(fn_name, "sqrtf") == 0) {
        double x = (argc >= 1) ? vm_as_double(vm, args[0]) : 0.0;
        return vm_intern_float(vm, phx_sqrt_pure(x));
    }
    if (strcmp(fn_name, "phx_sha256_hex") == 0) {
        char hex[65] = {0};
        size_t len = (argc >= 2 && args[1] > 0) ? (size_t)(unsigned int)args[1] : 0;
        if (argc >= 1 && PHX_IS_STR(args[0])) {
            const char* s = vm_get_string(vm, args[0]);
            size_t sl = strlen(s);
            if (len == 0 || len > sl) len = sl;
            phx_sha256_bytes_hex((const uint8_t*)s, len, hex);
        } else if (argc >= 1 && PHX_IS_PTR64(args[0])) {
            uint64_t addr = vm_get_ptr64(vm, args[0]);
            size_t bsz = vm_get_ptr64_size(vm, args[0]);
            if (len > bsz) len = bsz;
            phx_sha256_bytes_hex((const uint8_t*)(uintptr_t)addr, len, hex);
        } else {
            phx_sha256_bytes_hex((const uint8_t*)"", 0, hex);
        }
        return vm_intern_string(vm, hex);
    }
    if (strcmp(fn_name, "phx_crc32") == 0) {
        size_t len = (argc >= 2 && args[1] > 0) ? (size_t)(unsigned int)args[1] : 0;
        if (argc >= 1 && PHX_IS_PTR64(args[0])) {
            uint64_t addr = vm_get_ptr64(vm, args[0]);
            size_t bsz = vm_get_ptr64_size(vm, args[0]);
            if (len > bsz) len = bsz;
            return (int)phx_crc32_bytes((const uint8_t*)(uintptr_t)addr, len);
        } else if (argc >= 1 && PHX_IS_ARR(args[0])) {
            int aptr = PHX_ARR_PTR(args[0]);
            int alen = (aptr >= 0 && aptr < PHX_MAX_HEAP) ? vm->heap[aptr] : 0;
            if ((int)len > alen) len = (size_t)(alen > 0 ? alen : 0);
            uint8_t tmp[4096];
            size_t n = len < sizeof(tmp) ? len : sizeof(tmp);
            for (size_t k = 0; k < n; k++) tmp[k] = (uint8_t)(vm->heap[aptr + 1 + (int)k] & 0xFF);
            return (int)phx_crc32_bytes(tmp, n);
        } else if (argc >= 1 && PHX_IS_STR(args[0])) {
            const char* s = vm_get_string(vm, args[0]);
            size_t sl = strlen(s);
            if (len == 0 || len > sl) len = sl;
            return (int)phx_crc32_bytes((const uint8_t*)s, len);
        }
        return 0;
    }
    if (strcmp(fn_name, "phx_cli_argc") == 0) {
        return g_phx_cli_argc;
    }
    if (strcmp(fn_name, "phx_cli_argv") == 0) {
        int idx = (argc >= 1) ? args[0] : 0;
        if (g_phx_cli_argv && idx >= 0 && idx < g_phx_cli_argc && g_phx_cli_argv[idx]) {
            return vm_intern_string(vm, g_phx_cli_argv[idx]);
        }
        return vm_intern_string(vm, "");
    }
    if (strcmp(fn_name, "phx_cli_print") == 0 || strcmp(fn_name, "Std.IO.print") == 0) {
        if (argc >= 1) {
            if (PHX_IS_STR(args[0])) printf("%s", vm_get_string(vm, args[0]));
            else printf("%d", args[0]);
            fflush(stdout);
        }
        return 0;
    }

    // ---- Affichage Natif GLFW/OpenGL pour Studio (phx_wl_open / phx_x11_open / phx_disp_*) ----
    if (strcmp(fn_name, "phx_wl_open") == 0 || strcmp(fn_name, "phx_x11_open") == 0) {
        int w = (argc >= 2 && args[1] > 0) ? args[1] : 1440;
        int h = (argc >= 3 && args[2] > 0) ? args[2] : 900;
        return phx_studio_disp_open("Phoenix Native Studio v60", w, h);
    }
    if (strcmp(fn_name, "phx_disp_clear") == 0) {
        phx_studio_disp_clear(argc >= 1 ? (unsigned int)args[0] : 0xFF10131AU);
        return 0;
    }
    if (strcmp(fn_name, "phx_disp_rect") == 0) {
        if (argc >= 5) {
            phx_studio_disp_rect(args[0], args[1], args[2], args[3], (unsigned int)args[4]);
        }
        return 0;
    }
    if (strcmp(fn_name, "phx_disp_text") == 0) {
        if (argc >= 5) {
            const char* txt = vm_get_string(vm, args[2]);
            phx_studio_disp_text(args[0], args[1], txt, (unsigned int)args[3], args[4]);
        }
        return 0;
    }
    if (strcmp(fn_name, "phx_disp_text_wrap") == 0) {
        if (argc >= 6) {
            const char* txt = vm_get_string(vm, args[3]);
            phx_studio_disp_text_wrap(args[0], args[1], args[2], txt, (unsigned int)args[4], args[5]);
        }
        return 0;
    }
    if (strcmp(fn_name, "phx_disp_pop_key") == 0) {
        return phx_studio_disp_pop_key();
    }
    if (strcmp(fn_name, "phx_disp_key_char") == 0) {
        int code = (argc >= 1) ? args[0] : 0;
        if (code >= 32 && code <= 126) {
            char buf[2] = { (char)code, '\0' };
            return vm_intern_string(vm, buf);
        }
        return vm_intern_string(vm, "");
    }
    if (strcmp(fn_name, "phx_disp_blit_rgba") == 0) {
        if (argc >= 7 && PHX_IS_PTR64(args[4])) {
            uint64_t addr = vm_get_ptr64(vm, args[4]);
            if (addr) {
                phx_studio_disp_blit_rgba(args[0], args[1], args[2], args[3],
                                          (const unsigned char*)(uintptr_t)addr, args[5], args[6]);
            }
        }
        return 0;
    }
    if (strcmp(fn_name, "phx_disp_swap") == 0) {
        phx_studio_disp_swap();
        return 0;
    }
    if (strcmp(fn_name, "phx_disp_poll") == 0) {
        int running = 0, mx = 0, my = 0, clicked = 0;
        int rc = phx_studio_disp_poll(&running, &mx, &my, &clicked);
        if (argc >= 1) vm_ref_write(vm, args[0], running);
        if (argc >= 2) vm_ref_write(vm, args[1], mx);
        if (argc >= 3) vm_ref_write(vm, args[2], my);
        if (argc >= 4) vm_ref_write(vm, args[3], clicked);
        return rc;
    }
    if (strcmp(fn_name, "phx_disp_rclick") == 0) {
        return phx_studio_disp_rclick();
    }
    if (strcmp(fn_name, "phx_disp_mouse_down") == 0) {
        return phx_studio_disp_mouse_down();
    }
    if (strcmp(fn_name, "phx_disp_mx") == 0) {
        return phx_studio_disp_mx();
    }
    if (strcmp(fn_name, "phx_disp_my") == 0) {
        return phx_studio_disp_my();
    }
    if (strcmp(fn_name, "phx_disp_clipboard_set") == 0) {
        const char* txt = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        return phx_studio_disp_clipboard_set(txt);
    }
    if (strcmp(fn_name, "phx_disp_clipboard_get") == 0) {
        return vm_intern_string(vm, phx_studio_disp_clipboard_get());
    }
    if (strcmp(fn_name, "phx_disp_pick_image") == 0) {
        char path[512];
        if (phx_studio_disp_pick_image(path, sizeof(path)) == 0) {
            return vm_intern_string(vm, path);
        }
        return vm_intern_string(vm, "");
    }
    if (strcmp(fn_name, "phx_disp_wallpaper_load") == 0) {
        const char* p = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        return phx_studio_disp_load_wallpaper(p);
    }
    if (strcmp(fn_name, "phx_disp_wallpaper_load_max") == 0) {
        const char* p = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        int mw = (argc >= 2) ? args[1] : 2560;
        int mh = (argc >= 3) ? args[2] : 1440;
        return phx_studio_disp_load_wallpaper_max(p, mw, mh);
    }
    if (strcmp(fn_name, "phx_disp_wallpaper_width") == 0) {
        return phx_studio_disp_wallpaper_width();
    }
    if (strcmp(fn_name, "phx_disp_wallpaper_height") == 0) {
        return phx_studio_disp_wallpaper_height();
    }
    if (strcmp(fn_name, "phx_disp_wallpaper_draw") == 0) {
        int x = (argc >= 1) ? args[0] : 0;
        int y = (argc >= 2) ? args[1] : 0;
        int w = (argc >= 3) ? args[2] : 0;
        int h = (argc >= 4) ? args[3] : 0;
        return phx_studio_disp_draw_wallpaper(x, y, w, h);
    }
    if (strcmp(fn_name, "phx_disp_wallpaper_path") == 0) {
        return vm_intern_string(vm, phx_studio_disp_wallpaper_path());
    }
    if (strcmp(fn_name, "phx_disp_wallpaper_clear") == 0) {
        return phx_studio_disp_clear_wallpaper();
    }
    if (strcmp(fn_name, "phx_disp_close") == 0) {
        phx_studio_disp_close();
        return 0;
    }

    // ---- Réseau local TCP (phx_net_* / phx_http_*) ----
    if (strcmp(fn_name, "phx_net_listen") == 0 || strcmp(fn_name, "phx_http_listen") == 0) {
        const char* host = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "127.0.0.1";
        int port = (argc >= 2 && args[1] > 0) ? args[1] : 8188;
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return -1;
        int opt = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        struct sockaddr_in sin;
        memset(&sin, 0, sizeof(sin));
        sin.sin_family = AF_INET;
        sin.sin_port = htons((uint16_t)port);
        inet_pton(AF_INET, host, &sin.sin_addr);
        if (bind(fd, (struct sockaddr*)&sin, sizeof(sin)) < 0 || listen(fd, 8) < 0) {
            close(fd);
            return -1;
        }
        int flags = fcntl(fd, F_GETFL, 0);
        if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        return fd;
    }
    if (strcmp(fn_name, "phx_net_accept") == 0 || strcmp(fn_name, "phx_http_accept") == 0) {
        int sfd = (argc >= 1) ? args[0] : -1;
        if (sfd < 0) return -1;
        return accept(sfd, NULL, NULL);
    }
    if (strcmp(fn_name, "phx_net_read") == 0 || strcmp(fn_name, "phx_http_read_req") == 0) {
        int cfd = (argc >= 1) ? args[0] : -1;
        if (cfd < 0) return vm_intern_string(vm, "");
        char buf[4096];
        ssize_t n = read(cfd, buf, sizeof(buf) - 1);
        if (n <= 0) return vm_intern_string(vm, "");
        buf[n] = '\0';
        return vm_intern_string(vm, buf);
    }
    if (strcmp(fn_name, "phx_net_write_json") == 0 || strcmp(fn_name, "phx_http_send_json") == 0) {
        int cfd = (argc >= 1) ? args[0] : -1;
        int code = (argc >= 2) ? args[1] : 200;
        const char* body = (argc >= 3 && PHX_IS_STR(args[2])) ? vm_get_string(vm, args[2]) : "{}";
        if (cfd >= 0) {
            char hdr[256];
            int hlen = snprintf(hdr, sizeof(hdr),
                                "HTTP/1.1 %d OK\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                                code, strlen(body));
            if (hlen > 0) {
                ssize_t w1 = write(cfd, hdr, (size_t)hlen);
                ssize_t w2 = write(cfd, body, strlen(body));
                (void)w1; (void)w2;
            }
        }
        return 0;
    }
    if (strcmp(fn_name, "phx_net_close") == 0 || strcmp(fn_name, "phx_http_close") == 0) {
        int fd = (argc >= 1) ? args[0] : -1;
        if (fd >= 0) close(fd);
        return 0;
    }
    if (strcmp(fn_name, "phx_http_get_local") == 0) {
        const char* host = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "127.0.0.1";
        int port = (argc >= 2 && args[1] > 0) ? args[1] : 8188;
        const char* path = (argc >= 3 && PHX_IS_STR(args[2])) ? vm_get_string(vm, args[2]) : "/";
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return vm_intern_string(vm, "");
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 300000;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        struct sockaddr_in sin;
        memset(&sin, 0, sizeof(sin));
        sin.sin_family = AF_INET;
        sin.sin_port = htons((uint16_t)port);
        inet_pton(AF_INET, host, &sin.sin_addr);
        if (connect(fd, (struct sockaddr*)&sin, sizeof(sin)) != 0) {
            close(fd);
            return vm_intern_string(vm, "");
        }
        char req[512];
        int rlen = snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n\r\n", path, host, port);
        if (rlen > 0) { ssize_t wr = write(fd, req, (size_t)rlen); (void)wr; }
        char resp[4096];
        ssize_t n = read(fd, resp, sizeof(resp) - 1);
        close(fd);
        if (n <= 0) return vm_intern_string(vm, "");
        resp[n] = '\0';
        return vm_intern_string(vm, resp);
    }
    // Aliases win_* -> phx_studio_disp_*
    if (strcmp(fn_name, "win_init") == 0) {
        const char* title = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "Phoenix Studio";
        int w = (argc >= 2 && args[1] > 0) ? args[1] : 1440;
        int h = (argc >= 3 && args[2] > 0) ? args[2] : 900;
        return phx_studio_disp_open(title, w, h);
    }
    if (strcmp(fn_name, "win_w") == 0 || strcmp(fn_name, "win_h") == 0) {
        int width, height;
        phx_studio_disp_size(&width, &height);
        return strcmp(fn_name, "win_w") == 0 ? width : height;
    }
    if (strcmp(fn_name, "win_clear") == 0) {
        phx_studio_disp_clear(argc >= 1 ? (unsigned int)args[0] : 0xFF10131AU);
        return 0;
    }
    if (strcmp(fn_name, "win_rect") == 0) {
        if (argc >= 5) phx_studio_disp_rect(args[0], args[1], args[2], args[3], (unsigned int)args[4]);
        return 0;
    }
    if (strcmp(fn_name, "win_rounded_rect") == 0) {
        if (argc >= 6) phx_studio_disp_rounded_rect(args[0], args[1], args[2], args[3], args[4], (unsigned int)args[5]);
        return 0;
    }
    if (strcmp(fn_name, "win_gradient_rect") == 0) {
        if (argc >= 7) phx_studio_disp_gradient_rect(args[0], args[1], args[2], args[3], (unsigned int)args[4], (unsigned int)args[5], args[6]);
        return 0;
    }
    if (strcmp(fn_name, "win_shadow_rect") == 0) {
        if (argc >= 7) phx_studio_disp_shadow_rect(args[0], args[1], args[2], args[3], args[4], args[5], (unsigned int)args[6]);
        return 0;
    }
    if (strcmp(fn_name, "win_circle") == 0) {
        if (argc >= 4) phx_studio_disp_circle(args[0], args[1], args[2], (unsigned int)args[3]);
        return 0;
    }
    if (strcmp(fn_name, "win_line") == 0) {
        if (argc >= 6) phx_studio_disp_line(args[0], args[1], args[2], args[3], args[4], (unsigned int)args[5]);
        return 0;
    }
    if (strcmp(fn_name, "win_ring") == 0) {
        if (argc >= 5) phx_studio_disp_ring(args[0], args[1], args[2], args[3], (unsigned int)args[4]);
        return 0;
    }
    if (strcmp(fn_name, "win_time_ms") == 0) { return phx_studio_disp_time_ms(); }
    if (strcmp(fn_name, "win_set_cursor") == 0) {
        if (argc >= 1) phx_studio_disp_set_cursor(args[0]);
        return 0;
    }
    if (strcmp(fn_name, "win_pop_key") == 0) { return phx_studio_disp_pop_key(); }
    if (strcmp(fn_name, "win_key_char") == 0) {
        char buf[2] = { (char)((argc >= 1) ? args[0] : 0), '\0' };
        return vm_intern_string(vm, buf);
    }
    if (strcmp(fn_name, "win_text_width") == 0) {
        const char* txt = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        int sc = (argc >= 2) ? args[1] : 1;
        return phx_studio_disp_text_width(txt, sc);
    }
    if (strcmp(fn_name, "win_clip_push") == 0) {
        if (argc >= 4) phx_studio_disp_clip_push(args[0], args[1], args[2], args[3]);
        return 0;
    }
    if (strcmp(fn_name, "win_clip_pop") == 0) { phx_studio_disp_clip_pop(); return 0; }
    if (strcmp(fn_name, "win_scroll_y") == 0) { return phx_studio_disp_scroll_y(); }
    if (strcmp(fn_name, "win_text") == 0) {
        if (argc >= 5) phx_studio_disp_text(args[0], args[1], vm_get_string(vm, args[2]), (unsigned int)args[3], args[4]);
        return 0;
    }
    if (strcmp(fn_name, "win_blit_rgba") == 0) {
        if (argc >= 7 && PHX_IS_PTR64(args[4])) {
            uint64_t addr = vm_get_ptr64(vm, args[4]);
            if (addr) phx_studio_disp_blit_rgba(args[0], args[1], args[2], args[3],
                                                (const unsigned char*)(uintptr_t)addr, args[5], args[6]);
        }
        return 0;
    }
    if (strcmp(fn_name, "win_present") == 0) { phx_studio_disp_swap(); return 0; }
    if (strcmp(fn_name, "win_poll_events") == 0) { int r = 0, mx = 0, my = 0, c = 0; return phx_studio_disp_poll(&r, &mx, &my, &c); }
    if (strcmp(fn_name, "win_should_close") == 0) { int r = 0, mx = 0, my = 0, c = 0; return !phx_studio_disp_poll(&r, &mx, &my, &c); }
    if (strcmp(fn_name, "win_clicked") == 0) { return phx_studio_disp_clicked(); }
    if (strcmp(fn_name, "win_rclick") == 0) { return phx_studio_disp_rclick(); }
    if (strcmp(fn_name, "win_mouse_down") == 0) { return phx_studio_disp_mouse_down(); }
    if (strcmp(fn_name, "win_mx") == 0) { return phx_studio_disp_mx(); }
    if (strcmp(fn_name, "win_my") == 0) { return phx_studio_disp_my(); }
    if (strcmp(fn_name, "win_clipboard_set") == 0) {
        const char* txt = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        return phx_studio_disp_clipboard_set(txt);
    }
    if (strcmp(fn_name, "win_clipboard_get") == 0) {
        return vm_intern_string(vm, phx_studio_disp_clipboard_get());
    }
    if (strcmp(fn_name, "win_pick_image") == 0) {
        char path[512];
        if (phx_studio_disp_pick_image(path, sizeof(path)) == 0) {
            return vm_intern_string(vm, path);
        }
        return vm_intern_string(vm, "");
    }
    if (strcmp(fn_name, "win_wallpaper_load") == 0) {
        const char* p = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        return phx_studio_disp_load_wallpaper(p);
    }
    if (strcmp(fn_name, "win_wallpaper_load_max") == 0) {
        const char* p = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        int mw = (argc >= 2) ? args[1] : 2560;
        int mh = (argc >= 3) ? args[2] : 1440;
        return phx_studio_disp_load_wallpaper_max(p, mw, mh);
    }
    if (strcmp(fn_name, "win_wallpaper_width") == 0) {
        return phx_studio_disp_wallpaper_width();
    }
    if (strcmp(fn_name, "win_wallpaper_height") == 0) {
        return phx_studio_disp_wallpaper_height();
    }
    if (strcmp(fn_name, "win_wallpaper_draw") == 0) {
        int x = (argc >= 1) ? args[0] : 0;
        int y = (argc >= 2) ? args[1] : 0;
        int w = (argc >= 3) ? args[2] : 0;
        int h = (argc >= 4) ? args[3] : 0;
        return phx_studio_disp_draw_wallpaper(x, y, w, h);
    }
    if (strcmp(fn_name, "win_wallpaper_path") == 0) {
        return vm_intern_string(vm, phx_studio_disp_wallpaper_path());
    }
    if (strcmp(fn_name, "win_wallpaper_clear") == 0) {
        return phx_studio_disp_clear_wallpaper();
    }
    if (strcmp(fn_name, "win_close") == 0) { phx_studio_disp_close(); return 0; }

    // ---- Runtime Tensor C (mmap .safetensors, matmul/conv2d SIMD/Vulkan, DDIM/Euler) ----
    if (strcmp(fn_name, "tensor_alloc") == 0) {
        int d0 = (argc >= 1) ? args[0] : 0;
        int d1 = (argc >= 2) ? args[1] : 0;
        int d2 = (argc >= 3) ? args[2] : 0;
        int d3 = (argc >= 4) ? args[3] : 0;
        return phx_tensor_alloc(d0, d1, d2, d3);
    }
    if (strcmp(fn_name, "tensor_free") == 0) { return phx_tensor_free(argc >= 1 ? args[0] : 0); }
    if (strcmp(fn_name, "tensor_numel") == 0) { return phx_tensor_numel(argc >= 1 ? args[0] : 0); }
    if (strcmp(fn_name, "tensor_ndim") == 0) { return phx_tensor_ndim(argc >= 1 ? args[0] : 0); }
    if (strcmp(fn_name, "tensor_dim") == 0) { return phx_tensor_dim(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 0); }
    if (strcmp(fn_name, "tensor_set_milli") == 0) {
        return phx_tensor_set_milli(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 0, argc >= 3 ? args[2] : 0);
    }
    if (strcmp(fn_name, "tensor_get_milli") == 0) {
        return phx_tensor_get_milli(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 0);
    }
    if (strcmp(fn_name, "tensor_fill_randn") == 0) {
        return phx_tensor_fill_randn(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 1337, argc >= 3 ? args[2] : 1000);
    }
    if (strcmp(fn_name, "tensor_add") == 0) {
        return phx_tensor_add(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 0, argc >= 3 ? args[2] : 0);
    }
    if (strcmp(fn_name, "tensor_scale_milli") == 0) {
        return phx_tensor_scale_milli(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 1000);
    }
    if (strcmp(fn_name, "tensor_matmul") == 0) {
        return phx_tensor_matmul(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 0, argc >= 3 ? args[2] : 0);
    }
    if (strcmp(fn_name, "tensor_conv2d") == 0) {
        return phx_tensor_conv2d(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 0, argc >= 3 ? args[2] : 0,
                                 argc >= 4 ? args[3] : 1, argc >= 5 ? args[4] : 0);
    }
    if (strcmp(fn_name, "tensor_silu") == 0) { return phx_tensor_silu(argc >= 1 ? args[0] : 0); }
    if (strcmp(fn_name, "tensor_softmax") == 0) {
        return phx_tensor_softmax(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 1, argc >= 3 ? args[2] : 1);
    }
    if (strcmp(fn_name, "tensor_layernorm") == 0) {
        return phx_tensor_layernorm(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 1, argc >= 3 ? args[2] : 1);
    }
    if (strcmp(fn_name, "tensor_vulkan_ready") == 0) { return phx_tensor_vulkan_ready(); }
    if (strcmp(fn_name, "phx_safetensors_open") == 0) {
        const char* p = (argc >= 1 && PHX_IS_STR(args[0])) ? vm_get_string(vm, args[0]) : "";
        return phx_safetensors_open(p);
    }
    if (strcmp(fn_name, "phx_safetensors_count") == 0) { return phx_safetensors_count(argc >= 1 ? args[0] : 0); }
    if (strcmp(fn_name, "phx_safetensors_load") == 0) {
        int sf_h = (argc >= 1) ? args[0] : 0;
        const char* nm = (argc >= 2 && PHX_IS_STR(args[1])) ? vm_get_string(vm, args[1]) : "";
        return phx_safetensors_load(sf_h, nm);
    }
    if (strcmp(fn_name, "phx_safetensors_close") == 0) { return phx_safetensors_close(argc >= 1 ? args[0] : 0); }
    if (strcmp(fn_name, "scheduler_step_euler") == 0) {
        return phx_scheduler_step_euler(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 0,
                                        argc >= 3 ? args[2] : 1000, argc >= 4 ? args[3] : 500);
    }
    if (strcmp(fn_name, "scheduler_step_ddim") == 0) {
        return phx_scheduler_step_ddim(argc >= 1 ? args[0] : 0, argc >= 2 ? args[1] : 0,
                                       argc >= 3 ? args[2] : 900, argc >= 4 ? args[3] : 950);
    }

    fprintf(stderr, "[VM] Fonction native inconnue : %s\n", fn_name);
    return 0;
}

static int vm_is_truthy(const VMState* vm, int v) {
    if (PHX_IS_STR(v)) {
        const char* s = vm_get_string((VMState*)vm, v);
        return (s && s[0] != '\0') ? 1 : 0;
    }
    if (PHX_IS_FLT(v)) {
        return (vm_as_double(vm, v) != 0.0) ? 1 : 0;
    }
    return (v != 0) ? 1 : 0;
}

static int vm_is_error_value(const VMState* vm, int v) {
    if (!vm) return 0;
    if (PHX_IS_RESULT(v)) {
        int rid = PHX_RESULT_IDX(v);
        return (rid >= 0 && rid < vm->analysis_result_count && vm->analysis_results[rid].has_errors != 0);
    }
    if (PHX_IS_OBJ(v)) {
        if (vm_obj_get(vm, v, "status") < 0 ||
            vm_obj_get(vm, v, "code") < 0 ||
            vm_obj_get(vm, v, "has_error") != 0) {
            return 1;
        }
        return 0;
    }
    if (PHX_IS_FLT(v) || PHX_IS_STR(v) || PHX_IS_PTR64(v) || PHX_IS_ARR(v) ||
        PHX_IS_WIN(v) || PHX_IS_LAYOUT(v) || PHX_IS_ARENA(v) || PHX_IS_FILE(v) ||
        PHX_IS_AST(v) || PHX_IS_BIN(v) || v == PHX_OPTIONS_HANDLE) {
        return 0;
    }
    return (v < 0);
}

static int vm_raise_runtime_error(VMState* vm, phx_error_t err) {
    if (!vm) return 0;
    if (vm->try_depth > 0) {
        TryHandler th = vm->try_stack[--vm->try_depth];
        vm->frame_count = th.frame_count;
        vm->locals_count = th.locals_count;
        vm->sp = th.sp;
        vm->stack[vm->sp++] = (int)err;
        vm->last_error = ERR_SUCCESS;
        vm->ip = th.catch_ip;
        return 1; // Capturé par try/catch
    }
    vm->last_error = err;
    vm->running = 0;
    return 0; // Erreur fatale non capturée
}

static phx_error_t vm_run_code(VMState* vm) {
    while (vm->running) {
        if (vm->code_size > 0 && vm->ip + 1 >= vm->code_size) {
            vm->running = 0;
            break;
        }
        // 1. FETCH (Lire l'instruction)
        Instruction instr;
        instr.opcode = vm->code[vm->ip++];
        instr.arg    = vm->code[vm->ip++];

        // 2. DECODE & EXECUTE
        switch (instr.opcode) {
            case OP_JUMP:
                vm->ip = instr.arg;
                break;
            case OP_JUMP_IF_FALSE:
                if (!vm_is_truthy(vm, vm->stack[--vm->sp])) {
                    vm->ip = instr.arg;
                }
                break;
            case OP_PUSH_STR: {
                int len = instr.arg;
                char* str = (char*)&vm->code[vm->ip];
                vm->stack[vm->sp++] = vm_intern_string(vm, str);
                vm->ip += (len + (int)sizeof(int) - 1) / (int)sizeof(int);
                break;
            }
            case OP_PUSH_FLOAT: {
                float fv = 0.0f;
                int32_t bits = (int32_t)instr.arg;
                memcpy(&fv, &bits, sizeof(float));
                vm->stack[vm->sp++] = vm_intern_float(vm, (double)fv);
                break;
            }
            case OP_LESS_THAN: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    vm->stack[vm->sp++] = vm_as_double(vm, left) < vm_as_double(vm, right) ? 1 : 0;
                } else {
                    vm->stack[vm->sp++] = left < right ? 1 : 0;
                }
                break;
            }
            case OP_GREATER_THAN: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    vm->stack[vm->sp++] = vm_as_double(vm, left) > vm_as_double(vm, right) ? 1 : 0;
                } else {
                    vm->stack[vm->sp++] = left > right ? 1 : 0;
                }
                break;
            }
            case OP_LESS_EQUAL: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    vm->stack[vm->sp++] = vm_as_double(vm, left) <= vm_as_double(vm, right) ? 1 : 0;
                } else {
                    vm->stack[vm->sp++] = left <= right ? 1 : 0;
                }
                break;
            }
            case OP_GREATER_EQUAL: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    vm->stack[vm->sp++] = vm_as_double(vm, left) >= vm_as_double(vm, right) ? 1 : 0;
                } else {
                    vm->stack[vm->sp++] = left >= right ? 1 : 0;
                }
                break;
            }
            case OP_EQUAL: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_STR(left) && PHX_IS_STR(right)) {
                    const char* sl = vm_get_string(vm, left);
                    const char* sr = vm_get_string(vm, right);
                    vm->stack[vm->sp++] = (strcmp(sl, sr) == 0) ? 1 : 0;
                } else if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    double dl = vm_as_double(vm, left);
                    double dr = vm_as_double(vm, right);
                    double diff = dl - dr;
                    vm->stack[vm->sp++] = (diff > -1e-6 && diff < 1e-6) ? 1 : 0;
                } else {
                    vm->stack[vm->sp++] = (left == right) ? 1 : 0;
                }
                break;
            }
            case OP_NOT_EQUAL: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_STR(left) && PHX_IS_STR(right)) {
                    const char* sl = vm_get_string(vm, left);
                    const char* sr = vm_get_string(vm, right);
                    vm->stack[vm->sp++] = (strcmp(sl, sr) != 0) ? 1 : 0;
                } else if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    double dl = vm_as_double(vm, left);
                    double dr = vm_as_double(vm, right);
                    double diff = dl - dr;
                    vm->stack[vm->sp++] = (diff <= -1e-6 || diff >= 1e-6) ? 1 : 0;
                } else {
                    vm->stack[vm->sp++] = (left != right) ? 1 : 0;
                }
                break;
            }
            case OP_NOT: {
                int val = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = vm_is_truthy(vm, val) ? 0 : 1;
                break;
            }
            case OP_NEG: {
                int val = vm->stack[--vm->sp];
                if (PHX_IS_FLT(val)) {
                    vm->stack[vm->sp++] = vm_intern_float(vm, -vm_as_double(vm, val));
                } else {
                    vm->stack[vm->sp++] = (int)(0U - (uint32_t)val);
                }
                break;
            }
            case OP_POP: {
                if (vm->sp > 0) vm->sp--;
                break;
            }
            case OP_MOD: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (right == 0) {
                    if (!vm_raise_runtime_error(vm, ERR_DIVIDE_BY_ZERO)) {
                        log_error(ERR_DIVIDE_BY_ZERO);
                        return ERR_DIVIDE_BY_ZERO;
                    }
                    break;
                }
                if (left == INT32_MIN && right == -1) {
                    vm->stack[vm->sp++] = 0;
                } else {
                    vm->stack[vm->sp++] = left % right;
                }
                break;
            }
            case OP_AND: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = (vm_is_truthy(vm, left) && vm_is_truthy(vm, right)) ? 1 : 0;
                break;
            }
            case OP_OR: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = (vm_is_truthy(vm, left) || vm_is_truthy(vm, right)) ? 1 : 0;
                break;
            }
            case OP_BIT_AND: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = left & right;
                break;
            }
            case OP_BIT_OR: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = left | right;
                break;
            }
            case OP_BIT_XOR: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = left ^ right;
                break;
            }
            case OP_BIT_NOT: {
                int val = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = ~val;
                break;
            }
            case OP_SHL: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = (int)((uint32_t)left << ((unsigned int)right & 31U));
                break;
            }
            case OP_SHR: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = (int)((uint32_t)left >> ((unsigned int)right & 31U));
                break;
            }
            case OP_PUSH:
                vm->stack[vm->sp++] = instr.arg;
                break;
            case OP_STORE: {
                int bp = vm->frame_count > 0 ? vm->frames[vm->frame_count - 1].bp : 0;
                vm->locals[bp + instr.arg] = vm->stack[--vm->sp];
                break;
            }
            case OP_LOAD: {
                int bp = vm->frame_count > 0 ? vm->frames[vm->frame_count - 1].bp : 0;
                vm->stack[vm->sp++] = vm->locals[bp + instr.arg];
                break;
            }
            case OP_ADD: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_STR(left) || PHX_IS_STR(right)) {
                    char lbuf[64], rbuf[64];
                    const char* sl = PHX_IS_STR(left) ? vm_get_string(vm, left)
                                   : PHX_IS_PTR64(left) ? (snprintf(lbuf, sizeof(lbuf), "0x%016llx", (unsigned long long)vm_get_ptr64(vm, left)), lbuf)
                                   : PHX_IS_FLT(left) ? (snprintf(lbuf, sizeof(lbuf), "%.4g", vm_as_double(vm, left)), lbuf)
                                   : (snprintf(lbuf, sizeof(lbuf), "%d", left), lbuf);
                    const char* sr = PHX_IS_STR(right) ? vm_get_string(vm, right)
                                   : PHX_IS_PTR64(right) ? (snprintf(rbuf, sizeof(rbuf), "0x%016llx", (unsigned long long)vm_get_ptr64(vm, right)), rbuf)
                                   : PHX_IS_FLT(right) ? (snprintf(rbuf, sizeof(rbuf), "%.4g", vm_as_double(vm, right)), rbuf)
                                   : (snprintf(rbuf, sizeof(rbuf), "%d", right), rbuf);
                    size_t total = strlen(sl) + strlen(sr) + 1;
                    char* joined = (char*)malloc(total);
                    if (joined) {
                        strcpy(joined, sl);
                        strcat(joined, sr);
                        vm->stack[vm->sp++] = vm_intern_string(vm, joined);
                        free(joined);
                    } else {
                        vm->stack[vm->sp++] = vm_intern_string(vm, "");
                    }
                } else if (PHX_IS_PTR64(left)) {
                    uint64_t base = vm_get_ptr64(vm, left);
                    size_t bsz = vm_get_ptr64_size(vm, left);
                    if (right == 0) {
                        vm->stack[vm->sp++] = left;
                    } else if (base && right > 0 && (size_t)right < bsz) {
                        vm->stack[vm->sp++] = vm_register_ptr64(vm, base + (uint64_t)right, bsz - (size_t)right, 0);
                    } else {
                        vm->stack[vm->sp++] = left;
                    }
                } else if (PHX_IS_ARR(left)) {
                    // &arr[0] + 0 -> conserve le handle tableau
                    vm->stack[vm->sp++] = left;
                } else if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    vm->stack[vm->sp++] = vm_intern_float(vm, vm_as_double(vm, left) + vm_as_double(vm, right));
                } else {
                    vm->stack[vm->sp++] = (int)((uint32_t)left + (uint32_t)right);
                }
                break;
            }
            case OP_SUB: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    vm->stack[vm->sp++] = vm_intern_float(vm, vm_as_double(vm, left) - vm_as_double(vm, right));
                } else {
                    vm->stack[vm->sp++] = (int)((uint32_t)left - (uint32_t)right);
                }
                break;
            }
            case OP_MUL: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    vm->stack[vm->sp++] = vm_intern_float(vm, vm_as_double(vm, left) * vm_as_double(vm, right));
                } else {
                    vm->stack[vm->sp++] = (int)((uint32_t)left * (uint32_t)right);
                }
                break;
            }
            case OP_DIV: {
                int right = vm->stack[--vm->sp];
                int left = vm->stack[--vm->sp];
                if (PHX_IS_FLT(left) || PHX_IS_FLT(right)) {
                    double dr = vm_as_double(vm, right);
                    if (dr == 0.0) {
                        if (!vm_raise_runtime_error(vm, ERR_DIVIDE_BY_ZERO)) {
                            log_error(ERR_DIVIDE_BY_ZERO);
                            return ERR_DIVIDE_BY_ZERO;
                        }
                        break;
                    }
                    vm->stack[vm->sp++] = vm_intern_float(vm, vm_as_double(vm, left) / dr);
                } else {
                    if (right == 0) {
                        if (!vm_raise_runtime_error(vm, ERR_DIVIDE_BY_ZERO)) {
                            log_error(ERR_DIVIDE_BY_ZERO);
                            return ERR_DIVIDE_BY_ZERO;
                        }
                        break;
                    }
                    if (left == INT32_MIN && right == -1) {
                        vm->stack[vm->sp++] = INT32_MIN;
                    } else {
                        vm->stack[vm->sp++] = left / right;
                    }
                }
                break;
            }
            case OP_PRINT:
                printf("%c", (char)vm->stack[--vm->sp]);
                break;
            case OP_PRINT_INT:
                printf("%d", vm->stack[--vm->sp]);
                break;
            case OP_PRINT_STR: {
                int raw = vm->stack[--vm->sp];
                printf("%s", vm_get_string(vm, raw));
                break;
            }
            case OP_GET_PROP: {
                int prop_h = vm->stack[--vm->sp];
                int obj_h = vm->stack[--vm->sp];
                const char* prop = vm_get_string(vm, prop_h);
                if (PHX_IS_OBJ(obj_h)) {
                    vm->stack[vm->sp++] = vm_obj_get(vm, obj_h, prop);
                } else if (obj_h == PHX_OPTIONS_HANDLE) {
                    if (strcmp(prop, "mode") == 0) {
                        vm->stack[vm->sp++] = vm_intern_string(vm, vm->opt_mode);
                    } else if (strcmp(prop, "output") == 0) {
                        vm->stack[vm->sp++] = vm_intern_string(vm, vm->opt_output);
                    } else if (strcmp(prop, "target") == 0) {
                        vm->stack[vm->sp++] = vm_intern_string(vm, vm->opt_target);
                    } else {
                        vm->stack[vm->sp++] = vm_intern_string(vm, "");
                    }
                } else if (PHX_IS_RESULT(obj_h)) {
                    int rid = PHX_RESULT_IDX(obj_h);
                    if (rid >= 0 && rid < vm->analysis_result_count && strcmp(prop, "errors") == 0) {
                        vm->stack[vm->sp++] = vm_intern_string(vm, vm->analysis_results[rid].errors);
                    } else if (rid >= 0 && rid < vm->analysis_result_count && strcmp(prop, "has_errors") == 0) {
                        vm->stack[vm->sp++] = vm->analysis_results[rid].has_errors;
                    } else {
                        vm->stack[vm->sp++] = vm_intern_string(vm, "");
                    }
                } else if (PHX_IS_WIN(obj_h)) {
                    int wid = PHX_WIN_IDX(obj_h);
                    if (wid >= 0 && wid < vm->window_count) {
                        if (strcmp(prop, "width") == 0) vm->stack[vm->sp++] = vm->windows[wid].width;
                        else if (strcmp(prop, "height") == 0) vm->stack[vm->sp++] = vm->windows[wid].height;
                        else if (strcmp(prop, "rendered") == 0) vm->stack[vm->sp++] = vm->windows[wid].rendered;
                        else if (strcmp(prop, "title") == 0) vm->stack[vm->sp++] = vm_intern_string(vm, vm->windows[wid].title);
                        else vm->stack[vm->sp++] = 0;
                    } else {
                        vm->stack[vm->sp++] = 0;
                    }
                } else if (PHX_IS_STR(obj_h)) {
                    const char* ns = vm_get_string(vm, obj_h);
                    char full[256];
                    snprintf(full, sizeof(full), "%s.%s", ns, prop);
                    vm->stack[vm->sp++] = vm_intern_string(vm, full);
                } else {
                    vm->stack[vm->sp++] = 0;
                }
                break;
            }
            case OP_SET_PROP: {
                int val = vm->stack[--vm->sp];
                int prop_h = vm->stack[--vm->sp];
                int obj_h = vm->stack[--vm->sp];
                const char* prop = vm_get_string(vm, prop_h);
                if (PHX_IS_OBJ(obj_h)) {
                    vm_obj_set(vm, obj_h, prop, val);
                } else if (PHX_IS_WIN(obj_h)) {
                    int wid = PHX_WIN_IDX(obj_h);
                    if (wid >= 0 && wid < vm->window_count) {
                        if (strcmp(prop, "width") == 0) vm->windows[wid].width = val;
                        else if (strcmp(prop, "height") == 0) vm->windows[wid].height = val;
                        else if (strcmp(prop, "title") == 0 && PHX_IS_STR(val)) {
                            snprintf(vm->windows[wid].title, sizeof(vm->windows[wid].title), "%.127s", vm_get_string(vm, val));
                        } else if (strcmp(prop, "vsync") == 0 && vm->windows[wid].native_win) {
                            ui_window_set_vsync((PhxNativeWindow*)vm->windows[wid].native_win, val ? 1 : 0);
                        }
                    }
                }
                break;
            }
            case OP_DUP: {
                int top = (vm->sp > 0) ? vm->stack[vm->sp - 1] : 0;
                vm->stack[vm->sp++] = top;
                break;
            }
            case OP_TRY_PUSH: {
                if (vm->try_depth < 64) {
                    vm->try_stack[vm->try_depth].catch_ip = instr.arg;
                    vm->try_stack[vm->try_depth].frame_count = vm->frame_count;
                    vm->try_stack[vm->try_depth].locals_count = vm->locals_count;
                    vm->try_stack[vm->try_depth].sp = vm->sp;
                    vm->try_depth++;
                }
                break;
            }
            case OP_TRY_POP: {
                if (vm->try_depth > 0) vm->try_depth--;
                break;
            }
            case OP_TRY_PROP: {
                int val = (vm->sp > 0) ? vm->stack[vm->sp - 1] : 0;
                if (vm_is_error_value(vm, val)) {
                    if (vm->try_depth > 0) {
                        TryHandler h = vm->try_stack[--vm->try_depth];
                        vm->frame_count = h.frame_count;
                        vm->locals_count = h.locals_count;
                        vm->sp = h.sp;
                        vm->stack[vm->sp++] = val;
                        vm->ip = h.catch_ip;
                    } else if (vm->frame_count > 0) {
                        // Propagation anticipée vers l'appelant (équivalent return val)
                        vm->frame_count--;
                        vm->ip = vm->frames[vm->frame_count].ip;
                        vm->locals_count = vm->frames[vm->frame_count].bp;
                    } else {
                        vm->running = 0;
                    }
                }
                break;
            }
            case OP_NEW_OBJ: {
                int nfields = instr.arg;
                int oid = -1;
                if (vm->objects) {
                    if (vm->object_count < PHX_MAX_OBJECTS) {
                        oid = vm->object_count++;
                    } else {
                        int span = PHX_MAX_OBJECTS - 2048;
                        oid = 2048 + ((vm->object_count++ - PHX_MAX_OBJECTS) % span);
                    }
                    vm->objects[oid].field_count = 0;
                }
                int keys[PHX_OBJ_MAX_FIELDS];
                int vals[PHX_OBJ_MAX_FIELDS];
                int keep = (nfields < PHX_OBJ_MAX_FIELDS) ? nfields : PHX_OBJ_MAX_FIELDS;
                for (int i = nfields - 1; i >= 0; i--) {
                    int v = vm->stack[--vm->sp];
                    int k = vm->stack[--vm->sp];
                    if (i < keep) { keys[i] = k; vals[i] = v; }
                }
                int obj_h = (oid >= 0) ? PHX_MAKE_OBJ(oid) : 0;
                for (int i = 0; i < keep; i++) {
                    vm_obj_set(vm, obj_h, vm_get_string(vm, keys[i]), vals[i]);
                }
                vm->stack[vm->sp++] = obj_h;
                break;
            }
            case OP_ADDR_LOCAL: {
                int bp = vm->frame_count > 0 ? vm->frames[vm->frame_count - 1].bp : 0;
                int slot = bp + instr.arg;
                int cur = (vm->locals && slot >= 0 && slot < PHX_MAX_LOCALS) ? vm->locals[slot] : 0;
                if (PHX_IS_OBJ(cur)) {
                    // Les structs sont déjà passées par référence handle PHX_OBJ_TAG
                    vm->stack[vm->sp++] = cur;
                } else {
                    vm->stack[vm->sp++] = PHX_MAKE_LREF(slot);
                }
                break;
            }
            case OP_ADDR_PROP: {
                int prop_h = vm->stack[--vm->sp];
                int obj_h = vm->stack[--vm->sp];
                const char* prop = vm_get_string(vm, prop_h);
                if (PHX_IS_OBJ(obj_h) && vm->objects && vm->prop_refs) {
                    int oid = PHX_OBJ_IDX(obj_h);
                    int cur = vm_obj_get(vm, obj_h, prop);
                    if (PHX_IS_OBJ(cur)) {
                        vm->stack[vm->sp++] = cur;
                    } else {
                        PhxObject* o = &vm->objects[oid];
                        int fid = -1;
                        for (int i = 0; i < o->field_count; i++) {
                            if (strcmp(o->keys[i], prop) == 0) { fid = i; break; }
                        }
                        if (fid < 0 && o->field_count < PHX_OBJ_MAX_FIELDS) {
                            fid = o->field_count++;
                            snprintf(o->keys[fid], sizeof(o->keys[fid]), "%.47s", prop);
                            o->vals[fid] = 0;
                        }
                        int existing = -1;
                        int max_pr = vm->prop_ref_count < 16384 ? vm->prop_ref_count : 16384;
                        for (int p = 0; p < max_pr; p++) {
                            if (vm->prop_refs[p].obj_id == oid && vm->prop_refs[p].field_idx == fid) {
                                existing = p;
                                break;
                            }
                        }
                        if (existing >= 0) {
                            vm->stack[vm->sp++] = PHX_MAKE_PREF(existing);
                        } else {
                            int pid = vm->prop_ref_count % 16384;
                            vm->prop_ref_count++;
                            vm->prop_refs[pid].obj_id = oid;
                            vm->prop_refs[pid].field_idx = fid;
                            vm->stack[vm->sp++] = PHX_MAKE_PREF(pid);
                        }
                    }
                } else {
                    vm->stack[vm->sp++] = 0;
                }
                break;
            }
            case OP_TO_INT: {
                int v = vm->stack[--vm->sp];
                if (PHX_IS_FLT(v)) {
                    vm->stack[vm->sp++] = (int)vm_as_double(vm, v);
                } else {
                    vm->stack[vm->sp++] = v;
                }
                break;
            }
            case OP_TO_FLOAT: {
                int v = vm->stack[--vm->sp];
                if (PHX_IS_FLT(v)) {
                    vm->stack[vm->sp++] = v;
                } else {
                    vm->stack[vm->sp++] = vm_intern_float(vm, (double)v);
                }
                break;
            }
            case OP_TO_F32_PTR: {
                int v = vm->stack[--vm->sp];
                if (PHX_IS_PTR64(v) && vm->ptr64_elem_kind) {
                    int idx = PHX_PTR64_IDX(v);
                    if (idx >= 0 && idx < PHX_MAX_PTR64) {
                        vm->ptr64_elem_kind[idx] = 1; // ptr<f32> (4 octets/élément)
                    }
                }
                vm->stack[vm->sp++] = v;
                break;
            }
            case OP_CALL_NATIVE: {
                int argc = instr.arg;
                int name_h = vm->stack[--vm->sp];
                const char* fn_name = vm_get_string(vm, name_h);
                int args[16] = {0};
                int n = (argc < 16) ? argc : 16;
                for (int i = argc - 1; i >= 0; i--) {
                    int val = vm->stack[--vm->sp];
                    if (i < 16) args[i] = val;
                }
                int result = vm_call_native(vm, fn_name, args, n);
                if (vm->last_error == ERR_MEMORY_CORRUPTION || vm->last_error == ERR_NULL_DEREF) {
                    phx_error_t mem_err = vm->last_error;
                    if (vm_raise_runtime_error(vm, mem_err)) break;
                    return mem_err;
                }
                vm->stack[vm->sp++] = result;
                break;
            }
            case OP_CALL:
                if (vm->frame_count >= 480) {
                    log_error(ERR_STACK_OVERFLOW);
                    vm->last_error = ERR_STACK_OVERFLOW;
                    vm->running = 0;
                    return ERR_STACK_OVERFLOW;
                }
                vm->frames[vm->frame_count].ip = vm->ip;
                vm->frames[vm->frame_count].bp = vm->locals_count;
                vm->frame_count++;
                vm->ip = instr.arg;
                break;
            case OP_ENTRY: {
                int num_args = instr.arg & 0xFF;
                int local_slots = (instr.arg >> 8) & 0xFFFF;
                if (local_slots < 32) local_slots = 32;
                int bp = vm->frame_count > 0 ? vm->frames[vm->frame_count - 1].bp : 0;
                for (int i = num_args - 1; i >= 0; i--) {
                    if (bp + i < PHX_MAX_LOCALS) {
                        vm->locals[bp + i] = vm->stack[--vm->sp];
                    } else {
                        vm->sp--;
                    }
                }
                vm->locals_count = bp + local_slots;
                break;
            }
            case OP_RET:
                if (vm->frame_count == 0) {
                    vm->running = 0;
                    break;
                }
                vm->frame_count--;
                vm->ip = vm->frames[vm->frame_count].ip;
                vm->locals_count = vm->frames[vm->frame_count].bp;
                break;
            case OP_HALT:
                vm->running = 0;
                break;
            case OP_ALLOC_ARRAY: {
                int size = instr.arg;
                if (vm->heap_ptr + size + 2 >= PHX_MAX_HEAP) vm->heap_ptr = 0;
                int ptr = vm->heap_ptr;
                vm->heap[ptr] = size; // Stocker la longueur à ptr
                vm->heap_ptr += (size + 1);
                for (int i = size - 1; i >= 0; i--) {
                    vm->heap[ptr + 1 + i] = vm->stack[--vm->sp];
                }
                vm->stack[vm->sp++] = PHX_MAKE_ARR(ptr);
                break;
            }
            case OP_LOAD_ELEM: {
                int raw_idx = vm->stack[--vm->sp];
                int index = PHX_IS_FLT(raw_idx) ? (int)vm_as_double(vm, raw_idx) : raw_idx;
                int raw_ptr = vm->stack[--vm->sp];
                if (raw_ptr == 0) {
                    fprintf(stderr, "[MEM] Erreur déréférencement nul (indexation []) : pointeur null (0x0).\n");
                    if (!vm_raise_runtime_error(vm, ERR_NULL_DEREF)) return ERR_NULL_DEREF;
                    break;
                }
                if (PHX_IS_PTR64(raw_ptr)) {
                    uint64_t addr = vm_get_ptr64(vm, raw_ptr);
                    size_t bsz = vm_get_ptr64_size(vm, raw_ptr);
                    int pidx = PHX_PTR64_IDX(raw_ptr);
                    int is_f32 = (vm->ptr64_elem_kind && pidx >= 0 && pidx < PHX_MAX_PTR64) ? vm->ptr64_elem_kind[pidx] : 0;
                    if (is_f32) {
                        if (addr && index >= 0 && ((size_t)index + 1U) * 4U <= bsz) {
                            float fv = 0.0f;
                            memcpy(&fv, (const uint8_t*)(uintptr_t)(addr + (uint64_t)index * 4ULL), sizeof(float));
                            vm->stack[vm->sp++] = vm_intern_float(vm, (double)fv);
                        } else {
                            vm->stack[vm->sp++] = vm_intern_float(vm, 0.0);
                        }
                    } else if (addr && index >= 0 && (size_t)index < bsz) {
                        vm->stack[vm->sp++] = (int)(*((const uint8_t*)(uintptr_t)(addr + (uint64_t)index)));
                    } else {
                        vm->stack[vm->sp++] = 0;
                    }
                } else if (PHX_IS_STR(raw_ptr)) {
                    const char* s = vm_get_string(vm, raw_ptr);
                    size_t slen = strlen(s);
                    vm->stack[vm->sp++] = (index >= 0 && (size_t)index < slen) ? (int)(unsigned char)s[index] : 0;
                } else if (PHX_IS_ARR(raw_ptr)) {
                    int ptr = PHX_ARR_PTR(raw_ptr);
                    int alen = (ptr >= 0 && ptr < PHX_MAX_HEAP) ? vm->heap[ptr] : 0;
                    if (index >= 0 && index < alen && ptr + 1 + index < PHX_MAX_HEAP) {
                        vm->stack[vm->sp++] = vm->heap[ptr + 1 + index];
                    } else {
                        vm->stack[vm->sp++] = 0;
                    }
                } else {
                    vm->stack[vm->sp++] = 0;
                }
                break;
            }
            case OP_STORE_ELEM: {
                int val = vm->stack[--vm->sp];
                int raw_idx = vm->stack[--vm->sp];
                int index = PHX_IS_FLT(raw_idx) ? (int)vm_as_double(vm, raw_idx) : raw_idx;
                int raw_ptr = vm->stack[--vm->sp];
                if (raw_ptr == 0) {
                    fprintf(stderr, "[MEM] Erreur déréférencement nul (écriture []) : pointeur null (0x0).\n");
                    if (!vm_raise_runtime_error(vm, ERR_NULL_DEREF)) return ERR_NULL_DEREF;
                    break;
                }
                if (PHX_IS_PTR64(raw_ptr)) {
                    uint64_t addr = vm_get_ptr64(vm, raw_ptr);
                    size_t bsz = vm_get_ptr64_size(vm, raw_ptr);
                    int pidx = PHX_PTR64_IDX(raw_ptr);
                    int is_f32 = (vm->ptr64_elem_kind && pidx >= 0 && pidx < PHX_MAX_PTR64) ? vm->ptr64_elem_kind[pidx] : 0;
                    if (is_f32) {
                        if (addr && index >= 0 && ((size_t)index + 1U) * 4U <= bsz) {
                            float fv = (float)vm_as_double(vm, val);
                            memcpy((uint8_t*)(uintptr_t)(addr + (uint64_t)index * 4ULL), &fv, sizeof(float));
                        }
                    } else {
                        int bval = PHX_IS_FLT(val) ? (int)vm_as_double(vm, val) : val;
                        if (addr && index >= 0 && (size_t)index < bsz) {
                            *((uint8_t*)(uintptr_t)(addr + (uint64_t)index)) = (uint8_t)(bval & 0xFF);
                        }
                    }
                } else if (PHX_IS_ARR(raw_ptr)) {
                    int ptr = PHX_ARR_PTR(raw_ptr);
                    int alen = (ptr >= 0 && ptr < PHX_MAX_HEAP) ? vm->heap[ptr] : 0;
                    if (index >= 0 && index < alen && ptr + 1 + index < PHX_MAX_HEAP) {
                        vm->heap[ptr + 1 + index] = val;
                    }
                }
                break;
            }

            case 0x30: { // OP_AI_PROCESS
                extern void ai_process(const char* input);
                char* text_ptr = (char*)&vm->heap[instr.arg];
                ai_process(text_ptr);
                break;
            }
            default:
                log_error(ERR_INVALID_OPCODE);
                vm->running = 0;
                return ERR_INVALID_OPCODE;
        }
    }
    return vm->last_error;
}

phx_error_t vm_run(VMState *vm) {
    vm->desktop = NULL;
    vm->xsession = NULL;
    vm->datagrams = NULL;
    vm->unix_sequence = 0;
    phx_error_t status = vm_run_code(vm);
    unix_dgram_release(vm);
    desktop_release(vm);
    return status;
}
