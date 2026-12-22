// bootstrap.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

// --- TYPES DE TOKENS ---
typedef enum {
    TOKEN_EOF = 0,
    TOKEN_IDENT = 1,
    TOKEN_INT = 2,
    TOKEN_LET = 15,
    TOKEN_RETURN = 17,
    TOKEN_ASSIGN = 40,
    TOKEN_PLUS = 41,
    TOKEN_MINUS = 42,
    TOKEN_STAR = 43,
    TOKEN_SLASH = 44,
    TOKEN_COLON = 50,
    TOKEN_SEMICOLON = 51
} TokenType;

typedef struct {
    TokenType type;
    char lexeme[256];
    int position;
} Token;

// --- ANALYSEUR LEXICAL (LEXER) ---
typedef struct {
    const char *source;
    int cursor;
    int length;
} Lexer;

void lexer_init(Lexer *l, const char *source) {
    l->source = source;
    l->cursor = 0;
    l->length = strlen(source);
}

Token lexer_next_token(Lexer *l) {
    while (l->cursor < l->length) {
        char c = l->source[l->cursor];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            l->cursor++;
            continue;
        }
        // Sauter les commentaires (//)
        if (c == '/' && l->cursor + 1 < l->length && l->source[l->cursor + 1] == '/') {
            while (l->cursor < l->length && l->source[l->cursor] != '\n') {
                l->cursor++;
            }
            continue;
        }
        break;
    }

    if (l->cursor >= l->length) {
        Token t = {TOKEN_EOF, "", l->cursor};
        return t;
    }

    int start = l->cursor;
    char c = l->source[l->cursor++];

    // Identifiants et mots-clés
    if (isalpha(c) || c == '_') {
        while (l->cursor < l->length && (isalnum(l->source[l->cursor]) || l->source[l->cursor] == '_')) {
            l->cursor++;
        }
        int len = l->cursor - start;
        if (len > 255) len = 255;
        Token t;
        t.type = TOKEN_IDENT;
        strncpy(t.lexeme, &l->source[start], len);
        t.lexeme[len] = '\0';
        t.position = start;

        if (strcmp(t.lexeme, "let") == 0) t.type = TOKEN_LET;
        else if (strcmp(t.lexeme, "return") == 0) t.type = TOKEN_RETURN;
        return t;
    }

    // Nombres entiers
    if (isdigit(c)) {
        while (l->cursor < l->length && isdigit(l->source[l->cursor])) {
            l->cursor++;
        }
        int len = l->cursor - start;
        if (len > 255) len = 255;
        Token t;
        t.type = TOKEN_INT;
        strncpy(t.lexeme, &l->source[start], len);
        t.lexeme[len] = '\0';
        t.position = start;
        return t;
    }

    // Opérateurs et ponctuation
    Token t;
    t.position = start;
    t.lexeme[0] = c;
    t.lexeme[1] = '\0';

    switch (c) {
        case '=': t.type = TOKEN_ASSIGN; break;
        case '+': t.type = TOKEN_PLUS; break;
        case '-': t.type = TOKEN_MINUS; break;
        case '*': t.type = TOKEN_STAR; break;
        case '/': t.type = TOKEN_SLASH; break;
        case ':': t.type = TOKEN_COLON; break;
        case ';': t.type = TOKEN_SEMICOLON; break;
        default:
            fprintf(stderr, "Erreur: Caractère invalide détecté : '%c' à la position %d\n", c, start);
            exit(1);
    }
    return t;
}

// --- STRUCTURES DE L'AST ---
typedef enum {
    AST_PRIMARY,
    AST_BINARY,
    AST_LET,
    AST_RETURN
} ASTNodeType;

struct ASTNode;

typedef struct {
    struct ASTNode *left;
    struct ASTNode *right;
    TokenType op;
} ASTBinary;

typedef struct {
    char name[256];
    struct ASTNode *expr;
} ASTLet;

typedef struct {
    struct ASTNode *expr;
} ASTReturn;

typedef struct ASTNode {
    ASTNodeType type;
    Token token; // Utilisé pour PRIMARY et les opérateurs
    union {
        ASTBinary binary;
        ASTLet let_stmt;
        ASTReturn return_stmt;
    } as;
} ASTNode;

// --- ANALYSEUR SYNTAXIQUE (PARSER) ---
typedef struct {
    Lexer *lexer;
    Token current_token;
} Parser;

void parser_init(Parser *p, Lexer *lexer) {
    p->lexer = lexer;
    p->current_token = lexer_next_token(lexer);
}

void parser_advance(Parser *p) {
    p->current_token = lexer_next_token(p->lexer);
}

Token parser_consume(Parser *p, TokenType expected_type) {
    if (p->current_token.type == expected_type) {
        Token tok = p->current_token;
        parser_advance(p);
        return tok;
    }
    fprintf(stderr, "Erreur Syntaxique : Attendu %d, reçu %d à la position %d\n", 
            expected_type, p->current_token.type, p->current_token.position);
    exit(1);
}

ASTNode* boot_parse_primary(Parser *p) {
    Token tok = p->current_token;
    if (tok.type == TOKEN_IDENT || tok.type == TOKEN_INT) {
        parser_advance(p);
        ASTNode *node = malloc(sizeof(ASTNode));
        node->type = AST_PRIMARY;
        node->token = tok;
        return node;
    }
    fprintf(stderr, "Erreur: Expression attendue manquante à la position %d.\n", tok.position);
    exit(1);
}

ASTNode* boot_parse_multiplicative(Parser *p) {
    ASTNode *expr = boot_parse_primary(p);
    while (p->current_token.type == TOKEN_STAR || p->current_token.type == TOKEN_SLASH) {
        Token op = p->current_token;
        parser_advance(p);
        ASTNode *right = boot_parse_primary(p);
        
        ASTNode *node = malloc(sizeof(ASTNode));
        node->type = AST_BINARY;
        node->token = op;
        node->as.binary.left = expr;
        node->as.binary.right = right;
        node->as.binary.op = op.type;
        expr = node;
    }
    return expr;
}

ASTNode* boot_parse_additive(Parser *p) {
    ASTNode *expr = boot_parse_multiplicative(p);
    while (p->current_token.type == TOKEN_PLUS || p->current_token.type == TOKEN_MINUS) {
        Token op = p->current_token;
        parser_advance(p);
        ASTNode *right = boot_parse_multiplicative(p);
        
        ASTNode *node = malloc(sizeof(ASTNode));
        node->type = AST_BINARY;
        node->token = op;
        node->as.binary.left = expr;
        node->as.binary.right = right;
        node->as.binary.op = op.type;
        expr = node;
    }
    return expr;
}

ASTNode* boot_parse_statement(Parser *p) {
    if (p->current_token.type == TOKEN_LET) {
        parser_advance(p);
        Token name_tok = parser_consume(p, TOKEN_IDENT);
        parser_consume(p, TOKEN_COLON);
        parser_consume(p, TOKEN_IDENT); // Type (ex: u32)
        parser_consume(p, TOKEN_ASSIGN);
        ASTNode *expr = boot_parse_additive(p);
        parser_consume(p, TOKEN_SEMICOLON);

        ASTNode *node = malloc(sizeof(ASTNode));
        node->type = AST_LET;
        strncpy(node->as.let_stmt.name, name_tok.lexeme, 256);
        node->as.let_stmt.expr = expr;
        return node;
    }
    if (p->current_token.type == TOKEN_RETURN) {
        parser_advance(p);
        ASTNode *expr = boot_parse_additive(p);
        parser_consume(p, TOKEN_SEMICOLON);

        ASTNode *node = malloc(sizeof(ASTNode));
        node->type = AST_RETURN;
        node->as.return_stmt.expr = expr;
        return node;
    }
    fprintf(stderr, "Erreur: Instruction non reconnue à la position %d.\n", p->current_token.position);
    exit(1);
}

// --- GÉNÉRATEUR DE CODE (CODEGEN) ---
typedef struct {
    unsigned char *bytes;
    size_t size;
    size_t capacity;
    char locals[256][256];
    int local_count;
} Codegen;

void codegen_init(Codegen *cg) {
    cg->capacity = 1024;
    cg->bytes = malloc(cg->capacity);
    cg->size = 0;
    cg->local_count = 0;
}

void codegen_emit_byte(Codegen *cg, unsigned char b) {
    if (cg->size >= cg->capacity) {
        cg->capacity *= 2;
        cg->bytes = realloc(cg->bytes, cg->capacity);
    }
    cg->bytes[cg->size++] = b;
}

void codegen_emit_u32(Codegen *cg, unsigned int value) {
    codegen_emit_byte(cg, (value >> 24) & 0xFF);
    codegen_emit_byte(cg, (value >> 16) & 0xFF);
    codegen_emit_byte(cg, (value >> 8) & 0xFF);
    codegen_emit_byte(cg, value & 0xFF);
}

int codegen_get_local_index(Codegen *cg, const char *name) {
    for (int i = 0; i < cg->local_count; i++) {
        if (strcmp(cg->locals[i], name) == 0) {
            return i;
        }
    }
    if (cg->local_count < 256) {
        strncpy(cg->locals[cg->local_count], name, 256);
        return cg->local_count++;
    }
    fprintf(stderr, "Erreur: Trop de variables locales.\n");
    exit(1);
}

void gen_expression(Codegen *cg, ASTNode *node) {
    if (node->type == AST_PRIMARY) {
        if (node->token.type == TOKEN_INT) {
            codegen_emit_byte(cg, 0x01); // OP_CONST
            codegen_emit_u32(cg, (unsigned int)atoi(node->token.lexeme));
        } else if (node->token.type == TOKEN_IDENT) {
            codegen_emit_byte(cg, 0x21); // OP_LOAD
            codegen_emit_byte(cg, (unsigned char)codegen_get_local_index(cg, node->token.lexeme));
        }
    } else if (node->type == AST_BINARY) {
        gen_expression(cg, node->as.binary.left);
        gen_expression(cg, node->as.binary.right);
        
        switch (node->as.binary.op) {
            case TOKEN_PLUS:  codegen_emit_byte(cg, 0x10); break; // OP_ADD
            case TOKEN_MINUS: codegen_emit_byte(cg, 0x11); break; // OP_SUB
            case TOKEN_STAR:  codegen_emit_byte(cg, 0x12); break; // OP_MUL
            case TOKEN_SLASH: codegen_emit_byte(cg, 0x13); break; // OP_DIV
            default: break;
        }
    }
}

void codegen_compile(Codegen *cg, ASTNode **statements, int count) {
    for (int i = 0; i < count; i++) {
        ASTNode *stmt = statements[i];
        if (stmt->type == AST_LET) {
            gen_expression(cg, stmt->as.let_stmt.expr);
            codegen_emit_byte(cg, 0x20); // OP_STORE
            codegen_emit_byte(cg, (unsigned char)codegen_get_local_index(cg, stmt->as.let_stmt.name));
        } else if (stmt->type == AST_RETURN) {
            gen_expression(cg, stmt->as.return_stmt.expr);
            codegen_emit_byte(cg, 0x30); // OP_RET
            codegen_emit_byte(cg, 0x00); // OP_HALT
        }
    }
}

// --- POINT D'ENTRÉE ---
int boot_main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <fichier.phx>\n", argv[0]);
        return 1;
    }

    FILE *f = fopen(argv[1], "r");
    if (!f) {
        fprintf(stderr, "Erreur: Impossible d'ouvrir le fichier %s\n", argv[1]);
        return 1;
    }

    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);

    char *code_source = malloc(length + 1);
    fread(code_source, 1, length, f);
    code_source[length] = '\0';
    fclose(f);

    Lexer lexer;
    lexer_init(&lexer, code_source);

    Parser parser;
    parser_init(&parser, &lexer);

    ASTNode *statements[256];
    int stmt_count = 0;

    while (parser.current_token.type != TOKEN_EOF) {
        if (stmt_count < 256) {
            statements[stmt_count++] = boot_parse_statement(&parser);
        } else {
            fprintf(stderr, "Erreur: Trop d'instructions dans le programme.\n");
            break;
        }
    }

    Codegen codegen;
    codegen_init(&codegen);
    codegen_compile(&codegen, statements, stmt_count);

    FILE *out = fopen("output.bin", "wb");
    if (!out) {
        fprintf(stderr, "Erreur: Impossible d'écrire dans 'output.bin'\n");
        free(code_source);
        return 1;
    }
    fwrite(codegen.bytes, 1, codegen.size, out);
    fclose(out);

    printf("Compilation réussie ! Fichier 'output.bin' généré avec succès (%zu octets).\n", codegen.size);

    free(code_source);
    free(codegen.bytes);
    return 0;
}
