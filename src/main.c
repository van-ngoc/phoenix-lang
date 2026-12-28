//src/main.c
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "phx_errors.h"
#include "parser.h"
#include "compiler.h"
#include "ast.h"
#include "vm.h"
#include <string.h>
#include "exports.h"
#include "proto.h"
#include "lexer.h"
#include "symbols.h"
#include "utils.h"
#include "semantic.h"
#include "prod_runtime.h"
#include "ide_engine.h"

int assembler_main(int argc, char** argv);

static void print_usage(void) {
    printf("Usage:\n");
    printf("  phxc <fichier.phx> [nom_sortie]\n");
    printf("  phxc build <fichier.phx> [--target <cible>] [--prod] [--static] [--output <nom>] [--force]\n");
    printf("  phxc <script.phx> <fonction> [source.phx] [--output=<nom>] [--mode=<dev|prod>] [--prod] [--target=<cible>] [--skip-deps]\n");
    printf("  phxc <debugger.phx> <cible.phx> [--fix]\n");
    printf("  phxc --fix <fichier.phx>\n");
    printf("  phxc --check <fichier.phx>\n");
    printf("  phxc --lsp [dossier_workspace]\n");
    printf("  phxc <fichier.phx> --dump-ast\n");
    printf("  phxc --asm <fichier.asm> <fichier.bin>\n");
    printf("  phxc --run <fichier.bin>  |  phxc run <fichier>\n");
}

static char* read_file_to_string(const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (length < 0) { fclose(f); return NULL; }
    char* buf = (char*)malloc((size_t)length + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t nread = fread(buf, 1, (size_t)length, f);
    buf[nread] = '\0';
    fclose(f);
    return buf;
}

static int write_string_to_file(const char* path, const char* content) {
    FILE* f = fopen(path, "w");
    if (!f) return -1;
    fwrite(content, 1, strlen(content), f);
    fclose(f);
    return 0;
}

static int timespec_newer(struct timespec a, struct timespec b) {
    if (a.tv_sec != b.tv_sec) return a.tv_sec > b.tv_sec;
    return a.tv_nsec > b.tv_nsec;
}

static int file_is_newer_than(const char* path, struct timespec ref_mtime) {
    struct stat st;
    if (stat(path, &st) != 0) return 1;
    return timespec_newer(st.st_mtim, ref_mtime);
}

static int imports_are_up_to_date(const char* phx_path, struct timespec out_mtime, int depth) {
    if (depth > 8) return 0;
    FILE* f = fopen(phx_path, "r");
    if (!f) return 0;

    char dir[512] = "";
    const char* slash = strrchr(phx_path, '/');
    if (slash) {
        size_t dlen = (size_t)(slash - phx_path);
        if (dlen < sizeof(dir)) {
            memcpy(dir, phx_path, dlen);
            dir[dlen] = '\0';
        }
    }

    char line[1024];
    int up_to_date = 1;
    while (fgets(line, sizeof(line), f)) {
        const char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, "import", 6) != 0) continue;
        const char* q1 = strchr(p + 6, '"');
        if (!q1) continue;
        const char* q2 = strchr(q1 + 1, '"');
        if (!q2 || q2 <= q1 + 1) continue;

        char rel[512];
        size_t rlen = (size_t)(q2 - (q1 + 1));
        if (rlen >= sizeof(rel)) { up_to_date = 0; break; }
        memcpy(rel, q1 + 1, rlen);
        rel[rlen] = '\0';

        char full[1024];
        if (rel[0] == '/' || dir[0] == '\0') {
            snprintf(full, sizeof(full), "%s", rel);
        } else {
            snprintf(full, sizeof(full), "%s/%s", dir, rel);
        }
        if (file_is_newer_than(full, out_mtime)) {
            up_to_date = 0;
            break;
        }
        if (!imports_are_up_to_date(full, out_mtime, depth + 1)) {
            up_to_date = 0;
            break;
        }
    }
    fclose(f);
    return up_to_date;
}

static int phx_output_up_to_date(const char* out_path, const char** inputs, int input_count, const char* opt_config) {
    struct stat st_out;
    if (!out_path || stat(out_path, &st_out) != 0 || st_out.st_size <= 0) return 0;

    char self_exe[512];
    ssize_t slen = readlink("/proc/self/exe", self_exe, sizeof(self_exe) - 1);
    if (slen > 0) {
        self_exe[slen] = '\0';
        if (file_is_newer_than(self_exe, st_out.st_mtim)) return 0;
    }

    if (opt_config && file_is_newer_than(opt_config, st_out.st_mtim)) return 0;

    for (int i = 0; i < input_count; i++) {
        if (file_is_newer_than(inputs[i], st_out.st_mtim)) return 0;
        if (!imports_are_up_to_date(inputs[i], st_out.st_mtim, 0)) return 0;
    }
    return 1;
}

static int run_vm_binary_cli(const char* target) {
    char bin_path[512];
    snprintf(bin_path, sizeof(bin_path), "%s", target);
    FILE* probe = fopen(bin_path, "rb");
    if (!probe) {
        snprintf(bin_path, sizeof(bin_path), "%s.bin", target);
    } else {
        // Si le fichier est un script lanceur #!/bin/sh, préférer <nom>.bin
        char magic[2] = {0};
        if (fread(magic, 1, 2, probe) == 2 && magic[0] == '#' && magic[1] == '!') {
            snprintf(bin_path, sizeof(bin_path), "%s.bin", target);
        }
        fclose(probe);
    }
    VMState vm = {0};
    vm_init(&vm);
    vm_load_binary(&vm, bin_path);
    phx_error_t err = vm_run(&vm);
    if (err != ERR_SUCCESS) {
        log_error(err);
        return 1;
    }
    return 0;
}

int main(int argc, char** argv) {
    vm_set_cli_args(argc, argv);
    // 0. Mode Exécutable Natif ELF Autonome : si un bytecode est embarqué dans ce binaire, l'exécuter directement !
    unsigned char* embedded_bc = NULL;
    size_t embedded_len = 0;
    if (phx_extract_embedded_bytecode(&embedded_bc, &embedded_len)) {
        VMState vm = {0};
        strcpy(vm.opt_mode, "prod");
        vm_init(&vm);
        if (embedded_len > 276) {
            size_t code_bytes = embedded_len - 276;
            vm.code = (int*)malloc(code_bytes);
            if (vm.code) {
                memcpy(vm.code, embedded_bc + 276, code_bytes);
                vm.code_size = (int)(code_bytes / sizeof(int));
            }
        }
        free(embedded_bc);
        phx_error_t err = vm_run(&vm);
        if (err != ERR_SUCCESS) {
            log_error(err);
            return 1;
        }
        return 0;
    }

    // Mode VM directe lorsqu'invoqué sous le nom 'phx-vm'
    const char* prog_name = argv[0];
    const char* prog_slash = strrchr(prog_name, '/');
    if (prog_slash) prog_name = prog_slash + 1;
    if (strcmp(prog_name, "phx-vm") == 0) {
        if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
            printf("Usage: phx-vm <fichier[.bin]>\n");
            return (argc < 2) ? 1 : 0;
        }
        if (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0) {
            printf("phx-vm 2.3.0 (Phoenix-Lang Virtual Machine 64-bit)\n");
            return 0;
        }
        const char* target = (argc >= 3 && (strcmp(argv[1], "run") == 0 || strcmp(argv[1], "--run") == 0))
                           ? argv[2] : argv[1];
        return run_vm_binary_cli(target);
    }

    if (argc > 1 && (strcmp(argv[1], "--lsp") == 0 || strcmp(argv[1], "lsp") == 0)) {
        const char* ws_dir = (argc >= 3 && argv[2][0] != '-') ? argv[2] : NULL;
        return ide_lsp_run_stdio_server(ws_dir);
    }

    if (argc > 1 && strcmp(argv[1], "--asm") == 0) {
        return assembler_main(argc - 1, argv + 1);
    }
    
    if (argc >= 3 && (strcmp(argv[1], "--run") == 0 || strcmp(argv[1], "run") == 0)) {
        return run_vm_binary_cli(argv[2]);
    }

    if (argc < 2) {
        print_usage();
        return 1;
    }

    int flag_dump_ast = 0;
    int flag_check_only = 0;
    int flag_skip_deps = 0;
    int flag_fix = 0;
    int flag_static = 0;
    int flag_prod_build = 0;
    int flag_obj_only = 0;
    int flag_run_after = 0;
    int flag_no_ai = 0;
    int flag_force = 0;
    const char* opt_natural_prompt = NULL;
    const char* opt_output = NULL;
    const char* opt_mode = "dev";
    const char* opt_target = "x86_64-linux";
    const char* opt_config = NULL;
    const char* opt_optimize = NULL;
    const char* opt_gpu_backend = NULL;

    const char* pos[64];
    int pos_count = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dump-ast") == 0) {
            flag_dump_ast = 1;
        } else if (strcmp(argv[i], "--check") == 0) {
            flag_check_only = 1;
        } else if (strcmp(argv[i], "--skip-deps") == 0) {
            flag_skip_deps = 1;
        } else if (strcmp(argv[i], "--fix") == 0) {
            flag_fix = 1;
        } else if (strcmp(argv[i], "--no-ai") == 0) {
            flag_no_ai = 1;
        } else if (strcmp(argv[i], "--force") == 0 || strcmp(argv[i], "--no-cache") == 0 || strcmp(argv[i], "-f") == 0) {
            flag_force = 1;
        } else if ((strcmp(argv[i], "--natural") == 0 || strcmp(argv[i], "--prompt") == 0) && i + 1 < argc) {
            opt_natural_prompt = argv[++i];
        } else if (strncmp(argv[i], "--natural=", 10) == 0) {
            opt_natural_prompt = argv[i] + 10;
        } else if (strcmp(argv[i], "--prod") == 0) {
            opt_mode = "prod";
            flag_prod_build = 1;
        } else if (strcmp(argv[i], "--static") == 0) {
            flag_static = 1;
            flag_prod_build = 1;
        } else if (strcmp(argv[i], "--run") == 0) {
            flag_run_after = 1;
        } else if (strcmp(argv[i], "-c") == 0) {
            flag_obj_only = 1;
        } else if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
            printf("phxc 2.3.0 (Phoenix-Lang Bottom-Up 64-bit / EBNF v2.3)\n");
            return 0;
        } else if (strncmp(argv[i], "--output=", 9) == 0) {
            opt_output = argv[i] + 9;
        } else if ((strcmp(argv[i], "--output") == 0 || strcmp(argv[i], "-o") == 0) && i + 1 < argc) {
            opt_output = argv[++i];
        } else if (strncmp(argv[i], "--mode=", 7) == 0) {
            opt_mode = argv[i] + 7;
        } else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            opt_mode = argv[++i];
        } else if (strncmp(argv[i], "--target=", 9) == 0) {
            opt_target = argv[i] + 9;
            flag_prod_build = 1;
        } else if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) {
            opt_target = argv[++i];
            flag_prod_build = 1;
        } else if (strncmp(argv[i], "--config=", 9) == 0) {
            opt_config = argv[i] + 9;
            flag_prod_build = 1;
        } else if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
            opt_config = argv[++i];
            flag_prod_build = 1;
        } else if (strncmp(argv[i], "--optimize=", 11) == 0) {
            opt_optimize = argv[i] + 11;
            flag_prod_build = 1;
        } else if (strcmp(argv[i], "--optimize") == 0 && i + 1 < argc) {
            opt_optimize = argv[++i];
            flag_prod_build = 1;
        } else if (strncmp(argv[i], "--gpu-backend=", 14) == 0) {
            opt_gpu_backend = argv[i] + 14;
            flag_prod_build = 1;
        } else if (strcmp(argv[i], "--gpu-backend") == 0 && i + 1 < argc) {
            opt_gpu_backend = argv[++i];
            flag_prod_build = 1;
        } else if (strcmp(argv[i], "--link") == 0 || strcmp(argv[i], "--ldflags") == 0) {
            if (i + 1 < argc) i++;
            flag_prod_build = 1;
        } else if (strncmp(argv[i], "--link=", 7) == 0 || strncmp(argv[i], "--ldflags=", 10) == 0) {
            flag_prod_build = 1;
        } else if (strcmp(argv[i], "-I") == 0 && i + 1 < argc) {
            parser_add_include_dir(argv[++i]);
        } else if (strncmp(argv[i], "-I", 2) == 0 && argv[i][2] != '\0') {
            parser_add_include_dir(argv[i] + 2);
        } else if (strncmp(argv[i], "-O", 2) == 0) {
            opt_optimize = argv[i] + 1;
        } else if (strncmp(argv[i], "-W", 2) == 0 ||
                   strcmp(argv[i], "-g") == 0 ||
                   (strncmp(argv[i], "-g", 2) == 0 && argv[i][2] >= '0' && argv[i][2] <= '3') ||
                   strcmp(argv[i], "-pthread") == 0 ||
                   strncmp(argv[i], "-l", 2) == 0 ||
                   strncmp(argv[i], "-L", 2) == 0) {
            // Options compatibles GCC (-Wall, -Wextra, -g, -pthread, -l..., -L...)
            if ((strcmp(argv[i], "-L") == 0 || strcmp(argv[i], "-l") == 0) && i + 1 < argc) i++;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage();
            return 0;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "Option inconnue : %s\n", argv[i]);
            return 1;
        } else if (pos_count < 64) {
            pos[pos_count++] = argv[i];
        }
    }

    if (pos_count >= 2 && strcmp(pos[0], "build") == 0) {
        // Syntaxe standard : phxc build <fichier.phx> [-o <sortie>]
        for (int k = 0; k < pos_count - 1; k++) pos[k] = pos[k + 1];
        pos_count--;
        flag_prod_build = 1;
        if (!opt_output && pos_count >= 2) {
            opt_output = pos[1];
            pos_count = 1;
        } else if (!opt_output) {
            opt_output = "a.out";
        }
    }

    // Détection automatique de `phxc <file(s).phx> -o <out.o>` (objet bytecode) ou `-o <exe>` (ELF natif)
    if (pos_count >= 1 && opt_output != NULL && !flag_run_after) {
        size_t olen = strlen(opt_output);
        if (flag_obj_only || (olen >= 2 && strcmp(opt_output + olen - 2, ".o") == 0)) {
            flag_obj_only = 1;
        } else if (!(olen >= 4 && strcmp(opt_output + olen - 4, ".bin") == 0)) {
            flag_prod_build = 1;
        }
    }

    if (pos_count < 1 && !opt_natural_prompt) {
        print_usage();
        return 1;
    }

    int all_phx_inputs = (pos_count > 1) && (opt_output != NULL || flag_obj_only || flag_check_only);
    for (int k = 0; k < pos_count && all_phx_inputs; k++) {
        size_t kl = strlen(pos[k]);
        if (kl < 4 || strcmp(pos[k] + kl - 4, ".phx") != 0) all_phx_inputs = 0;
    }

    const char* input_file = (pos_count >= 1) ? pos[0] : "natural_prompt.phx";
    if (!flag_force && getenv("PHXC_NO_CACHE") == NULL &&
        opt_output != NULL && pos_count >= 1 &&
        !flag_check_only && !flag_dump_ast && !flag_fix && !flag_run_after && !opt_natural_prompt) {
        if (phx_output_up_to_date(opt_output, pos, pos_count, opt_config)) {
            printf("[CACHE] '%s' déjà à jour — compilation ignorée (--force pour recompiler).\n", opt_output);
            return 0;
        }
    }

    char* source_buffer = NULL;
    if (opt_natural_prompt) {
        size_t plen = strlen(opt_natural_prompt);
        source_buffer = (char*)malloc(plen + 1);
        if (source_buffer) memcpy(source_buffer, opt_natural_prompt, plen + 1);
    } else if (!all_phx_inputs) {
        source_buffer = read_file_to_string(input_file);
    } else {
        // Compilation multi-fichiers .phx : concaténation ordonnée de toutes les unités
        size_t total_len = 0;
        char* parts[64] = {0};
        size_t part_lens[64] = {0};
        for (int k = 0; k < pos_count; k++) {
            parts[k] = read_file_to_string(pos[k]);
            if (!parts[k]) {
                printf("Erreur : impossible d'ouvrir le fichier %s\n", pos[k]);
                for (int j = 0; j < k; j++) free(parts[j]);
                return 1;
            }
            part_lens[k] = strlen(parts[k]);
            total_len += part_lens[k] + 2;
            parser_premark_file(pos[k]);
        }
        source_buffer = (char*)malloc(total_len + 1);
        if (source_buffer) {
            size_t off = 0;
            for (int k = 0; k < pos_count; k++) {
                memcpy(source_buffer + off, parts[k], part_lens[k]);
                off += part_lens[k];
                source_buffer[off++] = '\n';
                free(parts[k]);
            }
            source_buffer[off] = '\0';
        }
    }
    if (!source_buffer) {
        printf("Erreur : impossible d'ouvrir le fichier %s\n", input_file);
        return 1;
    }

    // Mode Langage Naturel automatique (prompt CLI --natural OU fichier .phx écrit en français/humain)
    if (opt_natural_prompt || (!flag_fix && phx_is_natural_source(source_buffer))) {
        char gen_code[4096];
        char eng[64] = "";
        int allow_ai = (flag_no_ai || flag_check_only) ? 0 : 1;
        if (phx_natural_to_phx(source_buffer, allow_ai, gen_code, sizeof(gen_code), eng, sizeof(eng)) == 0) {
            if (strcmp(eng, "IA-LOCALE") == 0) {
                const char* chk_ptr = gen_code;
                Node* chk_ast = parse_app(&chk_ptr);
                if (!chk_ast) {
                    phx_natural_to_phx(source_buffer, 0, gen_code, sizeof(gen_code), eng, sizeof(eng));
                }
            }
            printf("[NATURAL:%s] Intention humaine traduite en Phoenix-Lang Bottom-Up 64-bit :\n%s\n", eng, gen_code);
            char* replaced = (char*)malloc(strlen(gen_code) + 1);
            if (replaced) {
                strcpy(replaced, gen_code);
                free(source_buffer);
                source_buffer = replaced;
            }
        }
    }

    // Mode autonome : phxc --fix <fichier.phx>
    if (flag_fix && pos_count == 1) {
        size_t flen = strlen(input_file);
        int is_phx_ext = (flen >= 4 && strcmp(input_file + flen - 4, ".phx") == 0);
        int is_shebang = (strncmp(source_buffer, "#!", 2) == 0);
        if (!is_phx_ext || is_shebang) {
            fprintf(stderr, "[FIX] Erreur : '%s' n'est pas un fichier source Phoenix-Lang (.phx) — modification refusée.\n", input_file);
            free(source_buffer);
            return 1;
        }
        const char* src_ptr = source_buffer;
        Node* ast = parse_app(&src_ptr);
        if (ast && check_semantics(ast) == ERR_SUCCESS) {
            printf("[FIX] Aucune erreur détectée dans '%s'.\n", input_file);
            free(source_buffer);
            return 0;
        }
        int changed = 0;
        char* fixed = phx_auto_fix_source(source_buffer, parser_get_last_error(), &changed);
        if (changed) {
            if (write_string_to_file(input_file, fixed) == 0) {
                printf("[FIX] Corrections automatiques appliquées dans '%s'.\n", input_file);
            } else {
                fprintf(stderr, "[FIX] Impossible d'écrire dans '%s'.\n", input_file);
            }
        } else {
            printf("[FIX] Aucune correction automatique disponible pour '%s'.\n", input_file);
        }
        free(fixed);
        free(source_buffer);
        return 0;
    }

    const char* source = source_buffer;
    printf("Contenu lu : %s\n", source);

    // Initialiser les symboles par défaut de Phoenix
    add_symbol("printf");
    
    // 1. Parsing
    printf("Compiling...\n");
    parser_set_base_dir(input_file);
    Node* ast = parse_app(&source);
    if (!ast) {
        log_error(ERR_SYNTAX_ERROR);
        free(source_buffer);
        return 1;
    }

    if (flag_dump_ast) {
        printf("--- AST STRUCTURE ---\n");
        dump_ast(ast, 0);
        free(source_buffer);
        return 0;
    }

    // 2. Analyse sémantique
    phx_error_t semantic_err = check_semantics(ast);
    if (semantic_err != ERR_SUCCESS) {
        log_error(semantic_err);
        free(source_buffer);
        return 1;
    }

    if (flag_check_only) {
        printf("Vérification syntaxique et sémantique réussie : %s\n", input_file);
        free(source_buffer);
        return 0;
    }

    // Mode Compilation Objet Bytecode : phxc [-c] <fichier(s).phx> -o <module.o>
    if (flag_obj_only && pos_count >= 1 && opt_output != NULL) {
        FILE* out = fopen(opt_output, "wb");
        if (!out) {
            fprintf(stderr, "Erreur : impossible de créer le fichier objet '%s'.\n", opt_output);
            free(source_buffer);
            return 1;
        }
        const char* obj_entry = ast_has_function(ast, "main") ? "main" : ast_get_first_function(ast);
        int gen_rc = generate_bytecode_with_entry(ast, out, obj_entry, NULL, 0);
        long obj_sz = ftell(out);
        fclose(out);
        free(source_buffer);
        if (gen_rc != 0) {
            remove(opt_output);
            log_error(ERR_NOT_FOUND);
            return 1;
        }
        printf("[OBJ] Module compilé : %s (%ld octets)\n", opt_output, obj_sz);
        return 0;
    }

    // Mode Build Production Natif ELF (ex: build.sh : phxc main.phx --target x86_64-linux --output ./bin/phoenix-code-ide-21 --config config.phx --optimize O3 --static --gpu-backend nvidia-cuda-12)
    if (flag_prod_build && pos_count >= 1 && opt_output != NULL) {
        if (opt_config) {
            char* cfg_buf = read_file_to_string(opt_config);
            if (!cfg_buf) {
                fprintf(stderr, "[PROD] Erreur : impossible de lire la configuration '%s'.\n", opt_config);
                free(source_buffer);
                return 1;
            }
            const char* cfg_ptr = cfg_buf;
            Node* cfg_ast = parse_app(&cfg_ptr);
            free(cfg_buf);
            if (!cfg_ast) {
                fprintf(stderr, "[PROD] Erreur de syntaxe dans la configuration '%s'.\n", opt_config);
                free(source_buffer);
                return 1;
            }
            printf("[PROD] Configuration chargée : %s\n", opt_config);
        }
        printf("[PROD] Compilation native ELF : cible=%s, opt=%s, static=%s, gpu=%s\n",
               opt_target,
               opt_optimize ? opt_optimize : "O2",
               flag_static ? "oui" : "non",
               opt_gpu_backend ? opt_gpu_backend : "auto");

        FILE* tmp = tmpfile();
        if (!tmp) {
            fprintf(stderr, "[PROD] Erreur création buffer temporaire.\n");
            free(source_buffer);
            return 1;
        }
        const char* prod_entry = ast_has_function(ast, "main") ? "main" : ast_get_first_function(ast);
        if (generate_bytecode_with_entry(ast, tmp, prod_entry, NULL, 0) != 0) {
            fclose(tmp);
            free(source_buffer);
            return 1;
        }
        fseek(tmp, 0, SEEK_END);
        long bc_sz = ftell(tmp);
        fseek(tmp, 0, SEEK_SET);
        unsigned char* bc_buf = (unsigned char*)malloc((size_t)bc_sz);
        if (!bc_buf) {
            fclose(tmp);
            free(source_buffer);
            return 1;
        }
        size_t n_bc = fread(bc_buf, 1, (size_t)bc_sz, tmp);
        fclose(tmp);

        int rc = phx_write_standalone_elf(opt_output, bc_buf, n_bc);
        free(bc_buf);
        free(source_buffer);
        if (rc != 0) {
            fprintf(stderr, "[PROD] Échec de génération de l'exécutable ELF '%s'.\n", opt_output);
            return 1;
        }
        printf("[PROD] Exécutable natif ELF x86_64 autonome généré : %s (bytecode embarqué : %zu octets)\n",
               opt_output, n_bc);
        return 0;
    }

    // 3. Détection du point d'entrée :
    //    - `phxc compiler.phx build main.phx --output=... --mode=prod`
    //    - `phxc debugger.phx test.phx --fix`
    //    - `phxc hello.phx [out_prefix]`
    const char* entry_func = "main";
    const char* entry_source_arg = NULL;
    const char* target_fix_file = NULL;
    char* target_file_content = NULL;
    int pass_options = 0;
    char out_filename[256];

    if (pos_count >= 2 && ast_has_function(ast, pos[1])) {
        entry_func = pos[1];
        int arity = ast_get_function_arity(ast, entry_func);
        if (arity == 1 && pos_count >= 3) {
            target_fix_file = pos[2];
            target_file_content = read_file_to_string(target_fix_file);
            if (!target_file_content) {
                printf("Erreur : impossible d'ouvrir le fichier %s\n", target_fix_file);
                free(source_buffer);
                return 1;
            }
            entry_source_arg = target_file_content;
        } else {
            entry_source_arg = (pos_count >= 3) ? pos[2] : "";
            pass_options = 1;
        }
        snprintf(out_filename, sizeof(out_filename), "%s.bin", entry_func);
    } else if (!ast_has_function(ast, "main") && pos_count >= 2 && ast_get_first_function(ast) != NULL) {
        // Ex: `phxc debugger.phx test.phx --fix` (script module sans `main`)
        entry_func = ast_get_first_function(ast);
        target_fix_file = pos[1];
        target_file_content = read_file_to_string(target_fix_file);
        if (!target_file_content) {
            printf("Erreur : impossible d'ouvrir le fichier %s\n", target_fix_file);
            free(source_buffer);
            return 1;
        }
        entry_source_arg = target_file_content;
        pass_options = (ast_get_function_arity(ast, entry_func) >= 2) ? 1 : 0;
        snprintf(out_filename, sizeof(out_filename), "%s.bin", entry_func);
    } else if (!ast_has_function(ast, "main") && pos_count == 1 && ast_get_first_function(ast) != NULL) {
        // Ex: `phxc ui_left_sidebar.phx` ou `phxc wayland_bridge.phx` (module/view sans `main`)
        entry_func = ast_get_first_function(ast);
        snprintf(out_filename, sizeof(out_filename), "%s.bin", entry_func);
    } else if (pos_count >= 2) {
        snprintf(out_filename, sizeof(out_filename), "%s.bin", pos[1]);
    } else if (opt_output != NULL) {
        size_t olen = strlen(opt_output);
        if (olen >= 4 && strcmp(opt_output + olen - 4, ".bin") == 0) {
            snprintf(out_filename, sizeof(out_filename), "%s", opt_output);
        } else {
            snprintf(out_filename, sizeof(out_filename), "%s.bin", opt_output);
        }
    } else {
        strcpy(out_filename, "app.bin");
    }

    // 4. Génération Bytecode
    FILE* out = fopen(out_filename, "wb");
    if (!out) {
        printf("Erreur : impossible de créer le fichier %s\n", out_filename);
        if (target_file_content) free(target_file_content);
        free(source_buffer);
        return 1;
    }

    int gen_rc = generate_bytecode_with_entry(ast, out, entry_func, entry_source_arg, pass_options);
    fclose(out);
    if (gen_rc != 0) {
        remove(out_filename);
        log_error(ERR_NOT_FOUND);
        if (target_file_content) free(target_file_content);
        free(source_buffer);
        return 1;
    }

    // 5. Exécution (Runtime)
    printf("Executing...\n");
    VMState vm = {0};
    strncpy(vm.opt_mode, opt_mode, sizeof(vm.opt_mode) - 1);
    strncpy(vm.opt_target, opt_target, sizeof(vm.opt_target) - 1);
    if (opt_output) {
        strncpy(vm.opt_output, opt_output, sizeof(vm.opt_output) - 1);
    } else {
        strcpy(vm.opt_output, "a.out");
    }
    vm.opt_skip_deps = flag_skip_deps;

    vm_init(&vm);
    vm_load_binary(&vm, out_filename);
    phx_error_t err = vm_run(&vm);

    if (err == ERR_SUCCESS && target_fix_file && vm.sp > 0 && PHX_IS_STR(vm.stack[vm.sp - 1])) {
        const char* fixed_code = vm_get_string(&vm, vm.stack[vm.sp - 1]);
        if (flag_fix) {
            if (write_string_to_file(target_fix_file, fixed_code) == 0) {
                printf("[FIX] Corrections appliquées et sauvegardées dans '%s'.\n", target_fix_file);
            } else {
                fprintf(stderr, "[FIX] Erreur d'écriture dans '%s'.\n", target_fix_file);
            }
        } else {
            printf("[DEBUGGER] Code corrigé (%s) :\n%s\n", target_fix_file, fixed_code);
            printf("[DEBUGGER] Astuce : ajoutez --fix pour enregistrer la correction dans '%s'.\n", target_fix_file);
        }
    }

    if (target_file_content) free(target_file_content);
    free(source_buffer);

    if (err != ERR_SUCCESS) {
        log_error(err);
        return 1;
    }

    return 0;
}
