// src/parser.c
#include "ast.h"
#include "lexer.h"
#include <stdlib.h>
#include <stdarg.h>
#include <stdio.h>   // Pour atoi()
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "phx_errors.h"
#include "parser.h"

// Variable globale pour suivre le token courant
extern Token current_token;

Token current_token;
static int parse_error_count = 0;
static char last_parse_error[512] = "";
static int last_parse_err_line = 1;
static int last_parse_err_col = 1;
static char last_parse_err_file[256] = "";
static char parser_import_stack[16][256];
static int parser_import_depth = 0;

// Tables compile-time Bottom-Up : CONST, ENUM et RECORD alignés 8 octets (64-bit)
typedef struct {
    char name[128];
    int value;
    int is_str; // 0 = int, 1 = string, 2 = float
    char str_val[256];
} BuConstEntry;

typedef struct {
    char name[128];
    char fields[32][64];
    int field_offsets[32];
    int field_arr_len[32];
    int field_count;
    int total_size;
} BuRecordDef;

static BuConstEntry bu_consts[2048];
static int bu_const_count = 0;
static BuRecordDef bu_records[256];
static int bu_record_count = 0;

static int in_condition_expr = 0;
static char parser_base_dir[512] = ".";
static char parser_root_file[512] = "";
static char parser_include_dirs[32][256];
static int parser_include_dir_count = 0;
static char premarked_files[64][512];
static int premarked_file_count = 0;
static char imported_files[256][512];
static int imported_file_count = 0;

void parser_add_include_dir(const char* dir) {
    if (!dir || !*dir || parser_include_dir_count >= 32) return;
    snprintf(parser_include_dirs[parser_include_dir_count++], 256, "%.255s", dir);
}

void parser_premark_file(const char* filepath) {
    if (!filepath || !*filepath || premarked_file_count >= 64) return;
    snprintf(premarked_files[premarked_file_count++], 512, "%.511s", filepath);
}

static Node* clone_node(Node* n) {
    if (!n) return NULL;
    Node* c = create_node(n->type, n->name ? n->name : "", n->value);
    c->visibility = n->visibility;
    for (int i = 0; i < n->child_count; i++) {
        add_child(c, clone_node(n->children[i]));
    }
    if (n->condition) c->condition = clone_node(n->condition);
    if (n->block) c->block = clone_node(n->block);
    if (n->else_block) c->else_block = clone_node(n->else_block);
    return c;
}

void parser_set_base_dir(const char* filepath) {
    if (!filepath || !*filepath) {
        strcpy(parser_base_dir, ".");
        parser_root_file[0] = '\0';
        return;
    }
    snprintf(parser_root_file, sizeof(parser_root_file), "%.511s", filepath);
    const char* slash = strrchr(filepath, '/');
    if (!slash) {
        strcpy(parser_base_dir, ".");
    } else if (slash == filepath) {
        strcpy(parser_base_dir, "/");
    } else {
        size_t len = (size_t)(slash - filepath);
        if (len >= sizeof(parser_base_dir)) len = sizeof(parser_base_dir) - 1;
        memcpy(parser_base_dir, filepath, len);
        parser_base_dir[len] = '\0';
    }
}

static int is_file_already_imported(const char* path) {
    for (int i = 0; i < imported_file_count; i++) {
        if (strcmp(imported_files[i], path) == 0) return 1;
    }
    return 0;
}

static void mark_file_imported(const char* path) {
    if (imported_file_count < 256) {
        snprintf(imported_files[imported_file_count++], 512, "%.511s", path);
    }
}

static void bu_add_const(const char* name, int val) {
    if (!name || !name[0]) return;
    for (int i = 0; i < bu_const_count; i++) {
        if (strcmp(bu_consts[i].name, name) == 0) {
            bu_consts[i].value = val;
            bu_consts[i].is_str = 0;
            return;
        }
    }
    if (bu_const_count < 2048) {
        snprintf(bu_consts[bu_const_count].name, sizeof(bu_consts[bu_const_count].name), "%.127s", name);
        bu_consts[bu_const_count].value = val;
        bu_consts[bu_const_count].is_str = 0;
        bu_consts[bu_const_count].str_val[0] = '\0';
        bu_const_count++;
    }
}

static void bu_add_str_const(const char* name, const char* sval) {
    if (!name || !name[0] || !sval) return;
    for (int i = 0; i < bu_const_count; i++) {
        if (strcmp(bu_consts[i].name, name) == 0) {
            bu_consts[i].is_str = 1;
            snprintf(bu_consts[i].str_val, sizeof(bu_consts[i].str_val), "%.255s", sval);
            return;
        }
    }
    if (bu_const_count < 2048) {
        snprintf(bu_consts[bu_const_count].name, sizeof(bu_consts[bu_const_count].name), "%.127s", name);
        bu_consts[bu_const_count].value = 0;
        bu_consts[bu_const_count].is_str = 1;
        snprintf(bu_consts[bu_const_count].str_val, sizeof(bu_consts[bu_const_count].str_val), "%.255s", sval);
        bu_const_count++;
    }
}

static void bu_add_float_const(const char* name, const char* fval) {
    if (!name || !name[0] || !fval) return;
    for (int i = 0; i < bu_const_count; i++) {
        if (strcmp(bu_consts[i].name, name) == 0) {
            bu_consts[i].is_str = 2;
            snprintf(bu_consts[i].str_val, sizeof(bu_consts[i].str_val), "%.255s", fval);
            return;
        }
    }
    if (bu_const_count < 2048) {
        snprintf(bu_consts[bu_const_count].name, sizeof(bu_consts[bu_const_count].name), "%.127s", name);
        bu_consts[bu_const_count].value = 0;
        bu_consts[bu_const_count].is_str = 2;
        snprintf(bu_consts[bu_const_count].str_val, sizeof(bu_consts[bu_const_count].str_val), "%.255s", fval);
        bu_const_count++;
    }
}

static int bu_find_const(const char* name, int* out_val, const char** out_str) {
    if (!name) return 0;
    for (int i = 0; i < bu_const_count; i++) {
        if (strcmp(bu_consts[i].name, name) == 0) {
            if (bu_consts[i].is_str == 1) {
                if (out_str) *out_str = bu_consts[i].str_val;
                return 2;
            }
            if (bu_consts[i].is_str == 2) {
                if (out_str) *out_str = bu_consts[i].str_val;
                return 3;
            }
            if (out_val) *out_val = bu_consts[i].value;
            return 1;
        }
    }
    return 0;
}

static int bu_find_record_size(const char* name) {
    if (!name) return 8;
    if (strcmp(name, "PTR64") == 0 || strcmp(name, "U64") == 0 || strcmp(name, "I64") == 0 || strcmp(name, "F64") == 0) return 8;
    if (strcmp(name, "U32") == 0 || strcmp(name, "I32") == 0) return 4;
    if (strcmp(name, "U8") == 0 || strcmp(name, "BOOL") == 0) return 1;
    for (int i = 0; i < bu_record_count; i++) {
        if (strcmp(bu_records[i].name, name) == 0) return bu_records[i].total_size;
    }
    return 8;
}

static int bu_find_record_offset(const char* rec_name, const char* field_name) {
    if (!rec_name || !field_name) return 0;
    for (int i = 0; i < bu_record_count; i++) {
        if (strcmp(bu_records[i].name, rec_name) == 0) {
            for (int f = 0; f < bu_records[i].field_count; f++) {
                if (strcmp(bu_records[i].fields[f], field_name) == 0) {
                    return bu_records[i].field_offsets[f];
                }
            }
        }
    }
    return 0;
}

const char* parser_get_last_error(void) {
    return last_parse_error;
}

void parser_get_last_error_loc(int* line_out, int* col_out, char* file_out, size_t file_sz) {
    if (line_out) *line_out = last_parse_err_line;
    if (col_out) *col_out = last_parse_err_col;
    if (file_out && file_sz > 0) {
        snprintf(file_out, file_sz, "%s", last_parse_err_file[0] ? last_parse_err_file : lexer_get_filename());
    }
}

static void record_parse_error(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void record_parse_error(const char* fmt, ...) {
    parse_error_count++;
    const char* fname = lexer_get_filename();
    int line = (current_token.loc.line > 0) ? current_token.loc.line : 1;
    int col  = (current_token.loc.column > 0) ? current_token.loc.column : 1;
    char msg[512];
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(msg, sizeof(msg), fmt, ap);
        va_end(ap);
    } else {
        snprintf(msg, sizeof(msg), "Syntax error");
    }
    char formatted[768];
    snprintf(formatted, sizeof(formatted), "%s:%d:%d: %s", fname, line, col, msg);
    if (last_parse_error[0] == '\0') {
        snprintf(last_parse_error, sizeof(last_parse_error), "%.511s", formatted);
        last_parse_err_line = line;
        last_parse_err_col  = col;
        snprintf(last_parse_err_file, sizeof(last_parse_err_file), "%.255s", fname);
    }
    printf("%s\n", formatted);
    for (int d = parser_import_depth - 1; d >= 0; d--) {
        printf("  note: importé depuis %s\n", parser_import_stack[d]);
    }
}

void report_error(phx_error_t err, Token t) {
    fprintf(stderr, "[%s] Erreur ligne %d, colonne %d : %s\n", 
            "COMPILER", t.loc.line, t.loc.column, phx_get_error_string(err));
}

static int is_ident_like_token(TokenType t) {
    return t == TOK_IDENTIFIER || t == TOK_TYPE || t == TOK_VIEW ||
           t == TOK_CONFIG || t == TOK_SETTINGS || t == TOK_COMPONENT ||
           t == TOK_FROM || t == TOK_SEQ || t == TOK_VEC;
}

static int build_qualified_name(Node* expr, char* buf, size_t size) {
    if (!expr || size == 0) return 0;
    if (expr->type == NODE_IDENTIFIER && expr->name) {
        snprintf(buf, size, "%s", expr->name);
        return 1;
    }
    if (expr->type == NODE_MEMBER && expr->child_count == 1 && expr->name) {
        char base[256];
        if (build_qualified_name(expr->children[0], base, sizeof(base))) {
            snprintf(buf, size, "%.120s.%.120s", base, expr->name);
            return 1;
        }
    }
    return 0;
}

static void skip_type_annotation(const char** source) {
    // 1. Modificateurs préfixes (*, &, mut)
    while (current_token.type == TOKEN_ASTERISK ||
           current_token.type == TOK_AMP ||
           current_token.type == TOK_MUT) {
        current_token = get_next_token(source);
    }

    // 2. Type fonctionnel : fn(T1, T2) -> Ret
    if (current_token.type == TOK_FN) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_LPAREN) {
            int pdepth = 1;
            current_token = get_next_token(source);
            while (pdepth > 0 && current_token.type != TOK_EOF) {
                if (current_token.type == TOK_LPAREN) pdepth++;
                else if (current_token.type == TOK_RPAREN) pdepth--;
                current_token = get_next_token(source);
            }
        }
        if (current_token.type == TOK_ARROW) {
            current_token = get_next_token(source);
            skip_type_annotation(source);
        }
        return;
    }

    // 3. Type tableau préfixe : [T; N], [T], ou [N]T (ex: [8]u8)
    if (current_token.type == TOK_LBRACKET) {
        int bdepth = 1;
        current_token = get_next_token(source);
        while (bdepth > 0 && current_token.type != TOK_EOF) {
            if (current_token.type == TOK_LBRACKET) bdepth++;
            else if (current_token.type == TOK_RBRACKET) bdepth--;
            current_token = get_next_token(source);
        }
        if (!current_token.preceded_by_newline &&
            (current_token.type == TOK_IDENTIFIER ||
             current_token.type == TOKEN_ASTERISK ||
             current_token.type == TOK_AMP ||
             current_token.type == TOK_LBRACKET ||
             current_token.type == TOK_FN)) {
            skip_type_annotation(source);
        }
        return;
    }

    // 4. Type nommé (optionnellement qualifié A.B.C, ou seq/vec) + génériques <...> + suffixe tableau [...] / pointeur *
    if (current_token.type == TOK_IDENTIFIER || current_token.type == TOK_SEQ || current_token.type == TOK_VEC) {
        current_token = get_next_token(source);
        while (current_token.type == TOK_DOT || current_token.type == TOK_COLON_COLON) {
            current_token = get_next_token(source);
            if (current_token.type == TOK_IDENTIFIER) {
                current_token = get_next_token(source);
            }
        }
        if (current_token.type == TOK_LT) {
            int adepth = 1;
            current_token = get_next_token(source);
            while (adepth > 0 && current_token.type != TOK_EOF) {
                if (current_token.type == TOK_LT) adepth++;
                else if (current_token.type == TOK_GT) adepth--;
                else if (current_token.type == TOK_SHR) {
                    adepth -= 2;
                    if (adepth < 0) adepth = 0;
                }
                current_token = get_next_token(source);
            }
        }
        while (current_token.type == TOK_LBRACKET) {
            int bdepth = 1;
            current_token = get_next_token(source);
            while (bdepth > 0 && current_token.type != TOK_EOF) {
                if (current_token.type == TOK_LBRACKET) bdepth++;
                else if (current_token.type == TOK_RBRACKET) bdepth--;
                current_token = get_next_token(source);
            }
        }
        while (!current_token.preceded_by_newline && current_token.type == TOKEN_ASTERISK) {
            current_token = get_next_token(source);
        }
    }
}

Node* parse_expression(const char** source);
Node* parse_statement(const char** source);
static Node* parse_block(const char** source);
static Node* parse_ui_block(const char** source);
static Node* parse_asm_block(const char** source);
static Node* parse_match_impl(const char** source, int as_expr);

Node* parse_primary(const char** source) {
    Token tok = current_token;
    if (tok.type == TOKEN_NUMBER) {
        current_token = get_next_token(source);
        if (strchr(tok.value, '.') != NULL ||
            strchr(tok.value, 'e') != NULL ||
            strchr(tok.value, 'E') != NULL) {
            return create_node(NODE_FLOAT, tok.value, 0);
        }
        long long v64 = strtoll(tok.value, NULL, 10);
        int v32 = (v64 > 0xFFFFFFFFLL) ? 2147483647 :
                  (v64 < -2147483648LL) ? (-2147483647 - 1) : (int)(uint32_t)v64;
        return create_node(NODE_ARG, "val", v32);
    } else if (tok.type == TOK_UNIT_LITERAL) {
        current_token = get_next_token(source);
        return create_node(NODE_STRING, tok.value, 0);
    } else if (tok.type == TOK_TRUE) {
        current_token = get_next_token(source);
        return create_node(NODE_ARG, "true", 1);
    } else if (tok.type == TOK_FALSE || tok.type == TOK_NULL) {
        current_token = get_next_token(source);
        return create_node(NODE_ARG, tok.type == TOK_NULL ? "null" : "false", 0);
    } else if (tok.type == TOK_SIZEOF_KW) {
        current_token = get_next_token(source);
        int sz = 8;
        if (current_token.type == TOK_LPAREN) current_token = get_next_token(source);
        if (current_token.type == TOK_IDENTIFIER || current_token.type == TOK_RECORD) {
            sz = bu_find_record_size(current_token.value);
            current_token = get_next_token(source);
        }
        if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
        return create_node(NODE_ARG, "sizeof", sz);
    } else if (tok.type == TOK_OFFSET_KW) {
        current_token = get_next_token(source);
        char rname[64] = "", fname[64] = "";
        if (current_token.type == TOK_LPAREN) current_token = get_next_token(source);
        if (current_token.type == TOK_IDENTIFIER) {
            snprintf(rname, sizeof(rname), "%.63s", current_token.value);
            current_token = get_next_token(source);
        }
        if (current_token.type == TOK_COMMA || current_token.type == TOK_DOT) current_token = get_next_token(source);
        if (current_token.type == TOK_IDENTIFIER) {
            snprintf(fname, sizeof(fname), "%.63s", current_token.value);
            current_token = get_next_token(source);
        }
        if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
        return create_node(NODE_ARG, "offset", bu_find_record_offset(rname, fname));
    } else if (tok.type == TOK_QUERY_KW) {
        current_token = get_next_token(source);
        Node* call = create_node(NODE_CALL, "LOGIC.QUERY", 0);
        if (current_token.type == TOK_LPAREN) {
            current_token = get_next_token(source);
            while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
                Node* arg = parse_expression(source);
                if (arg) add_child(call, arg);
                if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
                else break;
            }
            if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
        }
        return call;
    } else if (tok.type == TOK_SYSCALL_KW) {
        current_token = get_next_token(source);
        Node* call = create_node(NODE_CALL, "SYSCALL.INVOKE", 0);
        if (current_token.type == TOK_LPAREN) {
            current_token = get_next_token(source);
            while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
                Node* arg = parse_expression(source);
                if (arg) add_child(call, arg);
                if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
                else break;
            }
            if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
        } else {
            Node* first = parse_expression(source);
            if (first) add_child(call, first);
            while (current_token.type == TOK_COMMA) {
                current_token = get_next_token(source);
                Node* arg = parse_expression(source);
                if (arg) add_child(call, arg);
            }
        }
        return call;
    } else if (is_ident_like_token(tok.type) || tok.type == TOK_MATH || tok.type == TOK_SILICON) {
        current_token = get_next_token(source);
        int cval = 0;
        const char* csval = NULL;
        if (is_ident_like_token(tok.type) && current_token.type != TOK_LPAREN &&
            current_token.type != TOK_DOT &&
            current_token.type != TOK_ASSIGN && current_token.type != TOK_PLUS_EQ &&
            current_token.type != TOK_MINUS_EQ && current_token.type != TOK_STAR_EQ &&
            current_token.type != TOK_SLASH_EQ) {
            int ckind = bu_find_const(tok.value, &cval, &csval);
            if (ckind == 1) return create_node(NODE_ARG, tok.value, cval);
            if (ckind == 2 && csval) return create_node(NODE_STRING, csval, 0);
            if (ckind == 3 && csval) return create_node(NODE_FLOAT, csval, 0);
        }
        return create_node(NODE_IDENTIFIER, tok.value, 0);
    } else if (tok.type == TOK_STRING) {
        current_token = get_next_token(source);
        return create_node(NODE_STRING, tok.value, 0);
    } else if (tok.type == TOK_ASM) {
        // Expression asm { ... } ou @asm("syscall_...", args...)
        Node* an = parse_asm_block(source);
        if (an && an->type == NODE_CALL) return an;
        return create_node(NODE_ARG, "asm_zero", 0);
    } else if (tok.type == TOK_FN && strcmp(tok.value, "process") == 0) {
        current_token = get_next_token(source);
        return create_node(NODE_IDENTIFIER, tok.value, 0);
    } else if (tok.type == TOK_FN) {
        // Lambda anonyme : fn(j) => { ... } ou fn(x: u64) -> bool { ... }
        Node* lam = create_node(NODE_LAMBDA, "fn_lambda", 0);
        current_token = get_next_token(source); // eat 'fn'
        if (current_token.type == TOK_LPAREN) {
            current_token = get_next_token(source); // eat '('
            while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
                if (current_token.type == TOK_IDENTIFIER) {
                    add_child(lam, create_node(NODE_ARG, current_token.value, 0));
                    current_token = get_next_token(source);
                    if (current_token.type == TOK_COLON) {
                        current_token = get_next_token(source);
                        skip_type_annotation(source);
                    }
                }
                if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
                else if (current_token.type != TOK_RPAREN) break;
            }
            if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
        }
        if (current_token.type == TOK_ARROW || current_token.type == TOK_COLON) {
            current_token = get_next_token(source);
            skip_type_annotation(source);
        }
        if (current_token.type == TOK_FAT_ARROW) {
            current_token = get_next_token(source); // eat '=>'
        }
        if (current_token.type == TOK_LBRACE) {
            lam->block = parse_block(source);
        } else {
            lam->block = parse_expression(source);
        }
        return lam;
    } else if (tok.type == TOK_MATCH) {
        // Expression match : return match mode { ... }; / let x = match v { ... };
        return parse_match_impl(source, 1);
    } else if (tok.type == TOK_IF) {
        // Expression conditionnelle : if cond { expr1 } else if ... { expr2 } else { expr3 }
        current_token = get_next_token(source); // eat 'if'
        int prev_cond = in_condition_expr;
        in_condition_expr = 1;
        Node* cond = parse_expression(source);
        in_condition_expr = prev_cond;
        Node* ifn = create_node(NODE_IF, "if_expr", 0);
        ifn->condition = cond;
        ifn->block = parse_block(source);
        if (current_token.type == TOK_ELSE) {
            current_token = get_next_token(source); // eat 'else'
            if (current_token.type == TOK_IF) {
                Node* eb = create_node(NODE_BLOCK, "else_expr", 0);
                Node* sub = parse_primary(source);
                if (sub) add_child(eb, sub);
                ifn->else_block = eb;
            } else {
                ifn->else_block = parse_block(source);
            }
        }
        return ifn;
    } else if (tok.type == TOK_LBRACE) {
        // Objet littéral : { key: val, key2: val2 }
        return parse_ui_block(source);
    } else if (tok.type == TOK_OR_OR) {
        // Closure sans paramètre : || { ... } (ex: Timer.set_interval(..., || { ... }))
        Node* lam = create_node(NODE_LAMBDA, "closure", 0);
        current_token = get_next_token(source); // eat '||'
        if (current_token.type == TOK_LBRACE) {
            lam->block = parse_block(source);
        } else {
            Node* body = parse_expression(source);
            if (body) lam->block = body;
        }
        return lam;
    } else if (tok.type == TOK_PIPE) {
        // Closure style Rust/Phoenix : |log| { ... } ou |x| expr
        Node* lam = create_node(NODE_LAMBDA, "closure", 0);
        current_token = get_next_token(source); // eat '|'
        while (current_token.type != TOK_PIPE && current_token.type != TOK_EOF) {
            if (current_token.type == TOK_IDENTIFIER) {
                add_child(lam, create_node(NODE_ARG, current_token.value, 0));
                current_token = get_next_token(source);
            }
            if (current_token.type == TOK_COMMA) {
                current_token = get_next_token(source);
            } else if (current_token.type != TOK_PIPE) {
                break;
            }
        }
        if (current_token.type == TOK_PIPE) current_token = get_next_token(source);
        if (current_token.type == TOK_LBRACE) {
            lam->block = parse_block(source);
        } else {
            Node* body = parse_expression(source);
            if (body) lam->block = body;
        }
        return lam;
    } else if (tok.type == TOK_LBRACKET) {
        Node* array_node = create_node(NODE_ARRAY, "array", 0);
        current_token = get_next_token(source); // eat '['
        while (current_token.type != TOK_RBRACKET && current_token.type != TOK_EOF) {
            Node* elem_expr = parse_expression(source);
            if (elem_expr) add_child(array_node, elem_expr);
            
            if (current_token.type == TOK_SEMICOLON) {
                // Syntaxe tableau répété : [val; count] (ex: [0; 16])
                current_token = get_next_token(source);
                Node* cnt = parse_expression(source);
                if (cnt) add_child(array_node, cnt);
                break;
            } else if (current_token.type == TOK_COMMA) {
                current_token = get_next_token(source);
            } else if (current_token.type != TOK_RBRACKET) {
                record_parse_error("Erreur: Virgule attendue dans le tableau.");
                break;
            }
        }
        if (current_token.type == TOK_RBRACKET) current_token = get_next_token(source);
        else {
            record_parse_error("Erreur: ']' attendu à la fin du tableau.");
        }
        return array_node;
    } else if (tok.type == TOK_LPAREN) {
        // Vérifier si c'est une lambda fléchée : (m) => ... ou (a, b) => { ... }
        const char* saved_src = *source;
        Token saved_tok = current_token;
        int is_arrow = 0;
        char params[16][64];
        int param_count = 0;

        current_token = get_next_token(source); // eat '('
        int valid_params = 1;
        while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
            if (current_token.type == TOK_IDENTIFIER && param_count < 16) {
                snprintf(params[param_count++], 64, "%.63s", current_token.value);
                current_token = get_next_token(source);
                if (current_token.type == TOK_COMMA) {
                    current_token = get_next_token(source);
                } else if (current_token.type != TOK_RPAREN) {
                    valid_params = 0;
                    break;
                }
            } else {
                valid_params = 0;
                break;
            }
        }
        if (valid_params && current_token.type == TOK_RPAREN) {
            current_token = get_next_token(source); // eat ')'
            if (current_token.type == TOK_FAT_ARROW) {
                is_arrow = 1;
            }
        }

        if (is_arrow) {
            current_token = get_next_token(source); // eat '=>'
            Node* lam = create_node(NODE_LAMBDA, "lambda", 0);
            for (int i = 0; i < param_count; i++) {
                add_child(lam, create_node(NODE_ARG, params[i], 0));
            }
            if (current_token.type == TOK_LBRACE) {
                lam->block = parse_block(source);
            } else {
                lam->block = parse_expression(source);
            }
            return lam;
        }

        // Sinon restaurer et parser une expression parenthésée ou un tuple (a, b, ...)
        *source = saved_src;
        current_token = saved_tok;
        current_token = get_next_token(source); // eat '('
        Node* node = parse_expression(source);
        if (current_token.type == TOK_COMMA) {
            Node* tup = create_node(NODE_ARRAY, "tuple", 0);
            if (node) add_child(tup, node);
            while (current_token.type == TOK_COMMA) {
                current_token = get_next_token(source);
                if (current_token.type == TOK_RPAREN) break;
                Node* elem = parse_expression(source);
                if (elem) add_child(tup, elem);
            }
            node = tup;
        }
        if (current_token.type == TOK_RPAREN) {
            current_token = get_next_token(source);
        } else {
            record_parse_error("Erreur: ')' attendu.");
        }
        return node;
    }
    char errbuf[512];
    snprintf(errbuf, sizeof(errbuf), "Erreur de parsing: expression attendue, reçu %d ('%s')", tok.type, tok.value);
    record_parse_error(errbuf);
    return NULL;
}

Node* parse_postfix(const char** source) {
    Node* expr = parse_primary(source);
    while (expr != NULL) {
        if (current_token.type == TOK_DOT || current_token.type == TOK_COLON_COLON) {
            int is_path_sep = (current_token.type == TOK_COLON_COLON);
            current_token = get_next_token(source); // eat '.' ou '::'
            if (current_token.type != TOK_IDENTIFIER &&
                !(current_token.value[0] != '\0' && (isalpha((unsigned char)current_token.value[0]) || current_token.value[0] == '_'))) {
                char errbuf[512];
                snprintf(errbuf, sizeof(errbuf), "Erreur de parsing: identifiant attendu après '%s', reçu %d ('%s')",
                         is_path_sep ? "::" : ".", current_token.type, current_token.value);
                record_parse_error(errbuf);
                return NULL;
            }
            char mem_name[256];
            snprintf(mem_name, sizeof(mem_name), "%.255s", current_token.value);
            current_token = get_next_token(source);
            if (expr->type == NODE_IDENTIFIER && expr->name && current_token.type != TOK_LPAREN) {
                char qenum[128];
                snprintf(qenum, sizeof(qenum), "%.60s.%.60s", expr->name, mem_name);
                int ev = 0;
                if (bu_find_const(qenum, &ev, NULL) == 1) {
                    expr = create_node(NODE_ARG, qenum, ev);
                    continue;
                }
                if (is_path_sep) {
                    // Variante d'enum ou constante associée : Type::VARIANT / f64::MAX
                    unsigned int h = 2166136261u;
                    for (const char* p = qenum; *p; p++) {
                        h ^= (unsigned char)*p;
                        h *= 16777619u;
                    }
                    expr = create_node(NODE_ARG, qenum, (int)(h & 0x7FFFu));
                    continue;
                }
            }
            Node* member_node = create_node(NODE_MEMBER, mem_name, 0);
            add_child(member_node, expr);
            expr = member_node;
        } else if (current_token.type == TOK_LBRACKET) {
            current_token = get_next_token(source); // eat '['
            Node* index_expr = parse_expression(source);
            if (current_token.type == TOK_RBRACKET) {
                current_token = get_next_token(source);
            } else {
                record_parse_error("Erreur de parsing: ']' attendu.");
            }
            if (expr->type == NODE_IDENTIFIER) {
                Node* index_node = create_node(NODE_INDEX, expr->name, 0);
                if (index_expr) add_child(index_node, index_expr);
                expr = index_node;
            } else {
                Node* index_node = create_node(NODE_INDEX, "[]", 0);
                add_child(index_node, expr);
                if (index_expr) add_child(index_node, index_expr);
                expr = index_node;
            }
        } else if (current_token.type == TOK_LPAREN) {
            char call_name[256] = "anonymous";
            Node* call_node = NULL;
            if (build_qualified_name(expr, call_name, sizeof(call_name))) {
                call_node = create_node(NODE_CALL, call_name, 0);
            } else if (expr->type == NODE_MEMBER && expr->child_count == 1 && expr->name) {
                // Appel de méthode chaîné ex: Compiler.analyze(fixed_code).has_errors()
                snprintf(call_name, sizeof(call_name), "@%s", expr->name);
                call_node = create_node(NODE_CALL, call_name, 0);
                add_child(call_node, expr->children[0]);
            } else {
                call_node = create_node(NODE_CALL, call_name, 0);
            }
            current_token = get_next_token(source); // eat '('
            while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
                // Support des arguments nommés : placeholder: "...", icon: "Micro", action: Audio.capture
                Node* arg_expr = NULL;
                if (current_token.type == TOK_IDENTIFIER) {
                    const char* saved_s = *source;
                    Token saved_t = current_token;
                    Token next_t = get_next_token(source);
                    if (next_t.type == TOK_COLON) {
                        current_token = get_next_token(source); // eat ':'
                        Node* val = parse_expression(source);
                        arg_expr = create_node(NODE_PROP, saved_t.value, 0);
                        if (val) add_child(arg_expr, val);
                    } else {
                        *source = saved_s;
                        current_token = saved_t;
                        arg_expr = parse_expression(source);
                    }
                } else {
                    arg_expr = parse_expression(source);
                }
                if (arg_expr) add_child(call_node, arg_expr);
                
                if (current_token.type == TOK_COMMA) {
                    current_token = get_next_token(source);
                } else if (current_token.type != TOK_RPAREN) {
                    char errbuf[512];
                    snprintf(errbuf, sizeof(errbuf), "Erreur: Virgule attendue dans l'appel de fonction '%s'.", call_name);
                    record_parse_error(errbuf);
                    break;
                }
            }
            if (current_token.type == TOK_RPAREN) {
                current_token = get_next_token(source);
            } else {
                char errbuf[512];
                snprintf(errbuf, sizeof(errbuf), "Erreur: ')' attendu dans l'appel de fonction '%s'.", call_name);
                record_parse_error(errbuf);
            }
            expr = call_node;
        } else if (!in_condition_expr && current_token.type == TOK_LBRACE &&
                   (expr->type == NODE_CALL ||
                    (expr->type == NODE_IDENTIFIER && expr->name && isupper((unsigned char)expr->name[0])))) {
            // Bloc enfant UI ou littéral struct : Panel("Explorer") { ... }, PromptAST { ... }
            Node* ui_blk = parse_ui_block(source);
            if (expr->type == NODE_IDENTIFIER) {
                // Injecter automatiquement les champs tableaux fixes [N]T non précisés dans le littéral struct
                if (ui_blk && expr->name) {
                    for (int r = 0; r < bu_record_count; r++) {
                        if (strcmp(bu_records[r].name, expr->name) == 0) {
                            for (int f = 0; f < bu_records[r].field_count; f++) {
                                if (bu_records[r].field_arr_len[f] <= 0) continue;
                                int present = 0;
                                for (int c = 0; c < ui_blk->child_count; c++) {
                                    if (ui_blk->children[c]->type == NODE_PROP && ui_blk->children[c]->name &&
                                        strcmp(ui_blk->children[c]->name, bu_records[r].fields[f]) == 0) {
                                        present = 1;
                                        break;
                                    }
                                }
                                if (!present) {
                                    Node* prop = create_node(NODE_PROP, bu_records[r].fields[f], 0);
                                    Node* alloc = create_node(NODE_CALL, "VM.ALLOC_ZERO_ARRAY", 0);
                                    add_child(alloc, create_node(NODE_ARG, "len", bu_records[r].field_arr_len[f]));
                                    add_child(prop, alloc);
                                    add_child(ui_blk, prop);
                                }
                            }
                            break;
                        }
                    }
                }
                Node* wcall = create_node(NODE_CALL, expr->name, 0);
                wcall->block = ui_blk;
                expr = wcall;
            } else {
                expr->block = ui_blk;
            }
        } else if (current_token.type == TOK_QUESTION) {
            // Distinguer '?' postfixe (try-propagation) de l'opérateur ternaire (cond ? a : b)
            const char* saved_q = *source;
            Token nxt_q = get_next_token(source);
            int is_postfix_try = nxt_q.preceded_by_newline ||
                                 nxt_q.type == TOK_SEMICOLON || nxt_q.type == TOK_RPAREN ||
                                 nxt_q.type == TOK_COMMA || nxt_q.type == TOK_RBRACE ||
                                 nxt_q.type == TOK_RBRACKET || nxt_q.type == TOK_DOT ||
                                 nxt_q.type == TOK_COLON_COLON || nxt_q.type == TOK_QUESTION ||
                                 nxt_q.type == TOK_AND_AND || nxt_q.type == TOK_OR_OR ||
                                 nxt_q.type == TOK_EQ || nxt_q.type == TOK_NEQ ||
                                 nxt_q.type == TOK_LT || nxt_q.type == TOK_LE ||
                                 nxt_q.type == TOK_GT || nxt_q.type == TOK_GE ||
                                 nxt_q.type == TOK_PLUS || nxt_q.type == TOKEN_ASTERISK ||
                                 nxt_q.type == TOK_SLASH || nxt_q.type == TOK_PERCENT ||
                                 nxt_q.type == TOK_PIPE || nxt_q.type == TOK_AMP ||
                                 nxt_q.type == TOK_CARET || nxt_q.type == TOK_SHL ||
                                 nxt_q.type == TOK_SHR || nxt_q.type == TOK_DOT_DOT ||
                                 nxt_q.type == TOK_EOF;
            if (is_postfix_try) {
                current_token = nxt_q;
                Node* prop = create_node(NODE_TRY_PROP, "?", 0);
                add_child(prop, expr);
                expr = prop;
            } else {
                // Laisser '?' à parse_expression pour l'opérateur ternaire cond ? a : b
                *source = saved_q;
                break;
            }
        } else {
            break;
        }
    }
    return expr;
}

Node* parse_unary(const char** source) {
    if (current_token.type == TOK_BANG || current_token.type == TOK_MINUS || current_token.type == TOK_TILDE) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* operand = parse_unary(source);
        Node* node = create_node(NODE_UNARY, op.value, op.type);
        if (operand) add_child(node, operand);
        return node;
    }
    if (current_token.type == TOKEN_ASTERISK || current_token.type == TOK_AMP) {
        TokenType ut = current_token.type;
        current_token = get_next_token(source);
        if (ut == TOK_AMP && current_token.type == TOK_MUT) {
            current_token = get_next_token(source);
        }
        Node* operand = parse_unary(source);
        if (ut == TOKEN_ASTERISK && operand) {
            Node* call = create_node(NODE_CALL, "PTR.READ64", 0);
            add_child(call, operand);
            add_child(call, create_node(NODE_ARG, "0", 0));
            return call;
        }
        if (ut == TOK_AMP && operand) {
            Node* addr = create_node(NODE_ADDR, "&", 0);
            add_child(addr, operand);
            return addr;
        }
        return operand;
    }
    return parse_postfix(source);
}

static Node* parse_cast(const char** source) {
    Node* expr = parse_unary(source);
    while (expr && current_token.type == TOK_IDENTIFIER && strcmp(current_token.value, "as") == 0) {
        current_token = get_next_token(source); // mange 'as'
        if (current_token.type != TOK_IDENTIFIER && current_token.type != TOKEN_ASTERISK &&
            current_token.type != TOK_AMP && current_token.type != TOK_LBRACKET &&
            current_token.type != TOK_FN && current_token.type != TOK_TYPE) {
            record_parse_error("Erreur de parsing: type attendu après 'as', reçu '%s'.", current_token.value);
            break;
        }
        int cast_kind = 0; // 1 = int, 2 = float, 3 = ptr<f32>
        if (current_token.type == TOK_IDENTIFIER) {
            if (strcmp(current_token.value, "i32") == 0 || strcmp(current_token.value, "i64") == 0 ||
                strcmp(current_token.value, "u8") == 0 || strcmp(current_token.value, "u16") == 0 ||
                strcmp(current_token.value, "u32") == 0 || strcmp(current_token.value, "u64") == 0 ||
                strcmp(current_token.value, "int") == 0) {
                cast_kind = 1;
            } else if (strcmp(current_token.value, "f32") == 0 || strcmp(current_token.value, "f64") == 0) {
                cast_kind = 2;
            } else if (strcmp(current_token.value, "ptr") == 0) {
                const char* saved_s = *source;
                Token saved_t = current_token;
                Token t1 = get_next_token(source);
                if (t1.type == TOK_LT) {
                    Token t2 = get_next_token(source);
                    if (t2.type == TOK_IDENTIFIER &&
                        (strcmp(t2.value, "f32") == 0 || strcmp(t2.value, "f64") == 0)) {
                        cast_kind = 3;
                    }
                }
                *source = saved_s;
                current_token = saved_t;
            }
        } else if (current_token.type == TOKEN_ASTERISK) {
            const char* saved_s = *source;
            Token saved_t = current_token;
            Token t1 = get_next_token(source);
            if (t1.type == TOK_IDENTIFIER &&
                (strcmp(t1.value, "f32") == 0 || strcmp(t1.value, "f64") == 0)) {
                cast_kind = 3;
            }
            *source = saved_s;
            current_token = saved_t;
        }
        skip_type_annotation(source);
        if (cast_kind > 0) {
            Node* cnode = create_node(NODE_CAST, "as", cast_kind);
            add_child(cnode, expr);
            expr = cnode;
        }
    }
    return expr;
}

Node* parse_multiplicative(const char** source) {
    Node* expr = parse_cast(source);
    while ((current_token.type == TOKEN_ASTERISK && !current_token.preceded_by_newline) ||
           current_token.type == TOK_SLASH ||
           current_token.type == TOK_PERCENT) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* right = parse_cast(source);
        
        Node* node = create_node(NODE_BINARY, op.value, op.type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

Node* parse_additive(const char** source) {
    Node* expr = parse_multiplicative(source);
    while (current_token.type == TOK_PLUS || current_token.type == TOK_MINUS) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* right = parse_multiplicative(source);
        
        Node* node = create_node(NODE_BINARY, op.value, op.type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

Node* parse_shift(const char** source) {
    Node* expr = parse_additive(source);
    while (current_token.type == TOK_SHL || current_token.type == TOK_SHR) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* right = parse_additive(source);
        Node* node = create_node(NODE_BINARY, op.value, op.type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

Node* parse_bitwise_and(const char** source) {
    Node* expr = parse_shift(source);
    while (current_token.type == TOK_AMP) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* right = parse_shift(source);
        Node* node = create_node(NODE_BINARY, op.value, op.type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

Node* parse_bitwise_xor(const char** source) {
    Node* expr = parse_bitwise_and(source);
    while (current_token.type == TOK_CARET) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* right = parse_bitwise_and(source);
        Node* node = create_node(NODE_BINARY, op.value, op.type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

Node* parse_bitwise_or(const char** source) {
    Node* expr = parse_bitwise_xor(source);
    while (current_token.type == TOK_PIPE) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* right = parse_bitwise_xor(source);
        Node* node = create_node(NODE_BINARY, op.value, op.type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

Node* parse_relational(const char** source) {
    Node* expr = parse_bitwise_or(source);
    while (current_token.type == TOK_LT || current_token.type == TOK_GT ||
           current_token.type == TOK_LE || current_token.type == TOK_GE ||
           current_token.type == TOK_EQ || current_token.type == TOK_NEQ) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* right = parse_bitwise_or(source);
        
        Node* node = create_node(NODE_BINARY, op.value, op.type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

Node* parse_logical_and(const char** source) {
    Node* expr = parse_relational(source);
    while (current_token.type == TOK_AND_AND) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* right = parse_relational(source);
        Node* node = create_node(NODE_BINARY, op.value, op.type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

Node* parse_logical_or(const char** source) {
    Node* expr = parse_logical_and(source);
    while (current_token.type == TOK_OR_OR) {
        Token op = current_token;
        current_token = get_next_token(source);
        Node* right = parse_logical_and(source);
        Node* node = create_node(NODE_BINARY, op.value, op.type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

Node* parse_range(const char** source) {
    Node* expr = parse_logical_or(source);
    if (expr && current_token.type == TOK_DOT_DOT) {
        current_token = get_next_token(source); // eat '..'
        Node* end_expr = parse_logical_or(source);
        Node* range_node = create_node(NODE_ARRAY, "range", 0);
        add_child(range_node, expr);
        if (end_expr) add_child(range_node, end_expr);
        return range_node;
    }
    return expr;
}

Node* parse_expression(const char** source) {
    Node* expr = parse_range(source);
    if (expr && current_token.type == TOK_QUESTION) {
        current_token = get_next_token(source); // eat '?'
        Node* then_e = parse_expression(source);
        if (current_token.type == TOK_COLON) {
            current_token = get_next_token(source); // eat ':'
            Node* else_e = parse_expression(source);
            Node* ifn = create_node(NODE_IF, "if_expr", 0);
            ifn->condition = expr;
            Node* tb = create_node(NODE_BLOCK, "then_expr", 0);
            if (then_e) add_child(tb, then_e);
            Node* eb = create_node(NODE_BLOCK, "else_expr", 0);
            if (else_e) add_child(eb, else_e);
            ifn->block = tb;
            ifn->else_block = eb;
            return ifn;
        }
        Node* prop = create_node(NODE_TRY_PROP, "?", 0);
        add_child(prop, expr);
        return prop;
    }
    return expr;
}

static Node* parse_block(const char** source) {
    if (current_token.type != TOK_LBRACE) {
        record_parse_error("Erreur de parsing: '{' attendu, reçu %d ('%s')",
               current_token.type, current_token.value);
        return NULL;
    }
    Node* block = create_node(NODE_BLOCK, "block", 0);
    current_token = get_next_token(source); // mange '{'
    while (current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
        Node* stmt = parse_statement(source);
        if (stmt) add_child(block, stmt);
    }
    if (current_token.type == TOK_RBRACE) {
        current_token = get_next_token(source); // mange '}'
    } else {
        record_parse_error("Erreur de parsing: '}' attendu.");
    }
    return block;
}

// Les alias suivent la numérotation des registres x86-64.
static int asm_register(Token token) {
    static const char* const names[] = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"
    };
    if (token.type != TOK_IDENTIFIER) return -1;
    for (int i = 0; i < 8; ++i)
        if (!strcasecmp(token.value, names[i])) return i;
    const char* r = token.value;
    if (r[0] != 'R' && r[0] != 'r') return -1;
    if (r[1] >= '0' && r[1] <= '9' && !r[2]) return r[1] - '0';
    if (r[1] == '1' && r[2] >= '0' && r[2] <= '5' && !r[3]) return 10 + r[2] - '0';
    return -1;
}

static Node* parse_asm_block(const char** source) {
    current_token = get_next_token(source); // mange 'asm' ou '@asm'
    if (current_token.type == TOK_LPAREN) {
        // Appel inline @asm("syscall_open", arg1, arg2, ...)
        Node* call = create_node(NODE_CALL, "SYSCALL.ASM", 0);
        current_token = get_next_token(source); // mange '('
        while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
            Node* arg = parse_expression(source);
            if (arg) add_child(call, arg);
            if (current_token.type == TOK_COMMA) {
                current_token = get_next_token(source);
            } else {
                break;
            }
        }
        if (current_token.type == TOK_RPAREN) {
            current_token = get_next_token(source); // mange ')'
        } else {
            record_parse_error("Erreur: ')' attendu dans @asm(...).");
        }
        return call;
    }
    Node* blk = create_node(NODE_BLOCK, "asm_block", 0);
    if (current_token.type != TOK_LBRACE) return blk;
    current_token = get_next_token(source); // mange '{'
    while (current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
        if (current_token.type == TOK_SEMICOLON) {
            current_token = get_next_token(source);
            continue;
        }
        if (current_token.type == TOK_IDENTIFIER && !strcasecmp(current_token.value, "syscall")) {
            add_child(blk, create_node(NODE_CALL, "SILICON.SYSCALL", 0));
            current_token = get_next_token(source);
            continue;
        }
        static const char* const ops[] = {"MOV", "ADD", "SUB", "MUL", "DIV"};
        const char* op = NULL;
        if (current_token.type == TOK_IDENTIFIER) {
            for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); ++i)
                if (!strcasecmp(current_token.value, ops[i])) op = ops[i];
        }
        if (op) {
            char opname[32];
            snprintf(opname, sizeof(opname), "SILICON.%s", op);
            current_token = get_next_token(source);
            int dst_r = asm_register(current_token);
            if (dst_r < 0) {
                record_parse_error("Registre asm invalide : %s", current_token.value);
                break;
            }
            current_token = get_next_token(source);
            if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
            int src_r = asm_register(current_token);
            Node* src_val;
            if (src_r >= 0 && !strcmp(op, "MOV")) {
                strcpy(opname, "SILICON.COPY");
                src_val = create_node(NODE_ARG, "reg", src_r);
                current_token = get_next_token(source);
            } else {
                src_val = parse_expression(source);
            }
            Node* call = create_node(NODE_CALL, opname, 0);
            add_child(call, create_node(NODE_ARG, "reg", dst_r));
            if (src_val) add_child(call, src_val);
            add_child(blk, call);
            if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
            continue;
        }
        // Autres instructions asm (x86/VM) : consommer jusqu'à ';' ou '}'
        current_token = get_next_token(source);
    }
    if (current_token.type == TOK_RBRACE) current_token = get_next_token(source);
    return blk;
}

static Node* parse_match_impl(const char** source, int as_expr) {
    current_token = get_next_token(source); // mange 'match'
    int prev_cond = in_condition_expr;
    in_condition_expr = 1;
    Node* scrut = parse_expression(source);
    in_condition_expr = prev_cond;
    Node* wrap = create_node(NODE_BLOCK, as_expr ? "match_expr" : "match_block", 0);
    Node* let_tmp = create_node(NODE_LET, "__phx_match", 0);
    if (scrut) add_child(let_tmp, scrut);
    add_child(wrap, let_tmp);

    if (current_token.type != TOK_LBRACE) return wrap;
    current_token = get_next_token(source); // mange '{'

    Node* root_if = NULL;
    Node* tail_if = NULL;
    char guard_binds[16][64];
    int guard_bind_count = 0;
    while (current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
        if (current_token.type == TOK_CASE) current_token = get_next_token(source);
        int is_default = 0;
        Node* cond_expr = NULL;
        char bind_vars[8][64];
        int bind_count = 0;
        if (current_token.type == TOK_IDENTIFIER &&
            (strcmp(current_token.value, "_") == 0 || strcmp(current_token.value, "default") == 0)) {
            is_default = 1;
            current_token = get_next_token(source);
        } else {
            // Support motifs multiples séparés par '|', plages 'a'..'z', et déstructuration Ok(v)/Err(e)/Some(x)
            for (;;) {
                Node* sub_cmp = NULL;
                int matched_variant = 0;
                if (current_token.type == TOK_IDENTIFIER) {
                    const char* saved_s = *source;
                    Token saved_t = current_token;
                    Token nxt = get_next_token(source);
                    if (nxt.type == TOK_LPAREN) {
                        char vname[64];
                        snprintf(vname, sizeof(vname), "%.63s", saved_t.value);
                        current_token = get_next_token(source); // premier token après '('
                        int ok_binds = 1;
                        int start_bc = bind_count;
                        while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
                            if (is_ident_like_token(current_token.type)) {
                                if (strcmp(current_token.value, "_") != 0 && bind_count < 8) {
                                    snprintf(bind_vars[bind_count++], 64, "%.63s", current_token.value);
                                }
                                current_token = get_next_token(source);
                                if (current_token.type == TOK_COMMA) {
                                    current_token = get_next_token(source);
                                } else if (current_token.type != TOK_RPAREN) {
                                    ok_binds = 0;
                                    break;
                                }
                            } else {
                                ok_binds = 0;
                                break;
                            }
                        }
                        if (ok_binds && current_token.type == TOK_RPAREN) {
                            current_token = get_next_token(source); // eat ')'
                            matched_variant = 1;
                            if (strcmp(vname, "Ok") == 0) {
                                sub_cmp = create_node(NODE_BINARY, ">=", TOK_GE);
                                add_child(sub_cmp, create_node(NODE_IDENTIFIER, "__phx_match", 0));
                                add_child(sub_cmp, create_node(NODE_ARG, "0", 0));
                            } else if (strcmp(vname, "Err") == 0) {
                                sub_cmp = create_node(NODE_BINARY, "<", TOK_LT);
                                add_child(sub_cmp, create_node(NODE_IDENTIFIER, "__phx_match", 0));
                                add_child(sub_cmp, create_node(NODE_ARG, "0", 0));
                            } else {
                                sub_cmp = create_node(NODE_BINARY, "!=", TOK_NEQ);
                                add_child(sub_cmp, create_node(NODE_IDENTIFIER, "__phx_match", 0));
                                add_child(sub_cmp, create_node(NODE_ARG, "0", 0));
                            }
                        } else {
                            bind_count = start_bc;
                            *source = saved_s;
                            current_token = saved_t;
                        }
                    } else if (strcmp(saved_t.value, "None") == 0 && nxt.type != TOK_DOT && nxt.type != TOK_DOT_DOT) {
                        matched_variant = 1;
                        current_token = nxt;
                        sub_cmp = create_node(NODE_BINARY, "==", TOK_EQ);
                        add_child(sub_cmp, create_node(NODE_IDENTIFIER, "__phx_match", 0));
                        add_child(sub_cmp, create_node(NODE_ARG, "0", 0));
                    } else if (nxt.type == TOK_IF) {
                        // Liaison avec garde : s if s < 1024 => ...
                        matched_variant = 1;
                        if (strcmp(saved_t.value, "_") != 0 && bind_count < 8) {
                            snprintf(bind_vars[bind_count++], 64, "%.63s", saved_t.value);
                        }
                        current_token = nxt;
                        sub_cmp = create_node(NODE_ARG, "true", 1);
                    } else {
                        *source = saved_s;
                        current_token = saved_t;
                    }
                }
                if (!matched_variant) {
                    Node* lo = parse_additive(source);
                    if (current_token.type == TOK_DOT_DOT) {
                        current_token = get_next_token(source); // eat '..'
                        Node* hi = parse_additive(source);
                        Node* ge = create_node(NODE_BINARY, ">=", TOK_GE);
                        add_child(ge, create_node(NODE_IDENTIFIER, "__phx_match", 0));
                        add_child(ge, lo ? lo : create_node(NODE_ARG, "0", 0));
                        Node* le = create_node(NODE_BINARY, "<=", TOK_LE);
                        add_child(le, create_node(NODE_IDENTIFIER, "__phx_match", 0));
                        add_child(le, hi ? hi : create_node(NODE_ARG, "0", 0));
                        sub_cmp = create_node(NODE_BINARY, "&&", TOK_AND_AND);
                        add_child(sub_cmp, ge);
                        add_child(sub_cmp, le);
                    } else {
                        sub_cmp = create_node(NODE_BINARY, "==", TOK_EQ);
                        add_child(sub_cmp, create_node(NODE_IDENTIFIER, "__phx_match", 0));
                        add_child(sub_cmp, lo ? lo : create_node(NODE_ARG, "0", 0));
                    }
                }
                if (!cond_expr) {
                    cond_expr = sub_cmp;
                } else {
                    Node* orn = create_node(NODE_BINARY, "||", TOK_OR_OR);
                    add_child(orn, cond_expr);
                    add_child(orn, sub_cmp);
                    cond_expr = orn;
                }
                if (current_token.type == TOK_PIPE) {
                    current_token = get_next_token(source);
                } else {
                    break;
                }
            }
        }
        if (current_token.type == TOK_IF) {
            // Garde de branche match : pat if guard_expr => body
            current_token = get_next_token(source); // mange 'if'
            for (int b = 0; b < bind_count; b++) {
                int already = 0;
                for (int g = 0; g < guard_bind_count; g++) {
                    if (strcmp(guard_binds[g], bind_vars[b]) == 0) { already = 1; break; }
                }
                if (!already && guard_bind_count < 16) {
                    snprintf(guard_binds[guard_bind_count++], 64, "%.63s", bind_vars[b]);
                    Node* glet = create_node(NODE_LET, bind_vars[b], 0);
                    add_child(glet, create_node(NODE_IDENTIFIER, "__phx_match", 0));
                    add_child(wrap, glet);
                }
            }
            int prev_cond = in_condition_expr;
            in_condition_expr = 1;
            Node* guard = parse_expression(source);
            in_condition_expr = prev_cond;
            is_default = 0;
            if (guard) {
                if (!cond_expr || (cond_expr->type == NODE_ARG && cond_expr->value == 1)) {
                    cond_expr = guard;
                } else {
                    Node* andn = create_node(NODE_BINARY, "&&", TOK_AND_AND);
                    add_child(andn, cond_expr);
                    add_child(andn, guard);
                    cond_expr = andn;
                }
            }
        }
        if (current_token.type == TOK_ARROW || current_token.type == TOK_FAT_ARROW) {
            current_token = get_next_token(source);
        }
        Node* body = NULL;
        if (current_token.type == TOK_LBRACE) {
            body = parse_block(source);
        } else {
            body = create_node(NODE_BLOCK, "case_body", 0);
            Node* st = as_expr ? parse_expression(source) : parse_statement(source);
            if (st) add_child(body, st);
        }
        if (bind_count > 0) {
            Node* bwrap = create_node(NODE_BLOCK, "match_bind", 0);
            for (int b = 0; b < bind_count; b++) {
                Node* blet = create_node(NODE_LET, bind_vars[b], 0);
                add_child(blet, create_node(NODE_IDENTIFIER, "__phx_match", 0));
                add_child(bwrap, blet);
            }
            if (body) add_child(bwrap, body);
            body = bwrap;
        }
        if (current_token.type == TOK_COMMA || current_token.type == TOK_SEMICOLON) {
            current_token = get_next_token(source);
        }
        if (is_default) {
            if (tail_if) tail_if->else_block = body;
            else add_child(wrap, body);
        } else {
            Node* ifn = create_node(NODE_IF, as_expr ? "if_expr" : "match_case", 0);
            ifn->condition = cond_expr;
            ifn->block = body;
            if (!root_if) { root_if = ifn; tail_if = ifn; }
            else {
                Node* eb = create_node(NODE_BLOCK, "else_chain", 0);
                add_child(eb, ifn);
                tail_if->else_block = eb;
                tail_if = ifn;
            }
        }
    }
    if (current_token.type == TOK_RBRACE) current_token = get_next_token(source);
    if (root_if) add_child(wrap, root_if);
    return wrap;
}

static Node* parse_match_stmt(const char** source) {
    return parse_match_impl(source, 0);
}

static Node* parse_assign_or_update(Node* expr, const char** source) {
    if (!expr) return NULL;
    if (current_token.type == TOK_ASSIGN) {
        current_token = get_next_token(source);
        Node* assign_node = create_node(NODE_ASSIGN, "=", 0);
        add_child(assign_node, expr);
        Node* rhs = parse_expression(source);
        if (rhs) add_child(assign_node, rhs);
        return assign_node;
    }
    if (current_token.type == TOK_PLUS_PLUS || current_token.type == TOK_MINUS_MINUS) {
        int is_inc = (current_token.type == TOK_PLUS_PLUS);
        current_token = get_next_token(source);
        Node* bin = create_node(NODE_BINARY, is_inc ? "+" : "-", is_inc ? TOK_PLUS : TOK_MINUS);
        add_child(bin, clone_node(expr));
        add_child(bin, create_node(NODE_ARG, "1", 1));
        Node* assign_node = create_node(NODE_ASSIGN, "=", 0);
        add_child(assign_node, expr);
        add_child(assign_node, bin);
        return assign_node;
    }
    if (current_token.type == TOK_PLUS_EQ || current_token.type == TOK_MINUS_EQ ||
        current_token.type == TOK_STAR_EQ || current_token.type == TOK_SLASH_EQ) {
        TokenType ctok = current_token.type;
        current_token = get_next_token(source);
        Node* rhs = parse_expression(source);
        TokenType op_t = (ctok == TOK_PLUS_EQ) ? TOK_PLUS
                       : (ctok == TOK_MINUS_EQ) ? TOK_MINUS
                       : (ctok == TOK_STAR_EQ) ? TOKEN_ASTERISK : TOK_SLASH;
        const char* op_s = (ctok == TOK_PLUS_EQ) ? "+"
                         : (ctok == TOK_MINUS_EQ) ? "-"
                         : (ctok == TOK_STAR_EQ) ? "*" : "/";
        Node* bin = create_node(NODE_BINARY, op_s, op_t);
        add_child(bin, clone_node(expr));
        if (rhs) add_child(bin, rhs);
        Node* assign_node = create_node(NODE_ASSIGN, "=", 0);
        add_child(assign_node, expr);
        add_child(assign_node, bin);
        return assign_node;
    }
    return expr;
}

static Node* parse_for_stmt(const char** source) {
    current_token = get_next_token(source); // eat 'for'
    Node* wrap = create_node(NODE_BLOCK, "for_loop", 0);

    if (current_token.type == TOK_LPAREN) {
        current_token = get_next_token(source); // eat '('

        // Détecter :
        // (a) foreach parenthésé : for (let dep in deps) ou for (dep in deps)
        // (b) destructuration tuple : for (i, chunk) in chunks.enumerate()
        const char* saved_s = *source;
        Token saved_t = current_token;
        int is_foreach = 0;
        int is_tuple_foreach = 0;
        char fe_vars[8][64];
        int fe_var_count = 0;
        if (current_token.type == TOK_LET || current_token.type == TOK_MUT) {
            current_token = get_next_token(source);
        }
        if (current_token.type == TOK_IDENTIFIER) {
            snprintf(fe_vars[fe_var_count++], 64, "%.63s", current_token.value);
            Token nxt = get_next_token(source);
            if (nxt.type == TOK_IN) {
                is_foreach = 1;
                current_token = get_next_token(source); // après 'in'
            } else if (nxt.type == TOK_COMMA) {
                int ok_tup = 1;
                Token cur = get_next_token(source);
                while (cur.type != TOK_RPAREN && cur.type != TOK_EOF) {
                    if (cur.type == TOK_IDENTIFIER && fe_var_count < 8) {
                        snprintf(fe_vars[fe_var_count++], 64, "%.63s", cur.value);
                        cur = get_next_token(source);
                        if (cur.type == TOK_COMMA) cur = get_next_token(source);
                        else if (cur.type != TOK_RPAREN) { ok_tup = 0; break; }
                    } else {
                        ok_tup = 0;
                        break;
                    }
                }
                if (ok_tup && cur.type == TOK_RPAREN) {
                    Token after_rp = get_next_token(source);
                    if (after_rp.type == TOK_IN) {
                        is_tuple_foreach = 1;
                        current_token = get_next_token(source); // après 'in'
                    }
                }
            }
        }

        if (is_foreach || is_tuple_foreach) {
            int prev_cond = in_condition_expr;
            in_condition_expr = 1;
            Node* iter_expr = parse_expression(source);
            in_condition_expr = prev_cond;
            if (is_foreach && current_token.type == TOK_RPAREN) current_token = get_next_token(source);
            Node* body = (current_token.type == TOK_LBRACE) ? parse_block(source) : create_node(NODE_BLOCK, "for_body", 0);
            Node* iter_let = create_node(NODE_LET, "__phx_iter", 0);
            add_child(iter_let, iter_expr ? iter_expr : create_node(NODE_ARG, "0", 0));
            add_child(wrap, iter_let);
            for (int vi = 0; vi < fe_var_count; vi++) {
                Node* init_let = create_node(NODE_LET, fe_vars[vi], 0);
                Node* idxn = create_node(NODE_INDEX, "[]", 0);
                add_child(idxn, create_node(NODE_IDENTIFIER, "__phx_iter", 0));
                add_child(idxn, create_node(NODE_ARG, "0", vi));
                add_child(init_let, idxn);
                add_child(wrap, init_let);
            }
            Node* wnode = create_node(NODE_WHILE, "foreach_while", 0);
            wnode->condition = create_node(NODE_ARG, "false", 0);
            wnode->block = body;
            add_child(wrap, wnode);
            return wrap;
        }

        // Restaurer pour la forme C classique : for (init; cond; step) { body }
        *source = saved_s;
        current_token = saved_t;
        Node* init_stmt = NULL;
        if (current_token.type != TOK_SEMICOLON) {
            init_stmt = parse_statement(source);
        } else {
            current_token = get_next_token(source); // eat ';'
        }
        if (init_stmt) add_child(wrap, init_stmt);

        Node* cond = NULL;
        if (current_token.type != TOK_SEMICOLON) {
            cond = parse_expression(source);
        } else {
            cond = create_node(NODE_ARG, "true", 1);
        }
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);

        Node* step_stmt = NULL;
        if (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
            Node* s_expr = parse_expression(source);
            step_stmt = parse_assign_or_update(s_expr, source);
        }
        if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);

        Node* body = NULL;
        if (current_token.type == TOK_LBRACE) {
            body = parse_block(source);
        } else {
            body = create_node(NODE_BLOCK, "for_body", 0);
            Node* st = parse_statement(source);
            if (st) add_child(body, st);
        }
        if (step_stmt && body) add_child(body, step_stmt);

        Node* wnode = create_node(NODE_WHILE, "for_while", 0);
        wnode->condition = cond ? cond : create_node(NODE_ARG, "true", 1);
        wnode->block = body ? body : create_node(NODE_BLOCK, "empty", 0);
        add_child(wrap, wnode);
        return wrap;
    }

    // Forme intervalle : for ident in start..end { body } ou for ident = start to end { body }
    char vname[64] = "i";
    if (is_ident_like_token(current_token.type)) {
        snprintf(vname, sizeof(vname), "%.63s", current_token.value);
        current_token = get_next_token(source);
    }
    if (current_token.type == TOK_IN || current_token.type == TOK_ASSIGN || current_token.type == TOK_WALRUS) {
        current_token = get_next_token(source);
    }
    int prev_cond = in_condition_expr;
    in_condition_expr = 1;
    Node* start_expr = parse_additive(source);
    Node* end_expr = NULL;
    int inclusive = 0;
    if (current_token.type == TOK_DOT_DOT) {
        current_token = get_next_token(source);
        end_expr = parse_additive(source);
    } else if (current_token.type == TOK_TO ||
               (current_token.type == TOK_IDENTIFIER && strcmp(current_token.value, "to") == 0)) {
        inclusive = 1;
        current_token = get_next_token(source);
        end_expr = parse_additive(source);
    }
    in_condition_expr = prev_cond;
    Node* init_let = create_node(NODE_LET, vname, 0);
    add_child(init_let, start_expr ? start_expr : create_node(NODE_ARG, "0", 0));
    add_child(wrap, init_let);

    Node* body = (current_token.type == TOK_LBRACE) ? parse_block(source) : create_node(NODE_BLOCK, "for_body", 0);
    Node* inc_add = create_node(NODE_BINARY, "+", TOK_PLUS);
    add_child(inc_add, create_node(NODE_IDENTIFIER, vname, 0));
    add_child(inc_add, create_node(NODE_ARG, "1", 1));
    Node* inc_assign = create_node(NODE_ASSIGN, "=", 0);
    add_child(inc_assign, create_node(NODE_IDENTIFIER, vname, 0));
    add_child(inc_assign, inc_add);
    add_child(body, inc_assign);

    Node* cond = create_node(NODE_BINARY, inclusive ? "<=" : "<", inclusive ? TOK_LE : TOK_LT);
    add_child(cond, create_node(NODE_IDENTIFIER, vname, 0));
    add_child(cond, end_expr ? end_expr : create_node(NODE_ARG, "0", 0));

    Node* wnode = create_node(NODE_WHILE, "for_in_while", 0);
    wnode->condition = cond;
    wnode->block = body;
    add_child(wrap, wnode);
    return wrap;
}

Node* parse_statement(const char** source) {
    if (current_token.type == TOK_LET || current_token.type == TOK_MUT ||
        current_token.type == TOK_CONST || current_token.type == TOK_STATIC) {
        int is_const_decl = (current_token.type == TOK_CONST);
        current_token = get_next_token(source); // Mange let / mut / const / static
        if (current_token.type == TOK_MUT) current_token = get_next_token(source); // let mut x ...
        if (!is_ident_like_token(current_token.type)) {
            record_parse_error("Erreur de parsing: nom de variable attendu.");
            return NULL;
        }
        Token var_name = current_token;
        current_token = get_next_token(source);
        
        // Optionnel : types (: *u32, : i64, : String, etc.)
        if (current_token.type == TOK_COLON) {
            current_token = get_next_token(source);
            skip_type_annotation(source);
        }
        
        Node* let_node = create_node(NODE_LET, var_name.value, is_const_decl ? 1 : 0);
        if (current_token.type == TOK_ASSIGN) {
            current_token = get_next_token(source);
            Node* expr = parse_expression(source);
            if (expr) {
                add_child(let_node, expr);
                if (is_const_decl && expr->type == NODE_ARG) {
                    bu_add_const(var_name.value, expr->value);
                } else if (is_const_decl && expr->type == NODE_STRING && expr->name) {
                    bu_add_str_const(var_name.value, expr->name);
                } else if (is_const_decl && expr->type == NODE_UNARY && expr->value == TOK_MINUS &&
                           expr->child_count == 1 && expr->children[0]->type == NODE_ARG) {
                    bu_add_const(var_name.value, -expr->children[0]->value);
                }
            }
        }
        
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
        return let_node;
    } else if (current_token.type == TOK_BREAK || current_token.type == TOK_CONTINUE) {
        int is_brk = (current_token.type == TOK_BREAK);
        current_token = get_next_token(source);
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
        return create_node(is_brk ? NODE_BREAK : NODE_CONTINUE, is_brk ? "break" : "continue", 0);
    } else if (current_token.type == TOK_SEQ || current_token.type == TOK_VEC) {
        // Blocs d'Intention EBNF.md : seq { ... } et vec { ... }
        // Autoriser aussi seq/vec comme variable si suivi d'une affectation/indexation
        const char* saved_s = *source;
        Token saved_t = current_token;
        Token nxt = get_next_token(source);
        *source = saved_s;
        current_token = saved_t;
        if (nxt.type == TOK_ASSIGN || nxt.type == TOK_PLUS_EQ || nxt.type == TOK_MINUS_EQ ||
            nxt.type == TOK_STAR_EQ || nxt.type == TOK_SLASH_EQ || nxt.type == TOK_LBRACKET ||
            nxt.type == TOK_DOT || nxt.type == TOK_LPAREN || nxt.type == TOK_PLUS_PLUS ||
            nxt.type == TOK_MINUS_MINUS) {
            Node* expr = parse_expression(source);
            Node* res = parse_assign_or_update(expr, source);
            if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
            return res;
        }
        current_token = get_next_token(source);
        return parse_block(source);
    } else if (current_token.type == TOK_ASM) {
        // Bloc d'Intention EBNF.md : asm { ... } ou appel @asm("...", args...);
        Node* an = parse_asm_block(source);
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
        return an;
    } else if (current_token.type == TOK_TRY) {
        // EBNF.md : try { ... } catch ident { ... }
        current_token = get_next_token(source);
        Node* try_blk = parse_block(source);
        char catch_var[64] = "_err";
        Node* catch_blk = NULL;
        if (current_token.type == TOK_CATCH) {
            current_token = get_next_token(source);
            if (current_token.type == TOK_IDENTIFIER) {
                snprintf(catch_var, sizeof(catch_var), "%.63s", current_token.value);
                current_token = get_next_token(source);
            }
            if (current_token.type == TOK_LBRACE) {
                catch_blk = parse_block(source);
            }
        }
        Node* tnode = create_node(NODE_TRY, catch_var, 0);
        tnode->block = try_blk;
        tnode->else_block = catch_blk;
        return tnode;
    } else if (current_token.type == TOK_PANIC) {
        // EBNF.md : panic "message";
        current_token = get_next_token(source);
        Node* msg = parse_expression(source);
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
        Node* call = create_node(NODE_CALL, "EBNF.PANIC", 0);
        if (msg) add_child(call, msg);
        return call;
    } else if (current_token.type == TOK_DEFER) {
        // Phoenix EBNF v2.3 : defer statement; (exécuté en ordre LIFO à la sortie du bloc ou sur return)
        current_token = get_next_token(source);
        Node* deferred = parse_statement(source);
        Node* dnode = create_node(NODE_DEFER, "defer", 0);
        if (deferred) add_child(dnode, deferred);
        return dnode;
    } else if (current_token.type == TOK_MATCH) {
        // Phoenix EBNF V2 : match expr { case pat -> ... }
        return parse_match_stmt(source);
    } else if (current_token.type == TOK_FOR ||
               (current_token.type == TOK_IDENTIFIER &&
                (strcmp(current_token.value, "parallel_for") == 0 ||
                 strcmp(current_token.value, "par_for") == 0))) {
        // Phoenix EBNF V2 : for / parallel_for (init; cond; step) ou (i in iter) ou i in a..b
        return parse_for_stmt(source);
    } else if (current_token.type == TOK_RETURN) {
        current_token = get_next_token(source); // Mange 'return'
        Node* ret_node = create_node(NODE_RETURN, "return", 0);
        if (current_token.type != TOK_SEMICOLON && current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
            Node* expr = parse_expression(source);
            if (expr) {
                add_child(ret_node, expr);
            }
        }
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
        return ret_node;
    } else if (current_token.type == TOK_IF || current_token.type == TOK_WHILE) {
        TokenType type = current_token.type;
        current_token = get_next_token(source); // mange if / while
        
        int prev_cond = in_condition_expr;
        in_condition_expr = 1;
        Node* cond = parse_expression(source);
        in_condition_expr = prev_cond;
        
        Node* block = NULL;
        if (current_token.type == TOK_LBRACE) {
            block = parse_block(source);
        } else {
            block = create_node(NODE_BLOCK, "single_stmt", 0);
            Node* s = parse_statement(source);
            if (s) add_child(block, s);
        }
        
        Node* node = create_node(type == TOK_IF ? NODE_IF : NODE_WHILE, type == TOK_IF ? "if" : "while", 0);
        node->condition = cond;
        node->block = block;

        if (type == TOK_IF && current_token.type == TOK_ELSE) {
            current_token = get_next_token(source); // mange 'else'
            if (current_token.type == TOK_IF) {
                Node* else_blk = create_node(NODE_BLOCK, "else_block", 0);
                Node* elif_stmt = parse_statement(source);
                if (elif_stmt) add_child(else_blk, elif_stmt);
                node->else_block = else_blk;
            } else {
                node->else_block = parse_block(source);
            }
        }
        return node;
    } else if (current_token.type == TOK_IDENTIFIER && strcmp(current_token.value, "loop") == 0) {
        const char* saved_s = *source;
        Token saved_t = current_token;
        Token nxt = get_next_token(source);
        if (nxt.type == TOK_LBRACE) {
            current_token = nxt;
            Node* wn = create_node(NODE_WHILE, "loop", 0);
            wn->condition = create_node(NODE_ARG, "true", 1);
            wn->block = parse_block(source);
            return wn;
        }
        *source = saved_s;
        current_token = saved_t;
        // Sinon, 'loop' est un identifiant normal : laisser le parseur d'expression le traiter
        Node* expr = parse_expression(source);
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
        return expr;
    } else if (current_token.type == TOK_IDENTIFIER && strcmp(current_token.value, "pipeline") == 0) {
        const char* saved_s = *source;
        Token saved_t = current_token;
        Token nxt = get_next_token(source);
        if (is_ident_like_token(nxt.type) || nxt.type == TOK_LBRACE) {
            char pname[128] = "pipeline";
            current_token = nxt;
            if (is_ident_like_token(current_token.type)) {
                snprintf(pname, sizeof(pname), "%.127s", current_token.value);
                current_token = get_next_token(source);
            }
            Node* call = create_node(NODE_CALL, "PIPELINE.DEFINE", 0);
            Node* blk = create_node(NODE_BLOCK, pname, 0);
            if (current_token.type == TOK_LBRACE) {
                current_token = get_next_token(source); // mange '{'
                while (current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
                    if (current_token.type == TOK_COMMA || current_token.type == TOK_SEMICOLON) {
                        current_token = get_next_token(source);
                        continue;
                    }
                    char key[128] = "stage";
                    if (is_ident_like_token(current_token.type)) {
                        snprintf(key, sizeof(key), "%.127s", current_token.value);
                        current_token = get_next_token(source);
                    }
                    if (current_token.type == TOK_COLON) {
                        current_token = get_next_token(source);
                    }
                    Node* prop = create_node(NODE_PROP, key, 0);
                    if (current_token.type == TOK_LBRACE) {
                        Node* lam = create_node(NODE_LAMBDA, key, 0);
                        lam->block = parse_block(source);
                        add_child(prop, lam);
                    } else {
                        Node* val = parse_expression(source);
                        if (val) add_child(prop, val);
                    }
                    add_child(blk, prop);
                    if (current_token.type == TOK_COMMA || current_token.type == TOK_SEMICOLON) {
                        current_token = get_next_token(source);
                    }
                }
                if (current_token.type == TOK_RBRACE) current_token = get_next_token(source);
            }
            call->block = blk;
            Node* let_n = create_node(NODE_LET, pname, 0);
            add_child(let_n, call);
            if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
            return let_n;
        }
        *source = saved_s;
        current_token = saved_t;
        Node* expr = parse_expression(source);
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
        return expr;
    } else if (current_token.type == TOK_SEMICOLON) {
        current_token = get_next_token(source);
        return NULL;
    }

    // Expression statement ou assignation (x = ..., x++, x += ..., arr[i] = ..., Log.info(...))
    Node* expr = parse_expression(source);
    if (!expr) {
        if (current_token.type != TOK_EOF && current_token.type != TOK_RBRACE) {
            current_token = get_next_token(source);
        }
        return NULL;
    }

    expr = parse_assign_or_update(expr, source);
    if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
    return expr;
}

static void parse_dotted_identifier(const char** source, char* buf, size_t size);

static int classify_return_type_token(const char* tname) {
    if (!tname || !tname[0]) return PHX_RET_ANY;
    if (strcmp(tname, "int") == 0 || strcmp(tname, "i32") == 0 ||
        strcmp(tname, "i64") == 0 || strcmp(tname, "u32") == 0 ||
        strcmp(tname, "u64") == 0 || strcmp(tname, "isize") == 0 ||
        strcmp(tname, "usize") == 0 || strcmp(tname, "bool") == 0) {
        return PHX_RET_INT;
    }
    if (strcmp(tname, "float") == 0 || strcmp(tname, "f32") == 0 ||
        strcmp(tname, "f64") == 0 || strcmp(tname, "double") == 0) {
        return PHX_RET_FLOAT;
    }
    if (strcmp(tname, "str") == 0 || strcmp(tname, "string") == 0 ||
        strcmp(tname, "String") == 0) {
        return PHX_RET_STR;
    }
    if (strcmp(tname, "void") == 0) {
        return PHX_RET_VOID;
    }
    return PHX_RET_ANY;
}

static Node* parse_function(const char** source) {
    current_token = get_next_token(source); // Mange 'fn' ou 'function'

    if (current_token.type != TOK_IDENTIFIER) {
        record_parse_error("CRITICAL: Erreur de grammaire. Attendu IDENTIFIER, reçu %d ('%s')",
               current_token.type, current_token.value);
        return NULL;
    }
    
    char fname[256];
    parse_dotted_identifier(source, fname, sizeof(fname));
    Node* func_node = create_node(NODE_FUNC, fname, 0);
    
    if (current_token.type == TOK_LPAREN) {
        current_token = get_next_token(source); // Mange '('
        while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
            if (is_ident_like_token(current_token.type)) {
                Node* arg_node = create_node(NODE_ARG, current_token.value, 0);
                add_child(func_node, arg_node);
                current_token = get_next_token(source); // Mange l'identifiant
                // Type de paramètre optionnel (: String, : Options, : *u32, ...)
                if (current_token.type == TOK_COLON) {
                    current_token = get_next_token(source);
                    skip_type_annotation(source);
                }
            }
            if (current_token.type == TOK_COMMA) {
                current_token = get_next_token(source); // Mange la virgule
            } else if (current_token.type != TOK_RPAREN) {
                record_parse_error("Erreur de syntaxe: virgule attendue entre les arguments (reçu %d '%s').",
                       current_token.type, current_token.value);
                break;
            }
        }
        if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
        else {
            record_parse_error("Erreur de syntaxe: ')' attendu après les arguments.");
        }
    }

    // Type de retour optionnel (: Type ou -> Type)
    if (current_token.type == TOK_COLON || current_token.type == TOK_ARROW) {
        current_token = get_next_token(source);
        func_node->value = classify_return_type_token(current_token.value);
        skip_type_annotation(source);
    } else if (current_token.type == TOK_MINUS) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_GT) {
            current_token = get_next_token(source);
            func_node->value = classify_return_type_token(current_token.value);
            skip_type_annotation(source);
        }
    }

    if (current_token.type == TOK_LBRACE) {
        Node* block_node = parse_block(source);
        if (block_node) {
            add_child(func_node, block_node);
        }
    } else if (current_token.type == TOK_SEMICOLON) {
        current_token = get_next_token(source);
    }
    
    return func_node;
}

static Node* parse_extern_decl(const char** source) {
    current_token = get_next_token(source); // mange 'extern'
    if (current_token.type == TOK_FN) {
        current_token = get_next_token(source); // mange 'fn'
        char ename[128] = "extern_fn";
        if (current_token.type == TOK_IDENTIFIER) {
            snprintf(ename, sizeof(ename), "%.127s", current_token.value);
            current_token = get_next_token(source);
        }
        if (current_token.type == TOK_LPAREN) {
            int pdepth = 1;
            current_token = get_next_token(source);
            while (pdepth > 0 && current_token.type != TOK_EOF) {
                if (current_token.type == TOK_LPAREN) pdepth++;
                else if (current_token.type == TOK_RPAREN) pdepth--;
                current_token = get_next_token(source);
            }
        }
        if (current_token.type == TOK_ARROW || current_token.type == TOK_COLON) {
            current_token = get_next_token(source);
            skip_type_annotation(source);
        }
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
        return create_node(NODE_IMPORT, ename, 0);
    }
    return create_node(NODE_IMPORT, "extern", 0);
}

static Node* parse_ui_block(const char** source) {
    if (current_token.type != TOK_LBRACE) {
        char errbuf[512];
        snprintf(errbuf, sizeof(errbuf), "Erreur de parsing: '{' attendu dans bloc UI, reçu %d ('%s')",
                 current_token.type, current_token.value);
        record_parse_error(errbuf);
        return NULL;
    }
    Node* block = create_node(NODE_BLOCK, "ui_block", 0);
    current_token = get_next_token(source); // eat '{'

    while (current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
        if (current_token.type == TOK_SEMICOLON || current_token.type == TOK_COMMA) {
            current_token = get_next_token(source);
            continue;
        }
        if (is_ident_like_token(current_token.type) || current_token.type == TOK_STRING) {
            const char* saved_s = *source;
            Token first = current_token;
            Token second = get_next_token(source);

            // 1. Propriété déclarative : key: expr; ou JSON "key": expr,
            if (second.type == TOK_COLON) {
                current_token = get_next_token(source); // eat ':'
                Node* prop = create_node(NODE_PROP, first.value, 0);
                Node* val = parse_expression(source);
                if (val) add_child(prop, val);
                if (current_token.type == TOK_SEMICOLON || current_token.type == TOK_COMMA) {
                    current_token = get_next_token(source);
                }
                add_child(block, prop);
                continue;
            }
            // 2. Bouton déclaratif : button "Label" => action();
            if (second.type == TOK_STRING) {
                Token third = get_next_token(source);
                if (third.type == TOK_FAT_ARROW) {
                    current_token = get_next_token(source); // eat '=>'
                    Node* btn = create_node(NODE_WIDGET, first.value, 0);
                    add_child(btn, create_node(NODE_STRING, second.value, 0));
                    Node* act = parse_expression(source);
                    if (act) add_child(btn, act);
                    if (current_token.type == TOK_SEMICOLON || current_token.type == TOK_COMMA) {
                        current_token = get_next_token(source);
                    }
                    add_child(block, btn);
                    continue;
                }
            }
            // 3. Déclaration de widget typé : list Conversations; / InputBox prompt_area { ... }
            if (second.type == TOK_IDENTIFIER) {
                Node* w = create_node(NODE_WIDGET, first.value, 0);
                add_child(w, create_node(NODE_STRING, second.value, 0));
                current_token = get_next_token(source); // token après le nom
                if (current_token.type == TOK_LBRACE) {
                    w->block = parse_ui_block(source);
                }
                if (current_token.type == TOK_SEMICOLON || current_token.type == TOK_COMMA) {
                    current_token = get_next_token(source);
                }
                add_child(block, w);
                continue;
            }

            // Sinon restaurer et parser comme statement/expression normal
            *source = saved_s;
            current_token = first;
        }

        Node* stmt = parse_statement(source);
        if (stmt) add_child(block, stmt);
        if (current_token.type == TOK_COMMA || current_token.type == TOK_SEMICOLON) {
            current_token = get_next_token(source);
        }
    }

    if (current_token.type == TOK_RBRACE) {
        current_token = get_next_token(source); // eat '}'
    } else {
        record_parse_error("Erreur de parsing: '}' attendu à la fin du bloc UI.");
    }
    return block;
}

static Node* parse_import(const char** source);
static Node* parse_view(const char** source);

static void parse_dotted_identifier(const char** source, char* buf, size_t size) {
    snprintf(buf, size, "%s", current_token.value);
    current_token = get_next_token(source);
    while (current_token.type == TOK_DOT) {
        current_token = get_next_token(source); // eat '.'
        if (current_token.type != TOK_IDENTIFIER) {
            record_parse_error("CRITICAL: Identifiant attendu après '.'.");
            break;
        }
        size_t len = strlen(buf);
        snprintf(buf + len, size - len, ".%s", current_token.value);
        current_token = get_next_token(source);
    }
}

static Node* parse_component(const char** source) {
    current_token = get_next_token(source); // eat 'component'
    if (current_token.type != TOK_IDENTIFIER) {
        record_parse_error("CRITICAL: Nom de composant attendu après 'component'.");
        return NULL;
    }
    Token comp_name = current_token;
    current_token = get_next_token(source);

    // Composant fonctionnel : component render() { ... }
    if (current_token.type == TOK_LPAREN) {
        Node* func_node = create_node(NODE_FUNC, comp_name.value, 0);
        current_token = get_next_token(source); // eat '('
        while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
            if (current_token.type == TOK_IDENTIFIER) {
                add_child(func_node, create_node(NODE_ARG, current_token.value, 0));
                current_token = get_next_token(source);
                if (current_token.type == TOK_COLON) {
                    current_token = get_next_token(source);
                    skip_type_annotation(source);
                }
            }
            if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
            else if (current_token.type != TOK_RPAREN) break;
        }
        if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
        Node* blk = parse_block(source);
        if (blk) add_child(func_node, blk);
        return func_node;
    }

    // Composant déclaratif : component Sidebar { ... }
    Node* comp_node = create_node(NODE_COMPONENT, comp_name.value, 0);
    comp_node->block = parse_ui_block(source);
    return comp_node;
}

static Node* parse_view(const char** source) {
    current_token = get_next_token(source); // eat 'view'
    if (current_token.type != TOK_IDENTIFIER) {
        record_parse_error("CRITICAL: Nom de vue attendu après 'view'.");
        return NULL;
    }
    char view_name[256];
    parse_dotted_identifier(source, view_name, sizeof(view_name));
    Node* view_node = create_node(NODE_VIEW, view_name, 0);

    if (current_token.type != TOK_LBRACE) {
        char errbuf[512];
        snprintf(errbuf, sizeof(errbuf), "CRITICAL: '{' attendu après view '%s'.", view_name);
        record_parse_error(errbuf);
        return NULL;
    }
    current_token = get_next_token(source); // eat '{'

    while (current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
        if (current_token.type == TOK_IMPORT) {
            Node* imp = parse_import(source);
            if (imp) add_child(view_node, imp);
        } else if (current_token.type == TOK_COMPONENT) {
            Node* comp = parse_component(source);
            if (comp) add_child(view_node, comp);
        } else if (current_token.type == TOK_FN) {
            Node* fn = parse_function(source);
            if (fn) add_child(view_node, fn);
        } else if (current_token.type == TOK_VIEW) {
            Node* sub = parse_view(source);
            if (sub) add_child(view_node, sub);
        } else {
            char errbuf[512];
            snprintf(errbuf, sizeof(errbuf), "CRITICAL: Erreur de grammaire dans view '%.120s'. Attendu component/fn/import, reçu %d ('%.120s')",
                     view_name, current_token.type, current_token.value);
            record_parse_error(errbuf);
            break;
        }
    }

    if (current_token.type == TOK_RBRACE) {
        current_token = get_next_token(source);
    } else {
        char errbuf[512];
        snprintf(errbuf, sizeof(errbuf), "CRITICAL: '}' attendu à la fin de view '%s'.", view_name);
        record_parse_error(errbuf);
    }
    return view_node;
}

static Node* parse_type_decl(const char** source) {
    current_token = get_next_token(source); // eat 'type'
    char tname[128] = "Type";
    if (current_token.type == TOK_IDENTIFIER) {
        snprintf(tname, sizeof(tname), "%.127s", current_token.value);
        current_token = get_next_token(source);
    }
    if (current_token.type == TOK_ASSIGN) {
        current_token = get_next_token(source);
        int depth = 0;
        while (current_token.type != TOK_EOF) {
            if (current_token.type == TOK_LBRACE) depth++;
            else if (current_token.type == TOK_RBRACE) {
                if (depth > 0) depth--;
                current_token = get_next_token(source);
                if (depth == 0) break;
                continue;
            } else if (current_token.type == TOK_SEMICOLON && depth == 0) {
                break;
            }
            current_token = get_next_token(source);
        }
    }
    if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
    return create_node(NODE_IMPORT, tname, 0);
}

static Node* parse_config_or_settings(const char** source) {
    int is_settings = (current_token.type == TOK_SETTINGS);
    current_token = get_next_token(source); // eat 'config' ou 'settings'
    char cname[256] = "Settings";
    if (!is_settings && current_token.type == TOK_IDENTIFIER) {
        parse_dotted_identifier(source, cname, sizeof(cname));
    }
    Node* comp = create_node(NODE_COMPONENT, cname, 0);
    if (current_token.type == TOK_LBRACE) {
        comp->block = parse_ui_block(source);
    }
    return comp;
}

static Node* parse_ebnf_struct(const char** source) {
    current_token = get_next_token(source); // mange 'struct'
    char sname[128] = "Struct";
    if (current_token.type == TOK_IDENTIFIER) {
        snprintf(sname, sizeof(sname), "%.127s", current_token.value);
        current_token = get_next_token(source);
    }
    BuRecordDef* rec = NULL;
    if (bu_record_count < 256) {
        rec = &bu_records[bu_record_count++];
        memset(rec, 0, sizeof(*rec));
        snprintf(rec->name, sizeof(rec->name), "%.127s", sname);
    }
    int cur_off = 0;
    Node* methods_mod = NULL;
    if (current_token.type == TOK_LBRACE) {
        current_token = get_next_token(source);
        while (current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
            int mem_vis = VIS_DEFAULT;
            if (current_token.type == TOK_PUB || current_token.type == TOK_PRIV || current_token.type == TOK_EXPORT) {
                mem_vis = (current_token.type == TOK_PUB) ? VIS_PUB
                        : (current_token.type == TOK_EXPORT) ? VIS_EXPORT
                        : VIS_PRIV;
                current_token = get_next_token(source);
            }
            if (current_token.type == TOK_FN) {
                Node* m = parse_function(source);
                if (m) {
                    m->visibility = mem_vis;
                    int has_self = 0;
                    for (int pi = 0; pi < m->child_count - 1; pi++) {
                        if (m->children[pi] && m->children[pi]->name &&
                            strcmp(m->children[pi]->name, "self") == 0) {
                            has_self = 1;
                            break;
                        }
                    }
                    if (!has_self && m->child_count > 0 &&
                        m->children[m->child_count - 1]->type == NODE_BLOCK) {
                        Node* wrap = create_node(NODE_BLOCK, "method_body", 0);
                        Node* self_decl = create_node(NODE_LET, "self", 0);
                        add_child(self_decl, create_node(NODE_ARG, "self_init", 0));
                        add_child(wrap, self_decl);
                        add_child(wrap, m->children[m->child_count - 1]);
                        m->children[m->child_count - 1] = wrap;
                    }
                    if (!methods_mod) methods_mod = create_node(NODE_MODULE, sname, 0);
                    add_child(methods_mod, m);
                }
                continue;
            }
            if (is_ident_like_token(current_token.type)) {
                char fname[64];
                int arr_len = 0;
                snprintf(fname, sizeof(fname), "%.63s", current_token.value);
                current_token = get_next_token(source);
                if (current_token.type == TOK_COLON) {
                    current_token = get_next_token(source);
                    if (current_token.type == TOK_LBRACKET) {
                        const char* saved_s = *source;
                        Token saved_t = current_token;
                        Token len_tok = get_next_token(source);
                        if (len_tok.type == TOKEN_NUMBER) {
                            arr_len = atoi(len_tok.value);
                        } else if (len_tok.type == TOK_IDENTIFIER) {
                            int cv = 0;
                            if (bu_find_const(len_tok.value, &cv, NULL) == 1 && cv > 0) arr_len = cv;
                            else arr_len = 64;
                        }
                        *source = saved_s;
                        current_token = saved_t;
                    }
                    skip_type_annotation(source);
                } else if (current_token.type == TOK_IDENTIFIER || current_token.type == TOKEN_ASTERISK) {
                    // Style C (ex: u64 memory_size; ou char* module_name;)
                    while (current_token.type == TOKEN_ASTERISK) {
                        current_token = get_next_token(source);
                    }
                    if (is_ident_like_token(current_token.type)) {
                        snprintf(fname, sizeof(fname), "%.63s", current_token.value);
                        current_token = get_next_token(source);
                    }
                    if (current_token.type == TOK_LBRACKET) {
                        current_token = get_next_token(source);
                        if (current_token.type == TOKEN_NUMBER) arr_len = atoi(current_token.value);
                        while (current_token.type != TOK_RBRACKET && current_token.type != TOK_EOF) {
                            current_token = get_next_token(source);
                        }
                        if (current_token.type == TOK_RBRACKET) current_token = get_next_token(source);
                    }
                }
                if (rec && rec->field_count < 32) {
                    int idx = rec->field_count++;
                    snprintf(rec->fields[idx], sizeof(rec->fields[idx]), "%.63s", fname);
                    rec->field_offsets[idx] = cur_off;
                    rec->field_arr_len[idx] = arr_len;
                }
                cur_off += 8; // Alignement 64-bit 8 octets (Phoenix EBNF.md L114)
            } else {
                current_token = get_next_token(source);
            }
            if (current_token.type == TOK_SEMICOLON || current_token.type == TOK_COMMA) {
                current_token = get_next_token(source);
            }
        }
        if (current_token.type == TOK_RBRACE) current_token = get_next_token(source);
    }
    if (rec) {
        rec->total_size = (cur_off > 0) ? cur_off : 8;
        char sz_const[80];
        snprintf(sz_const, sizeof(sz_const), "SIZEOF_%.63s", rec->name);
        bu_add_const(sz_const, rec->total_size);
    }
    if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
    return methods_mod ? methods_mod : create_node(NODE_IMPORT, sname, 0);
}

static Node* parse_ebnf_enum(const char** source) {
    current_token = get_next_token(source); // mange 'enum'
    char ename[64] = "Enum";
    if (current_token.type == TOK_IDENTIFIER) {
        snprintf(ename, sizeof(ename), "%.63s", current_token.value);
        current_token = get_next_token(source);
    }
    int next_val = 0;
    if (current_token.type == TOK_LBRACE) {
        current_token = get_next_token(source);
        while (current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
            if (current_token.type == TOK_IDENTIFIER) {
                char item[64];
                snprintf(item, sizeof(item), "%.63s", current_token.value);
                current_token = get_next_token(source);
                if (current_token.type == TOK_ASSIGN) {
                    current_token = get_next_token(source);
                    int neg = 1;
                    if (current_token.type == TOK_MINUS) {
                        neg = -1;
                        current_token = get_next_token(source);
                    }
                    if (current_token.type == TOKEN_NUMBER) {
                        next_val = neg * atoi(current_token.value);
                        current_token = get_next_token(source);
                    }
                }
                int cur_val = next_val++;
                bu_add_const(item, cur_val);
                char qitem[128];
                snprintf(qitem, sizeof(qitem), "%.60s.%.60s", ename, item);
                bu_add_const(qitem, cur_val);
            } else {
                current_token = get_next_token(source);
            }
            if (current_token.type == TOK_COMMA || current_token.type == TOK_SEMICOLON) {
                current_token = get_next_token(source);
            }
        }
        if (current_token.type == TOK_RBRACE) current_token = get_next_token(source);
    }
    if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
    return create_node(NODE_IMPORT, ename, 0);
}

static Node* parse_typedef_decl(const char** source) {
    current_token = get_next_token(source); // mange 'typedef'
    if (current_token.type == TOK_STRUCT) {
        Node* st = parse_ebnf_struct(source);
        if (is_ident_like_token(current_token.type)) {
            char alias[128];
            snprintf(alias, sizeof(alias), "%.127s", current_token.value);
            current_token = get_next_token(source);
            if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
            return create_node(NODE_IMPORT, alias, 0);
        }
        return st;
    }
    if (current_token.type == TOK_ENUM) {
        Node* en = parse_ebnf_enum(source);
        if (is_ident_like_token(current_token.type)) {
            char alias[128];
            snprintf(alias, sizeof(alias), "%.127s", current_token.value);
            current_token = get_next_token(source);
            if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
            return create_node(NODE_IMPORT, alias, 0);
        }
        return en;
    }
    char alias[128] = "Typedef";
    while (current_token.type != TOK_SEMICOLON && current_token.type != TOK_EOF) {
        if (is_ident_like_token(current_token.type)) {
            snprintf(alias, sizeof(alias), "%.127s", current_token.value);
        }
        current_token = get_next_token(source);
    }
    if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
    return create_node(NODE_IMPORT, alias, 0);
}

static Node* parse_ebnf_interface(const char** source) {
    current_token = get_next_token(source); // mange 'interface'
    char iname[64] = "Interface";
    if (current_token.type == TOK_IDENTIFIER) {
        snprintf(iname, sizeof(iname), "%.63s", current_token.value);
        current_token = get_next_token(source);
    }
    if (current_token.type == TOK_LBRACE) {
        int depth = 1;
        current_token = get_next_token(source);
        while (depth > 0 && current_token.type != TOK_EOF) {
            if (current_token.type == TOK_LBRACE) depth++;
            else if (current_token.type == TOK_RBRACE) depth--;
            current_token = get_next_token(source);
        }
    }
    if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
    return create_node(NODE_IMPORT, iname, 0);
}

static void resolve_string_import(const char* rel_path, Node* program_node);

static void resolve_dotted_import(const char* dotted, Node* target_node) {
    if (!dotted || !*dotted) return;
    size_t len = strlen(dotted);
    if (len >= 4 && strcmp(dotted + len - 4, ".phx") == 0) {
        resolve_string_import(dotted, target_node);
        return;
    }
    const char* last = strrchr(dotted, '.');
    const char* seg = last ? (last + 1) : dotted;
    if (!seg[0] || strcmp(seg, "*") == 0) return;

    char cand[256];
    char lower[128];
    size_t slen = strlen(seg);
    if (slen >= sizeof(lower)) slen = sizeof(lower) - 1;
    for (size_t i = 0; i < slen; i++) lower[i] = (char)tolower((unsigned char)seg[i]);
    lower[slen] = '\0';

    snprintf(cand, sizeof(cand), "%.120s.phx", lower);
    char probe[512];
    snprintf(probe, sizeof(probe), "%.250s/%.250s", parser_base_dir, cand);
    FILE* f = fopen(probe, "rb");
    if (f) {
        fclose(f);
        resolve_string_import(cand, target_node);
        return;
    }
    snprintf(cand, sizeof(cand), "%.120s.phx", seg);
    snprintf(probe, sizeof(probe), "%.250s/%.250s", parser_base_dir, cand);
    f = fopen(probe, "rb");
    if (f) {
        fclose(f);
        resolve_string_import(cand, target_node);
        return;
    }
    for (int i = 0; i < parser_include_dir_count; i++) {
        snprintf(cand, sizeof(cand), "%.120s.phx", lower);
        snprintf(probe, sizeof(probe), "%.250s/%.250s", parser_include_dirs[i], cand);
        f = fopen(probe, "rb");
        if (f) {
            fclose(f);
            resolve_string_import(probe, target_node);
            return;
        }
        snprintf(cand, sizeof(cand), "%.120s.phx", seg);
        snprintf(probe, sizeof(probe), "%.250s/%.250s", parser_include_dirs[i], cand);
        f = fopen(probe, "rb");
        if (f) {
            fclose(f);
            resolve_string_import(probe, target_node);
            return;
        }
    }
}

static Node* parse_module(const char** source) {
    current_token = get_next_token(source); // Mange 'module'

    if (current_token.type != TOK_IDENTIFIER) {
        char errbuf[512];
        snprintf(errbuf, sizeof(errbuf), "CRITICAL: Erreur de grammaire. Nom de module attendu, reçu %d ('%s')",
                 current_token.type, current_token.value);
        record_parse_error(errbuf);
        return NULL;
    }

    char mod_name[256];
    parse_dotted_identifier(source, mod_name, sizeof(mod_name));
    Node* mod_node = create_node(NODE_MODULE, mod_name, 0);

    if (current_token.type != TOK_LBRACE) {
        char errbuf[512];
        snprintf(errbuf, sizeof(errbuf), "CRITICAL: Erreur de grammaire. '{' attendu après le nom du module '%s'.", mod_node->name);
        record_parse_error(errbuf);
        return NULL;
    }
    current_token = get_next_token(source); // Mange '{'

    int pending_vis = VIS_DEFAULT;
    while (current_token.type != TOK_RBRACE && current_token.type != TOK_EOF) {
        if (current_token.type == TOK_PUB || current_token.type == TOK_EXPORT || current_token.type == TOK_PRIV) {
            pending_vis = (current_token.type == TOK_PUB) ? VIS_PUB
                        : (current_token.type == TOK_EXPORT) ? VIS_EXPORT
                        : VIS_PRIV;
            current_token = get_next_token(source);
            continue;
        }
        Node* item = NULL;
        if (current_token.type == TOK_IMPORT) {
            item = parse_import(source);
            if (item && item->name) {
                resolve_dotted_import(item->name, mod_node);
            }
        } else if (current_token.type == TOK_STRUCT) {
            item = parse_ebnf_struct(source);
        } else if (current_token.type == TOK_ENUM) {
            item = parse_ebnf_enum(source);
        } else if (current_token.type == TOK_INTERFACE) {
            item = parse_ebnf_interface(source);
        } else if (current_token.type == TOK_LET || current_token.type == TOK_MUT ||
                   current_token.type == TOK_CONST || current_token.type == TOK_STATIC) {
            item = parse_statement(source);
        } else if (current_token.type == TOK_TYPE) {
            item = parse_type_decl(source);
        } else if (current_token.type == TOK_IDENTIFIER && strcmp(current_token.value, "typedef") == 0) {
            item = parse_typedef_decl(source);
        } else if (current_token.type == TOK_IDENTIFIER && strcmp(current_token.value, "field") == 0) {
            // Déclaration de champ physique / module : field Density Rho; ou field Rho : Density;
            current_token = get_next_token(source); // mange 'field'
            char first[128] = "field";
            char vname[128] = "field";
            if (is_ident_like_token(current_token.type)) {
                snprintf(first, sizeof(first), "%.127s", current_token.value);
                current_token = get_next_token(source);
            }
            if (current_token.type == TOK_COLON) {
                snprintf(vname, sizeof(vname), "%.127s", first);
                current_token = get_next_token(source);
                skip_type_annotation(source);
            } else {
                // first était le type (optionnellement générique <...> / tableau [] / *)
                while (current_token.type == TOK_DOT || current_token.type == TOK_COLON_COLON) {
                    current_token = get_next_token(source);
                    if (is_ident_like_token(current_token.type)) current_token = get_next_token(source);
                }
                if (current_token.type == TOK_LT) {
                    int d = 1;
                    current_token = get_next_token(source);
                    while (d > 0 && current_token.type != TOK_EOF) {
                        if (current_token.type == TOK_LT) d++;
                        else if (current_token.type == TOK_GT) d--;
                        current_token = get_next_token(source);
                    }
                }
                while (current_token.type == TOKEN_ASTERISK) current_token = get_next_token(source);
                if (is_ident_like_token(current_token.type)) {
                    snprintf(vname, sizeof(vname), "%.127s", current_token.value);
                    current_token = get_next_token(source);
                } else {
                    snprintf(vname, sizeof(vname), "%.127s", first);
                }
            }
            Node* init_v = NULL;
            if (current_token.type == TOK_ASSIGN) {
                current_token = get_next_token(source);
                init_v = parse_expression(source);
            }
            if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
            item = create_node(NODE_LET, vname, 0);
            add_child(item, init_v ? init_v : create_node(NODE_ARG, "0", 0));
        } else if (current_token.type == TOK_FN) {
            item = parse_function(source);
        } else if (current_token.type == TOK_COMPONENT) {
            item = parse_component(source);
        } else if (current_token.type == TOK_CONFIG || current_token.type == TOK_SETTINGS) {
            item = parse_config_or_settings(source);
        } else if (current_token.type == TOK_VIEW) {
            item = parse_view(source);
        } else if (current_token.type == TOK_MODULE) {
            item = parse_module(source);
        } else {
            char errbuf[512];
            snprintf(errbuf, sizeof(errbuf), "CRITICAL: Erreur de grammaire dans le module '%s'. Attendu fn/function/module/view/import, reçu %d ('%s')",
                     mod_node->name, current_token.type, current_token.value);
            record_parse_error(errbuf);
            break;
        }
        if (item) {
            item->visibility = pending_vis;
            add_child(mod_node, item);
        }
        pending_vis = VIS_DEFAULT;
    }

    if (current_token.type == TOK_RBRACE) {
        current_token = get_next_token(source); // Mange '}'
    } else {
        char errbuf[512];
        snprintf(errbuf, sizeof(errbuf), "CRITICAL: '}' attendu à la fin du module '%s'.", mod_node->name);
        record_parse_error(errbuf);
    }

    return mod_node;
}

static Node* parse_import(const char** source) {
    current_token = get_next_token(source); // Mange 'import'
    if (current_token.type == TOK_STRING) {
        // Syntaxe import "std.phx";
        char path[256];
        snprintf(path, sizeof(path), "%.255s", current_token.value);
        current_token = get_next_token(source);
        if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
        return create_node(NODE_IMPORT, path, 0);
    }
    if (current_token.type != TOK_IDENTIFIER) {
        record_parse_error("CRITICAL: Erreur de grammaire. Chemin d'import attendu, reçu %d ('%s')",
               current_token.type, current_token.value);
        return NULL;
    }
    char path[256];
    snprintf(path, sizeof(path), "%s", current_token.value);
    current_token = get_next_token(source);
    while (current_token.type == TOK_DOT) {
        current_token = get_next_token(source); // Mange '.'
        if (current_token.type != TOK_IDENTIFIER && current_token.type != TOKEN_ASTERISK) {
            record_parse_error("CRITICAL: Erreur de grammaire. Identifiant attendu après '.' dans import.");
            return NULL;
        }
        size_t len = strlen(path);
        if (len + 1 < sizeof(path)) {
            snprintf(path + len, sizeof(path) - len, ".%.*s", (int)(sizeof(path) - len - 2), current_token.value);
        }
        current_token = get_next_token(source);
    }
    // Syntaxe EBNF.md : import ident from "module.phx"; ou import A.B as Alias;
    if (current_token.type == TOK_FROM) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_STRING) {
            snprintf(path, sizeof(path), "%.255s", current_token.value);
            current_token = get_next_token(source);
        }
    } else if (current_token.type == TOK_IDENTIFIER && strcmp(current_token.value, "as") == 0) {
        current_token = get_next_token(source); // eat 'as'
        if (current_token.type == TOK_IDENTIFIER) {
            size_t len = strlen(path);
            if (len + 1 < sizeof(path)) {
                snprintf(path + len, sizeof(path) - len, ".%.*s", (int)(sizeof(path) - len - 2), current_token.value);
            }
            current_token = get_next_token(source);
        }
    }
    if (current_token.type == TOK_SEMICOLON) {
        current_token = get_next_token(source);
    }
    return create_node(NODE_IMPORT, path, 0);
}

// =====================================================================
// PARSER BOTTOM-UP PHOENIX-LANG (SILICON/ASM -> CORE -> MATH -> DOMAIN)
// =====================================================================

static int parse_silicon_reg_id(const char* name) {
    if (!name || (name[0] != 'R' && name[0] != 'r') || !isdigit((unsigned char)name[1])) return -1;
    int r = atoi(name + 1);
    return (r >= 0 && r < 16) ? r : -1;
}

static Node* parse_bu_condition(const char** source) {
    Node* expr = parse_additive(source);
    while (current_token.type == TOK_LT || current_token.type == TOK_GT ||
           current_token.type == TOK_LE || current_token.type == TOK_GE ||
           current_token.type == TOK_EQ || current_token.type == TOK_NEQ ||
           current_token.type == TOK_ASSIGN) {
        Token op = current_token;
        int op_type = (op.type == TOK_ASSIGN) ? TOK_EQ : op.type;
        current_token = get_next_token(source);
        Node* right = parse_additive(source);
        Node* node = create_node(NODE_BINARY, op_type == TOK_EQ ? "==" : op.value, op_type);
        add_child(node, expr);
        add_child(node, right);
        expr = node;
    }
    return expr;
}

static Node* parse_bu_statement(const char** source, int in_silicon);

static Node* parse_bu_block_until(const char** source, int in_silicon, int stop_on_otherwise) {
    Node* blk = create_node(NODE_BLOCK, "block", 0);
    while (current_token.type != TOK_EOF && current_token.type != TOK_END) {
        if (stop_on_otherwise && current_token.type == TOK_OTHERWISE) break;
        Node* st = parse_bu_statement(source, in_silicon);
        if (st) add_child(blk, st);
        if (parse_error_count > 0) break;
    }
    return blk;
}

static Node* make_silicon_get_node(int reg_id) {
    Node* call = create_node(NODE_CALL, "SILICON.GET", 0);
    add_child(call, create_node(NODE_ARG, "reg", reg_id));
    return call;
}

static Node* parse_silicon_operand(const char** source) {
    if (current_token.type == TOK_IDENTIFIER) {
        int rid = parse_silicon_reg_id(current_token.value);
        if (rid >= 0) {
            current_token = get_next_token(source);
            return make_silicon_get_node(rid);
        }
    }
    return parse_expression(source);
}

static Node* parse_bu_statement(const char** source, int in_silicon) {
    // 1. Instructions registres 8 octets (STRATE 0 : SILICON)
    if (in_silicon && current_token.type == TOK_IDENTIFIER) {
        if (strcmp(current_token.value, "MOV") == 0 ||
            strcmp(current_token.value, "ADD") == 0 ||
            strcmp(current_token.value, "SUB") == 0 ||
            strcmp(current_token.value, "MUL") == 0 ||
            strcmp(current_token.value, "DIV") == 0) {
            char opname[32];
            snprintf(opname, sizeof(opname), "SILICON.%.16s", current_token.value);
            current_token = get_next_token(source);
            int dst_r = parse_silicon_reg_id(current_token.value);
            if (dst_r < 0) dst_r = 0;
            current_token = get_next_token(source);
            if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
            Node* src_val = parse_silicon_operand(source);
            Node* call = create_node(NODE_CALL, opname, 0);
            add_child(call, create_node(NODE_ARG, "reg", dst_r));
            if (src_val) add_child(call, src_val);
            return call;
        }
        if (strcmp(current_token.value, "LOAD64") == 0 || strcmp(current_token.value, "STORE64") == 0) {
            char opname[32];
            snprintf(opname, sizeof(opname), "SILICON.%.16s", current_token.value);
            current_token = get_next_token(source);
            int r1 = parse_silicon_reg_id(current_token.value);
            current_token = get_next_token(source);
            if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
            int r2 = parse_silicon_reg_id(current_token.value);
            current_token = get_next_token(source);
            Node* call = create_node(NODE_CALL, opname, 0);
            add_child(call, create_node(NODE_ARG, "r1", r1 >= 0 ? r1 : 0));
            add_child(call, create_node(NODE_ARG, "r2", r2 >= 0 ? r2 : 1));
            return call;
        }
        if (strcmp(current_token.value, "OUT") == 0) {
            current_token = get_next_token(source);
            Node* port = parse_silicon_operand(source);
            if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
            Node* val = parse_silicon_operand(source);
            Node* call = create_node(NODE_CALL, "SILICON.OUT", 0);
            if (port) add_child(call, port);
            if (val) add_child(call, val);
            return call;
        }
        if (strcmp(current_token.value, "RET") == 0) {
            current_token = get_next_token(source);
            Node* ret = create_node(NODE_RETURN, "return", 0);
            if (current_token.type != TOK_END && current_token.type != TOK_EOF) {
                Node* rv = parse_silicon_operand(source);
                if (rv) add_child(ret, rv);
            } else {
                add_child(ret, make_silicon_get_node(0));
            }
            return ret;
        }
    }

    // 2. DISPLAY <expr> (COBOL)
    if (current_token.type == TOK_DISPLAY) {
        current_token = get_next_token(source);
        Node* val = parse_expression(source);
        Node* call = create_node(NODE_CALL, "DOMAIN.DISPLAY", 0);
        if (val) add_child(call, val);
        return call;
    }

    // 3. SET <nom> TO <expr> (COBOL)
    if (current_token.type == TOK_SET) {
        current_token = get_next_token(source);
        char vname[128] = "tmp";
        if (current_token.type == TOK_IDENTIFIER) {
            snprintf(vname, sizeof(vname), "%.127s", current_token.value);
            current_token = get_next_token(source);
        }
        if (current_token.type == TOK_TO || current_token.type == TOK_WALRUS || current_token.type == TOK_ASSIGN) {
            current_token = get_next_token(source);
        }
        Node* expr = parse_expression(source);
        Node* let_n = create_node(NODE_LET, vname, 0);
        if (expr) add_child(let_n, expr);
        return let_n;
    }

    // 4. COMPUTE <nom> := <expr>  /  PERFORM <nom> := <expr>  ou  PERFORM <call>
    if (current_token.type == TOK_COMPUTE || current_token.type == TOK_PERFORM) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_IDENTIFIER) {
            const char* saved_s = *source;
            Token saved_t = current_token;
            Token nxt = get_next_token(source);
            if (nxt.type == TOK_WALRUS || nxt.type == TOK_ASSIGN) {
                current_token = get_next_token(source);
                Node* expr = parse_expression(source);
                Node* let_n = create_node(NODE_LET, saved_t.value, 0);
                if (expr) add_child(let_n, expr);
                return let_n;
            }
            *source = saved_s;
            current_token = saved_t;
        }
        return parse_expression(source);
    }

    // 5. EXEC <expr> (appel direct bas-niveau / natif)
    if (current_token.type == TOK_EXEC) {
        current_token = get_next_token(source);
        return parse_expression(source);
    }

    // 5b. SYSCALL <code> [, arg1, arg2, ...]
    if (current_token.type == TOK_SYSCALL_KW) {
        return parse_primary(source);
    }

    // 5c. FACT <pred>, <arg1> [, <arg2>] (Prolog natif)
    if (current_token.type == TOK_FACT_KW) {
        current_token = get_next_token(source);
        Node* call = create_node(NODE_CALL, "LOGIC.FACT", 0);
        if (current_token.type == TOK_LPAREN) {
            current_token = get_next_token(source);
            while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
                Node* arg = parse_expression(source);
                if (arg) add_child(call, arg);
                if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
                else break;
            }
            if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
        } else {
            Node* a0 = parse_expression(source);
            if (a0) add_child(call, a0);
            while (current_token.type == TOK_COMMA) {
                current_token = get_next_token(source);
                Node* ak = parse_expression(source);
                if (ak) add_child(call, ak);
            }
        }
        return call;
    }

    // 6. GIVE <expr> / HALT <expr>
    if (current_token.type == TOK_GIVE || current_token.type == TOK_HALT) {
        current_token = get_next_token(source);
        Node* ret = create_node(NODE_RETURN, "return", 0);
        if (current_token.type != TOK_END && current_token.type != TOK_OTHERWISE && current_token.type != TOK_EOF) {
            Node* expr = parse_expression(source);
            if (expr) add_child(ret, expr);
        } else {
            add_child(ret, create_node(NODE_ARG, "0", 0));
        }
        return ret;
    }

    // 7. WHEN <cond> THEN <stmts> [OTHERWISE <stmts>] END WHEN
    if (current_token.type == TOK_WHEN) {
        current_token = get_next_token(source);
        Node* cond = parse_bu_condition(source);
        if (current_token.type == TOK_THEN) current_token = get_next_token(source);
        Node* if_node = create_node(NODE_IF, "when", 0);
        if_node->condition = cond;
        if_node->block = parse_bu_block_until(source, in_silicon, 1);
        if (current_token.type == TOK_OTHERWISE) {
            current_token = get_next_token(source);
            if_node->else_block = parse_bu_block_until(source, in_silicon, 0);
        }
        if (current_token.type == TOK_END) {
            current_token = get_next_token(source);
            if (current_token.type == TOK_WHEN) current_token = get_next_token(source);
        }
        return if_node;
    }

    // 8. LOOP [WHILE] <cond> <stmts> END LOOP
    if (current_token.type == TOK_LOOP) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_WHILE) current_token = get_next_token(source);
        Node* cond = parse_bu_condition(source);
        Node* wnode = create_node(NODE_WHILE, "loop", 0);
        wnode->condition = cond;
        wnode->block = parse_bu_block_until(source, in_silicon, 0);
        if (current_token.type == TOK_END) {
            current_token = get_next_token(source);
            if (current_token.type == TOK_LOOP) current_token = get_next_token(source);
        }
        return wnode;
    }

    // 9. DO [PARALLEL] <var> = <start> TO <end> <stmts> END DO (Fortran)
    if (current_token.type == TOK_DO) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_PARALLEL) current_token = get_next_token(source);
        char vname[128] = "I";
        if (current_token.type == TOK_IDENTIFIER) {
            snprintf(vname, sizeof(vname), "%.127s", current_token.value);
            current_token = get_next_token(source);
        }
        if (current_token.type == TOK_ASSIGN || current_token.type == TOK_WALRUS) {
            current_token = get_next_token(source);
        }
        Node* start_expr = parse_expression(source);
        if (current_token.type == TOK_TO) current_token = get_next_token(source);
        Node* end_expr = parse_expression(source);

        Node* body = parse_bu_block_until(source, in_silicon, 0);
        if (current_token.type == TOK_END) {
            current_token = get_next_token(source);
            if (current_token.type == TOK_DO) current_token = get_next_token(source);
        }

        // Désucrage en bloc : v := start ; while (v <= end) { body ; v := v + 1 }
        Node* wrap = create_node(NODE_BLOCK, "do_loop", 0);
        Node* init_let = create_node(NODE_LET, vname, 0);
        add_child(init_let, start_expr ? start_expr : create_node(NODE_ARG, "0", 0));
        add_child(wrap, init_let);

        Node* cond = create_node(NODE_BINARY, "<=", TOK_LE);
        add_child(cond, create_node(NODE_IDENTIFIER, vname, 0));
        add_child(cond, end_expr ? end_expr : create_node(NODE_ARG, "0", 0));

        Node* inc_add = create_node(NODE_BINARY, "+", TOK_PLUS);
        add_child(inc_add, create_node(NODE_IDENTIFIER, vname, 0));
        add_child(inc_add, create_node(NODE_ARG, "1", 1));
        Node* inc_let = create_node(NODE_LET, vname, 0);
        add_child(inc_let, inc_add);
        add_child(body, inc_let);

        Node* wnode = create_node(NODE_WHILE, "do_while", 0);
        wnode->condition = cond;
        wnode->block = body;
        add_child(wrap, wnode);
        return wrap;
    }

    // Fallback : assignation directe `x := expr` ou expression
    if (current_token.type == TOK_IDENTIFIER) {
        const char* saved_s = *source;
        Token saved_t = current_token;
        Token nxt = get_next_token(source);
        if (nxt.type == TOK_WALRUS || nxt.type == TOK_ASSIGN) {
            current_token = get_next_token(source);
            Node* expr = parse_expression(source);
            Node* let_n = create_node(NODE_LET, saved_t.value, 0);
            if (expr) add_child(let_n, expr);
            return let_n;
        }
        *source = saved_s;
        current_token = saved_t;
    }
    return parse_expression(source);
}

static void parse_bu_const_decl(const char** source) {
    current_token = get_next_token(source); // mange CONST
    char cname[64] = "";
    if (current_token.type == TOK_IDENTIFIER) {
        snprintf(cname, sizeof(cname), "%.63s", current_token.value);
        current_token = get_next_token(source);
    }
    if (current_token.type == TOK_COLON) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_IDENTIFIER) current_token = get_next_token(source);
    }
    if (current_token.type == TOK_WALRUS || current_token.type == TOK_ASSIGN) {
        current_token = get_next_token(source);
    }
    int neg = 0;
    if (current_token.type == TOK_MINUS) {
        neg = 1;
        current_token = get_next_token(source);
    }
    int val = 0;
    if (current_token.type == TOKEN_NUMBER) {
        val = atoi(current_token.value);
        if (neg) val = -val;
        current_token = get_next_token(source);
    } else if (current_token.type == TOK_IDENTIFIER) {
        bu_find_const(current_token.value, &val, NULL);
        if (neg) val = -val;
        current_token = get_next_token(source);
    }
    if (cname[0]) bu_add_const(cname, val);
    if (current_token.type == TOK_SEMICOLON) current_token = get_next_token(source);
}

static void parse_bu_enum_decl(const char** source) {
    current_token = get_next_token(source); // mange ENUM
    if (current_token.type == TOK_IDENTIFIER) current_token = get_next_token(source); // nom enum
    int next_val = 0;
    while (current_token.type != TOK_EOF && current_token.type != TOK_END) {
        if (current_token.type == TOK_IDENTIFIER) {
            char ename[64];
            snprintf(ename, sizeof(ename), "%.63s", current_token.value);
            current_token = get_next_token(source);
            if (current_token.type == TOK_ASSIGN || current_token.type == TOK_WALRUS) {
                current_token = get_next_token(source);
                int neg = 0;
                if (current_token.type == TOK_MINUS) { neg = 1; current_token = get_next_token(source); }
                if (current_token.type == TOKEN_NUMBER) {
                    next_val = atoi(current_token.value);
                    if (neg) next_val = -next_val;
                    current_token = get_next_token(source);
                }
            }
            bu_add_const(ename, next_val++);
        } else {
            current_token = get_next_token(source);
        }
        if (current_token.type == TOK_COMMA || current_token.type == TOK_SEMICOLON) {
            current_token = get_next_token(source);
        }
    }
    if (current_token.type == TOK_END) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_ENUM_KW) current_token = get_next_token(source);
    }
}

static void parse_bu_record_decl(const char** source) {
    current_token = get_next_token(source); // mange RECORD
    char rname[64] = "REC";
    if (current_token.type == TOK_IDENTIFIER) {
        snprintf(rname, sizeof(rname), "%.63s", current_token.value);
        current_token = get_next_token(source);
    }
    BuRecordDef* rec = NULL;
    if (bu_record_count < 64) {
        rec = &bu_records[bu_record_count++];
        memset(rec, 0, sizeof(*rec));
        snprintf(rec->name, sizeof(rec->name), "%.63s", rname);
    }
    int cur_off = 0;
    while (current_token.type != TOK_EOF && current_token.type != TOK_END) {
        if (current_token.type == TOK_IDENTIFIER) {
            char fname[64];
            snprintf(fname, sizeof(fname), "%.63s", current_token.value);
            current_token = get_next_token(source);
            int field_sz = 8; // Alignement souverain 8 octets (64-bit)
            if (current_token.type == TOK_COLON) {
                current_token = get_next_token(source);
                if (current_token.type == TOK_IDENTIFIER) {
                    current_token = get_next_token(source);
                    if (current_token.type == TOK_LPAREN) {
                        current_token = get_next_token(source);
                        if (current_token.type == TOKEN_NUMBER) {
                            int req = atoi(current_token.value);
                            if (req > 8) field_sz = (req + 7) & ~7;
                            current_token = get_next_token(source);
                        }
                        if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
                    }
                }
            }
            if (rec && rec->field_count < 32) {
                int idx = rec->field_count++;
                snprintf(rec->fields[idx], sizeof(rec->fields[idx]), "%.63s", fname);
                rec->field_offsets[idx] = cur_off;
            }
            cur_off += field_sz;
        } else {
            current_token = get_next_token(source);
        }
        if (current_token.type == TOK_COMMA || current_token.type == TOK_SEMICOLON) {
            current_token = get_next_token(source);
        }
    }
    if (rec) {
        rec->total_size = (cur_off > 0) ? cur_off : 8;
        char sz_const[80];
        snprintf(sz_const, sizeof(sz_const), "SIZEOF_%.63s", rec->name);
        bu_add_const(sz_const, rec->total_size);
    }
    if (current_token.type == TOK_END) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_RECORD) current_token = get_next_token(source);
    }
}

static void parse_bu_data_section(const char** source) {
    current_token = get_next_token(source); // mange DATA
    while (current_token.type != TOK_EOF && current_token.type != TOK_END) {
        if (current_token.type == TOK_RECORD) {
            parse_bu_record_decl(source);
        } else if (current_token.type == TOK_ENUM_KW) {
            parse_bu_enum_decl(source);
        } else if (current_token.type == TOK_CONST_KW) {
            parse_bu_const_decl(source);
        } else {
            current_token = get_next_token(source);
        }
    }
    if (current_token.type == TOK_END) {
        current_token = get_next_token(source);
        if (current_token.type == TOK_DATA) current_token = get_next_token(source);
    }
}

static Node* parse_bu_routine(const char** source, TokenType kind_tok) {
    int in_silicon = (kind_tok == TOK_SILICON);
    current_token = get_next_token(source); // mange SILICON / MATH / PROC / MAIN

    char fname[128] = "main";
    if (kind_tok != TOK_MAIN_KW) {
        if (current_token.type == TOK_IDENTIFIER) {
            snprintf(fname, sizeof(fname), "%.127s", current_token.value);
            current_token = get_next_token(source);
        }
    }

    Node* func = create_node(NODE_FUNC, fname, 0);
    if (current_token.type == TOK_LPAREN) {
        current_token = get_next_token(source); // mange '('
        while (current_token.type != TOK_RPAREN && current_token.type != TOK_EOF) {
            if (current_token.type == TOK_IDENTIFIER) {
                add_child(func, create_node(NODE_ARG, current_token.value, 0));
                current_token = get_next_token(source);
                if (current_token.type == TOK_COLON) {
                    current_token = get_next_token(source);
                    if (current_token.type == TOK_IDENTIFIER || current_token.type == TOK_MATH ||
                        current_token.type == TOK_SILICON || current_token.type == TOK_RECORD) {
                        current_token = get_next_token(source);
                    }
                }
            } else {
                current_token = get_next_token(source);
            }
            if (current_token.type == TOK_COMMA) current_token = get_next_token(source);
        }
        if (current_token.type == TOK_RPAREN) current_token = get_next_token(source);
    }

    if (current_token.type == TOK_GIVES) {
        current_token = get_next_token(source); // mange GIVES
        if (current_token.type == TOK_IDENTIFIER || current_token.type == TOK_MATH ||
            current_token.type == TOK_SILICON) {
            current_token = get_next_token(source); // mange type de retour
        }
    }

    Node* body = parse_bu_block_until(source, in_silicon, 0);
    add_child(func, body);

    if (current_token.type == TOK_END) {
        current_token = get_next_token(source);
        if (current_token.type == kind_tok) {
            current_token = get_next_token(source);
        }
    }
    return func;
}

static void parse_app_into(const char** source, Node* program_node);

static void resolve_string_import(const char* rel_path, Node* program_node) {
    if (!rel_path || !*rel_path) return;
    size_t rlen = strlen(rel_path);
    if (rlen < 5 || strcmp(rel_path + rlen - 4, ".phx") != 0) return;

    char full_path[512];
    FILE* f = NULL;
    if (rel_path[0] == '/') {
        snprintf(full_path, sizeof(full_path), "%.511s", rel_path);
        if (is_file_already_imported(full_path)) return;
        f = fopen(full_path, "rb");
    } else {
        snprintf(full_path, sizeof(full_path), "%.250s/%.250s", parser_base_dir, rel_path);
        if (is_file_already_imported(full_path)) return;
        f = fopen(full_path, "rb");
        if (!f) {
            f = fopen(rel_path, "rb");
            if (f) {
                snprintf(full_path, sizeof(full_path), "%.511s", rel_path);
                if (is_file_already_imported(full_path)) { fclose(f); return; }
            }
        }
        for (int i = 0; !f && i < parser_include_dir_count; i++) {
            snprintf(full_path, sizeof(full_path), "%.250s/%.250s", parser_include_dirs[i], rel_path);
            if (is_file_already_imported(full_path)) return;
            f = fopen(full_path, "rb");
        }
    }
    if (!f) return;
    mark_file_imported(full_path);

    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz <= 0 || fsz > 2 * 1024 * 1024) {
        fclose(f);
        return;
    }
    char* buf = (char*)malloc((size_t)fsz + 1);
    if (!buf) {
        fclose(f);
        return;
    }
    size_t rd = fread(buf, 1, (size_t)fsz, f);
    buf[rd] = '\0';
    fclose(f);

    Token saved_tok = current_token;
    LexerContext saved_lex = lexer_save_context();
    if (parser_import_depth < 16) {
        snprintf(parser_import_stack[parser_import_depth++], 256, "%.255s", lexer_get_filename());
    }
    lexer_set_source(buf, full_path);
    const char* sub_src = buf;
    current_token = get_next_token(&sub_src);
    parse_app_into(&sub_src, program_node);
    if (parser_import_depth > 0) parser_import_depth--;
    lexer_restore_context(saved_lex);
    current_token = saved_tok;
    free(buf);
}

static void parse_app_into(const char** source, Node* program_node) {
    while (current_token.type != TOK_EOF) {
        if (current_token.type == TOK_PROGRAM) {
            current_token = get_next_token(source); // mange PROGRAM
            if (current_token.type != TOK_EOF) {
                current_token = get_next_token(source);
                while (current_token.type == TOK_DOT) {
                    current_token = get_next_token(source);
                    if (current_token.type != TOK_EOF) current_token = get_next_token(source);
                }
            }
        } else if (current_token.type == TOK_USE_KW) {
            current_token = get_next_token(source); // mange USE
            char upath[256] = "";
            if (current_token.type != TOK_EOF) {
                snprintf(upath, sizeof(upath), "%.255s", current_token.value);
                current_token = get_next_token(source);
                while (current_token.type == TOK_DOT) {
                    current_token = get_next_token(source);
                    if (current_token.type != TOK_EOF) current_token = get_next_token(source);
                }
            }
            add_child(program_node, create_node(NODE_IMPORT, upath, 0));
        } else if (current_token.type == TOK_END) {
            current_token = get_next_token(source); // mange END PROGRAM
            if (current_token.type == TOK_PROGRAM) current_token = get_next_token(source);
        } else if (current_token.type == TOK_DATA) {
            parse_bu_data_section(source);
        } else if (current_token.type == TOK_RECORD) {
            parse_bu_record_decl(source);
        } else if (current_token.type == TOK_ENUM_KW) {
            parse_bu_enum_decl(source);
        } else if (current_token.type == TOK_CONST_KW) {
            parse_bu_const_decl(source);
        } else if (current_token.type == TOK_SILICON || current_token.type == TOK_MATH ||
                   current_token.type == TOK_PROC || current_token.type == TOK_MAIN_KW) {
            Node* fn_node = parse_bu_routine(source, current_token.type);
            if (fn_node) add_child(program_node, fn_node);
            if (parse_error_count > 0) break;
        } else if (current_token.type == TOK_PUB || current_token.type == TOK_EXPORT || current_token.type == TOK_PRIV) {
            int top_vis = (current_token.type == TOK_PUB) ? VIS_PUB
                        : (current_token.type == TOK_EXPORT) ? VIS_EXPORT
                        : VIS_PRIV;
            current_token = get_next_token(source);
            if (current_token.type == TOK_FN) {
                Node* fn_n = parse_function(source);
                if (fn_n) { fn_n->visibility = top_vis; add_child(program_node, fn_n); }
            } else if (current_token.type == TOK_MODULE) {
                Node* m_n = parse_module(source);
                if (m_n) { m_n->visibility = top_vis; add_child(program_node, m_n); }
            } else if (current_token.type == TOK_STRUCT) {
                Node* s_n = parse_ebnf_struct(source);
                if (s_n) { s_n->visibility = top_vis; add_child(program_node, s_n); }
            } else if (current_token.type == TOK_ENUM) {
                Node* e_n = parse_ebnf_enum(source);
                if (e_n) { e_n->visibility = top_vis; add_child(program_node, e_n); }
            } else if (current_token.type == TOK_LET || current_token.type == TOK_CONST || current_token.type == TOK_STATIC) {
                Node* l_n = parse_statement(source);
                if (l_n) { l_n->visibility = top_vis; add_child(program_node, l_n); }
            }
        } else if (current_token.type == TOK_EXTERN) {
            Node* ex = parse_extern_decl(source);
            if (ex) add_child(program_node, ex);
        } else if (current_token.type == TOK_STRUCT) {
            Node* st = parse_ebnf_struct(source);
            if (st) add_child(program_node, st);
        } else if (current_token.type == TOK_ENUM) {
            Node* en = parse_ebnf_enum(source);
            if (en) add_child(program_node, en);
        } else if (current_token.type == TOK_INTERFACE) {
            Node* iface = parse_ebnf_interface(source);
            if (iface) add_child(program_node, iface);
        } else if (current_token.type == TOK_IMPORT) {
            Node* imp_node = parse_import(source);
            if (imp_node) {
                add_child(program_node, imp_node);
                if (imp_node->name) {
                    resolve_dotted_import(imp_node->name, program_node);
                }
            }
            if (parse_error_count > 0) break;
        } else if (current_token.type == TOK_CONFIG || current_token.type == TOK_SETTINGS) {
            Node* cfg_node = parse_config_or_settings(source);
            if (cfg_node) add_child(program_node, cfg_node);
            if (parse_error_count > 0) break;
        } else if (current_token.type == TOK_TYPE) {
            Node* td = parse_type_decl(source);
            if (td) add_child(program_node, td);
            if (parse_error_count > 0) break;
        } else if (current_token.type == TOK_IDENTIFIER && strcmp(current_token.value, "typedef") == 0) {
            Node* td = parse_typedef_decl(source);
            if (td) add_child(program_node, td);
            if (parse_error_count > 0) break;
        } else if (current_token.type == TOK_VIEW) {
            Node* view_node = parse_view(source);
            if (view_node) add_child(program_node, view_node);
            if (parse_error_count > 0) break;
        } else if (current_token.type == TOK_COMPONENT) {
            Node* comp_node = parse_component(source);
            if (comp_node) add_child(program_node, comp_node);
            if (parse_error_count > 0) break;
        } else if (current_token.type == TOK_MODULE) {
            Node* mod_node = parse_module(source);
            if (mod_node) add_child(program_node, mod_node);
            if (parse_error_count > 0) break;
        } else if (current_token.type == TOK_FN) {
            Node* func_node = parse_function(source);
            if (func_node) add_child(program_node, func_node);
            if (parse_error_count > 0) break;
        } else if (current_token.type == TOK_IF || current_token.type == TOK_LET ||
                   current_token.type == TOK_MUT || current_token.type == TOK_CONST ||
                   current_token.type == TOK_STATIC || current_token.type == TOK_SEQ ||
                   current_token.type == TOK_VEC || current_token.type == TOK_ASM ||
                   current_token.type == TOK_TRY || current_token.type == TOK_PANIC ||
                   current_token.type == TOK_DEFER || current_token.type == TOK_MATCH ||
                   current_token.type == TOK_FOR || current_token.type == TOK_RETURN ||
                   current_token.type == TOK_WHILE || current_token.type == TOKEN_ASTERISK ||
                   current_token.type == TOK_IDENTIFIER) {
            Node* stmt_node = parse_statement(source);
            if (stmt_node) add_child(program_node, stmt_node);
            if (parse_error_count > 0) break;
        } else {
            char errbuf[512];
            snprintf(errbuf, sizeof(errbuf), "CRITICAL: Erreur de grammaire à la racine. Attendu PROGRAM/SILICON/MATH/PROC/MAIN ou module/view/import, reçu %d ('%s')",
                     current_token.type, current_token.value);
            record_parse_error(errbuf);
            break;
        }
    }
}

Node* parse_app(const char** source) {
    parse_error_count = 0;
    last_parse_error[0] = '\0';
    last_parse_err_line = 1;
    last_parse_err_col = 1;
    last_parse_err_file[0] = '\0';
    parser_import_depth = 0;
    if (source && *source) {
        lexer_set_source(*source, parser_root_file[0] ? parser_root_file : "<source>");
    }
    bu_const_count = 0;
    bu_record_count = 0;
    imported_file_count = 0;
    if (parser_root_file[0]) mark_file_imported(parser_root_file);
    for (int pm = 0; pm < premarked_file_count; pm++) {
        if (!is_file_already_imported(premarked_files[pm])) {
            mark_file_imported(premarked_files[pm]);
        }
    }
    // Constantes ABI universelles (normalisation_abi.md + kernel_core.phx)
    bu_add_const("SUCCESS", 0);
    bu_add_const("VALID", 1);
    bu_add_const("INVALID", 0);
    bu_add_const("ERR_GENERIC", 1);
    bu_add_const("ERR_NOT_FOUND", 2);
    bu_add_const("ERR_NO_DATA", 3);
    bu_add_const("ERR_ACCESS", 4);
    bu_add_const("ERR_OOM", 5);
    bu_add_const("ERR_QUANTIZATION", 6);
    bu_add_const("ERR_DIM_MISMATCH", 7);
    bu_add_const("ERR_INVALID_OPCODE", 8);
    bu_add_const("ERR_STACK_OVERFLOW", 9);
    bu_add_const("ERR_DIVIDE_BY_ZERO", 10);
    bu_add_const("ERR_SIGN_INVALID", 11);
    bu_add_const("ERR_DISK_FULL", 12);
    bu_add_const("ERR_TIMEOUT", 13);
    bu_add_const("ERR_IRQ_LOCKED", 14);
    bu_add_const("ERR_BAD_HEADER", 15);
    bu_add_const("ERR_PROCESS_TERMINATED", 16);
    bu_add_const("ERR_LOGIC_FAULT", 17);
    bu_add_const("ERR_SYSTEM_FAILURE", 18);
    bu_add_const("ERR_SECURITY_VIOLATION", 19);
    bu_add_const("ERR_COMPILER_CORRUPTION", 20);
    bu_add_const("ERR_SEMANTIC_SAFETY_VIOLATION", 21);
    bu_add_const("ERR_LOGIC_INVALID", 22);
    bu_add_const("ERR_UNTRUSTED_PACKAGE", 23);
    bu_add_const("ERR_INVARIANT_VIOLATION", 24);
    bu_add_const("ERR_BUNDLE_INVALID", 25);
    bu_add_const("ERR_RENDER_POLICY_VIOLATION", 26);
    bu_add_const("ERR_CORRUPT_TRACE", 27);
    bu_add_const("ERR_ACCESS_VIOLATION", 4);
    bu_add_const("ERR_FORBIDDEN_ACCESS", 4);
    bu_add_const("ERR_MEMORY_CORRUPTION", 28);
    bu_add_const("ERR_RENDER_OOB", 29);
    bu_add_const("ERR_OUT_OF_MEMORY", 5);
    bu_add_const("SYS_WRITE", 1);
    bu_add_const("SYS_READ", 2);
    bu_add_const("SYS_ALLOC", 3);
    bu_add_const("SYS_FREE", 2);
    bu_add_const("SYS_EXIT", 4);
    bu_add_const("SYS_SPAWN", 5);
    bu_add_const("SYS_OPEN", 6);
    bu_add_const("SYS_CLOSE", 7);
    bu_add_const("SYS_MEM_COPY", 8);
    bu_add_const("SYS_EXECUTE_ARENA", 9);
    bu_add_const("SYS_NET_CONNECT", 10);
    bu_add_const("SYS_NET_SEND", 11);
    bu_add_const("SYS_NET_CLOSE", 12);
    bu_add_const("SYS_SQL_EXEC", 20);
    bu_add_const("SYS_AFX_COMMIT", 30);
    bu_add_const("SYS_AFX_WRITE", 31);
    bu_add_const("SYS_AFX_GET_LAST_HASH", 32);
    bu_add_const("SYS_BUNDLE_INSTALL", 33);
    bu_add_const("SYS_NEURO_INFER", 34);
    bu_add_const("SYS_RENDER_DISPLAY", 40);
    bu_add_const("SYS_RENDER_COMMIT", 41);
    bu_add_const("SYS_RENDER_GPU_DMA", 42);
    bu_add_const("CR_PERF_CYCLES", 0);
    bu_add_const("CR_NEURO_COUNT", 1);
    bu_add_const("CR_MEM_OPS", 2);
    bu_add_const("EVENT_TYPE_PROFILE", 1);
    bu_add_const("RULE_TRANSACTION", 1);
    bu_add_const("MAX_BINARY_SIZE", 1048576);
    bu_add_const("OP_PUSH", 1);
    bu_add_const("OP_CALL", 2);
    bu_add_const("OP_MOV", 3);
    bu_add_const("OP_SYSCALL", 4);
    bu_add_const("MAX_TOKENS", 4096);
    bu_add_const("TOKEN_EOF", 0);
    bu_add_const("TOKEN_IDENTIFIER", 1);
    bu_add_const("TOKEN_LET", 2);
    bu_add_const("TOKEN_ASSIGN", 10);
    bu_add_const("TOKEN_IMPORT", 11);
    bu_add_const("TOKEN_PLUS", 20);
    bu_add_const("TOKEN_MOINS", 21);
    bu_add_const("TOKEN_MULT", 22);
    bu_add_const("TOKEN_DIV", 23);
    bu_add_const("TOKEN_EGAL", 24);
    bu_add_const("TOKEN_LT", 25);
    bu_add_const("TOKEN_GT", 26);
    bu_add_const("NODE_NOMBRE", 1);
    bu_add_const("NODE_IDENT", 2);
    bu_add_const("NODE_STRING", 3);
    bu_add_const("NODE_BINOP", 4);
    bu_add_const("NODE_LET", 9);
    bu_add_const("NODE_IF", 10);
    bu_add_const("NODE_WHILE", 11);
    bu_add_const("NODE_FN", 12);
    bu_add_const("NODE_APPEL", 13);
    bu_add_const("NODE_RETURN", 14);
    bu_add_const("NODE_ASM", 15);
    bu_add_const("NODE_FACT", 16);
    bu_add_const("NODE_RULE", 17);
    bu_add_const("NODE_QUERY", 18);
    bu_add_const("NODE_UNIFY", 19);
    bu_add_const("NODE_IMPORT", 20);
    bu_add_const("NODE_MODULE", 21);
    // Constantes Math & Quantum standard
    bu_add_float_const("PI", "3.14159265");
    bu_add_float_const("TAU", "6.28318530");
    bu_add_const("Hadamard", 1);
    bu_add_const("PauliX", 2);
    bu_add_const("PauliY", 3);
    bu_add_const("PauliZ", 4);
    bu_add_const("CNOT", 5);
    bu_add_const("Swap", 6);
    // Constantes Système (System.LiveSetup / System.Recovery)
    bu_add_const("MODE_NORMAL", 0);
    bu_add_const("MODE_SETUP", 1);
    bu_add_const("MODE_RECOVERY", 2);
    bu_add_const("NULL", 0);
    bu_add_const("NIL", 0);
    // Constantes POSIX / mmap / I/O système
    bu_add_const("PROT_NONE", 0);
    bu_add_const("PROT_READ", 1);
    bu_add_const("PROT_WRITE", 2);
    bu_add_const("PROT_EXEC", 4);
    bu_add_const("MAP_SHARED", 1);
    bu_add_const("MAP_PRIVATE", 2);
    bu_add_const("MAP_FIXED", 16);
    bu_add_const("MAP_ANONYMOUS", 32);
    bu_add_const("MAP_ANON", 32);
    bu_add_const("O_RDONLY", 0);
    bu_add_const("O_WRONLY", 1);
    bu_add_const("O_RDWR", 2);
    bu_add_const("O_CREAT", 64);
    bu_add_const("O_TRUNC", 512);
    bu_add_const("O_APPEND", 1024);
    bu_add_const("SEEK_SET", 0);
    bu_add_const("SEEK_CUR", 1);
    bu_add_const("SEEK_END", 2);
    bu_add_str_const("ROOT_KERNEL_PATH", "/boot/phoenix.kernel");
    in_condition_expr = 0;
    current_token = get_next_token(source);
    
    Node* program_node = create_node(NODE_PROGRAM, "program", 0);
    parse_app_into(source, program_node);

    if (parse_error_count > 0) {
        return NULL;
    }
    
    return program_node;
}
