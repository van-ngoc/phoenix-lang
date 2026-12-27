//src/lexer.c
#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "lexer.h"

static LexerContext g_lex_ctx = { NULL, NULL, 1, 1, "<source>" };

void lexer_set_source(const char* buf_start, const char* filename) {
    g_lex_ctx.buf_start = buf_start;
    g_lex_ctx.last_pos  = buf_start;
    g_lex_ctx.last_line = 1;
    g_lex_ctx.last_col  = 1;
    snprintf(g_lex_ctx.filename, sizeof(g_lex_ctx.filename), "%.255s",
             (filename && *filename) ? filename : "<source>");
}

LexerContext lexer_save_context(void) {
    return g_lex_ctx;
}

void lexer_restore_context(LexerContext ctx) {
    g_lex_ctx = ctx;
}

const char* lexer_get_filename(void) {
    return g_lex_ctx.filename[0] ? g_lex_ctx.filename : "<source>";
}

static SourceLocation lexer_compute_loc(const char* target) {
    SourceLocation loc = { 1, 1 };
    if (!target || !g_lex_ctx.buf_start || target < g_lex_ctx.buf_start) {
        return loc;
    }
    const char* p = g_lex_ctx.buf_start;
    int line = 1;
    int col = 1;
    if (g_lex_ctx.last_pos && g_lex_ctx.last_pos >= g_lex_ctx.buf_start && target >= g_lex_ctx.last_pos) {
        p = g_lex_ctx.last_pos;
        line = g_lex_ctx.last_line;
        col = g_lex_ctx.last_col;
    }
    while (p < target && *p != '\0') {
        if (*p == '\n') {
            line++;
            col = 1;
        } else {
            col++;
        }
        p++;
    }
    g_lex_ctx.last_pos = p;
    g_lex_ctx.last_line = line;
    g_lex_ctx.last_col = col;
    loc.line = line;
    loc.column = col;
    return loc;
}

Token get_next_token(const char** source) {
    // 1. Sauter les espaces et les commentaires (en mémorisant les retours à la ligne)
    int saw_newline = 0;
    while (**source != '\0') {
        if (**source == '\n') {
            saw_newline = 1;
            (*source)++;
        } else if (**source == ' ' || **source == '\t' || **source == '\r') {
            (*source)++;
        } else if ((unsigned char)(*source)[0] == 0xE2 && (unsigned char)(*source)[1] == 0x80 && (unsigned char)(*source)[2] == 0x8B) {
            (*source) += 3; // Ignore UTF-8 Zero-Width Space (U+200B)
        } else if ((unsigned char)(*source)[0] == 0xEF && (unsigned char)(*source)[1] == 0xBB && (unsigned char)(*source)[2] == 0xBF) {
            (*source) += 3; // Ignore UTF-8 BOM (U+FEFF)
        } else if ((unsigned char)(*source)[0] == 0xC2 && (unsigned char)(*source)[1] == 0xA0) {
            (*source) += 2; // Ignore UTF-8 NBSP (U+00A0)
        } else if (**source == '/' && *(*source + 1) == '/') {
            while (**source != '\n' && **source != '\0') {
                (*source)++;
            }
        } else if (**source == '/' && *(*source + 1) == '*') {
            (*source) += 2;
            while (**source != '\0' && !(**source == '*' && *(*source + 1) == '/')) {
                if (**source == '\n') saw_newline = 1;
                (*source)++;
            }
            if (**source == '*' && *(*source + 1) == '/') {
                (*source) += 2;
            }
        } else {
            break;
        }
    }

    Token t;
    memset(&t, 0, sizeof(Token));
    t.preceded_by_newline = saw_newline;
    const char* s = *source;
    t.loc = lexer_compute_loc(s);

    if (*s == '\0') {
        t.type = TOK_EOF;   // Maintenant 0
        return t;
    }

    // 2. Reconnaissance des mots (mots-clés + identifiants)
    if (isalpha((unsigned char)*s) || *s == '_') {
        int i = 0;
        while (isalnum((unsigned char)*s) || *s == '_') {
            if (i < 255) t.value[i++] = *s;
            s++;
        }
        t.value[i] = '\0';

        // Identification des mots-clés
        if (strcmp(t.value, "fn") == 0 || strcmp(t.value, "function") == 0 || strcmp(t.value, "process") == 0) t.type = TOK_FN;
        else if (strcmp(t.value, "module") == 0 || strcmp(t.value, "class") == 0) t.type = TOK_MODULE;
        else if (strcmp(t.value, "view") == 0) t.type = TOK_VIEW;
        else if (strcmp(t.value, "component") == 0) t.type = TOK_COMPONENT;
        else if (strcmp(t.value, "config") == 0) t.type = TOK_CONFIG;
        else if (strcmp(t.value, "settings") == 0) t.type = TOK_SETTINGS;
        else if (strcmp(t.value, "type") == 0) t.type = TOK_TYPE;
        else if (strcmp(t.value, "import") == 0) t.type = TOK_IMPORT;
        else if (strcmp(t.value, "let") == 0) t.type = TOK_LET;
        else if (strcmp(t.value, "return") == 0) t.type = TOK_RETURN;
        else if (strcmp(t.value, "if") == 0) t.type = TOK_IF;
        else if (strcmp(t.value, "else") == 0) t.type = TOK_ELSE;
        else if (strcmp(t.value, "while") == 0) t.type = TOK_WHILE;
        else if (strcmp(t.value, "true") == 0) t.type = TOK_TRUE;
        else if (strcmp(t.value, "false") == 0) t.type = TOK_FALSE;
        else if (strcmp(t.value, "null") == 0) t.type = TOK_NULL;
        // Mots-clés EBNF.md & Phoenix EBNF V2
        else if (strcmp(t.value, "export") == 0) t.type = TOK_EXPORT;
        else if (strcmp(t.value, "from") == 0) t.type = TOK_FROM;
        else if (strcmp(t.value, "pub") == 0) t.type = TOK_PUB;
        else if (strcmp(t.value, "priv") == 0 || strcmp(t.value, "private") == 0) t.type = TOK_PRIV;
        else if (strcmp(t.value, "struct") == 0) t.type = TOK_STRUCT;
        else if (strcmp(t.value, "enum") == 0) t.type = TOK_ENUM;
        else if (strcmp(t.value, "interface") == 0) t.type = TOK_INTERFACE;
        else if (strcmp(t.value, "mut") == 0 || strcmp(t.value, "var") == 0) t.type = TOK_MUT;
        else if (strcmp(t.value, "const") == 0) t.type = TOK_CONST;
        else if (strcmp(t.value, "static") == 0) t.type = TOK_STATIC;
        else if (strcmp(t.value, "seq") == 0) t.type = TOK_SEQ;
        else if (strcmp(t.value, "vec") == 0) t.type = TOK_VEC;
        else if (strcmp(t.value, "asm") == 0) t.type = TOK_ASM;
        else if (strcmp(t.value, "try") == 0) t.type = TOK_TRY;
        else if (strcmp(t.value, "catch") == 0) t.type = TOK_CATCH;
        else if (strcmp(t.value, "panic") == 0) t.type = TOK_PANIC;
        else if (strcmp(t.value, "defer") == 0) t.type = TOK_DEFER;
        else if (strcmp(t.value, "match") == 0) t.type = TOK_MATCH;
        else if (strcmp(t.value, "case") == 0) t.type = TOK_CASE;
        else if (strcmp(t.value, "for") == 0) t.type = TOK_FOR;
        else if (strcmp(t.value, "in") == 0) t.type = TOK_IN;
        else if (strcmp(t.value, "extern") == 0) t.type = TOK_EXTERN;
        else if (strcmp(t.value, "break") == 0) t.type = TOK_BREAK;
        else if (strcmp(t.value, "continue") == 0) t.type = TOK_CONTINUE;
        // Mots-clés Bottom-Up Phoenix-Lang (MAJUSCULES, zéro collision avec C/Rust/Python)
        else if (strcmp(t.value, "PROGRAM") == 0) t.type = TOK_PROGRAM;
        else if (strcmp(t.value, "DATA") == 0) t.type = TOK_DATA;
        else if (strcmp(t.value, "RECORD") == 0) t.type = TOK_RECORD;
        else if (strcmp(t.value, "SILICON") == 0) t.type = TOK_SILICON;
        else if (strcmp(t.value, "MATH") == 0) t.type = TOK_MATH;
        else if (strcmp(t.value, "PROC") == 0) t.type = TOK_PROC;
        else if (strcmp(t.value, "MAIN") == 0) t.type = TOK_MAIN_KW;
        else if (strcmp(t.value, "END") == 0) t.type = TOK_END;
        else if (strcmp(t.value, "GIVES") == 0) t.type = TOK_GIVES;
        else if (strcmp(t.value, "WHEN") == 0) t.type = TOK_WHEN;
        else if (strcmp(t.value, "THEN") == 0) t.type = TOK_THEN;
        else if (strcmp(t.value, "OTHERWISE") == 0) t.type = TOK_OTHERWISE;
        else if (strcmp(t.value, "LOOP") == 0) t.type = TOK_LOOP;
        else if (strcmp(t.value, "DO") == 0) t.type = TOK_DO;
        else if (strcmp(t.value, "PARALLEL") == 0) t.type = TOK_PARALLEL;
        else if (strcmp(t.value, "TO") == 0) t.type = TOK_TO;
        else if (strcmp(t.value, "SET") == 0) t.type = TOK_SET;
        else if (strcmp(t.value, "COMPUTE") == 0) t.type = TOK_COMPUTE;
        else if (strcmp(t.value, "PERFORM") == 0) t.type = TOK_PERFORM;
        else if (strcmp(t.value, "EXEC") == 0) t.type = TOK_EXEC;
        else if (strcmp(t.value, "DISPLAY") == 0) t.type = TOK_DISPLAY;
        else if (strcmp(t.value, "GIVE") == 0) t.type = TOK_GIVE;
        else if (strcmp(t.value, "HALT") == 0) t.type = TOK_HALT;
        else if (strcmp(t.value, "ENUM") == 0) t.type = TOK_ENUM_KW;
        else if (strcmp(t.value, "CONST") == 0) t.type = TOK_CONST_KW;
        else if (strcmp(t.value, "SYSCALL") == 0) t.type = TOK_SYSCALL_KW;
        else if (strcmp(t.value, "USE") == 0) t.type = TOK_USE_KW;
        else if (strcmp(t.value, "SIZEOF") == 0 || strcmp(t.value, "sizeof") == 0) t.type = TOK_SIZEOF_KW;
        else if (strcmp(t.value, "OFFSET") == 0) t.type = TOK_OFFSET_KW;
        else if (strcmp(t.value, "FACT") == 0) t.type = TOK_FACT_KW;
        else if (strcmp(t.value, "QUERY") == 0) t.type = TOK_QUERY_KW;
        else t.type = TOK_IDENTIFIER;
    }
    // 3. Reconnaissance des nombres (hex 0x..., binaire 0b..., flottants/scientifique, pourcentages 95%, unités 32GB/512MB)
    else if (isdigit((unsigned char)*s)) {
        if (*s == '0' && (*(s + 1) == 'x' || *(s + 1) == 'X')) {
            s += 2;
            unsigned long long hval = 0;
            while (isxdigit((unsigned char)*s) || *s == '_') {
                if (*s == '_') { s++; continue; }
                char c = *s++;
                unsigned long long d = (c >= '0' && c <= '9') ? (unsigned long long)(c - '0')
                                     : (c >= 'a' && c <= 'f') ? (unsigned long long)(10 + c - 'a')
                                     : (unsigned long long)(10 + c - 'A');
                hval = (hval << 4) | d;
            }
            snprintf(t.value, sizeof(t.value), "%llu", hval);
            t.type = TOKEN_NUMBER;
        } else if (*s == '0' && (*(s + 1) == 'b' || *(s + 1) == 'B')) {
            s += 2;
            unsigned long long bval = 0;
            while (*s == '0' || *s == '1' || *s == '_') {
                if (*s == '_') { s++; continue; }
                bval = (bval << 1) | (unsigned long long)(*s - '0');
                s++;
            }
            snprintf(t.value, sizeof(t.value), "%llu", bval);
            t.type = TOKEN_NUMBER;
        } else {
            int i = 0;
            while (isdigit((unsigned char)*s) || (*s == '_' && isdigit((unsigned char)*(s + 1)))) {
                if (*s == '_') { s++; continue; }
                if (i < 63) t.value[i++] = *s;
                s++;
            }
            if (*s == '.' && isdigit((unsigned char)*(s + 1))) {
                if (i < 63) t.value[i++] = *s;
                s++;
                while (isdigit((unsigned char)*s) || (*s == '_' && isdigit((unsigned char)*(s + 1)))) {
                    if (*s == '_') { s++; continue; }
                    if (i < 63) t.value[i++] = *s;
                    s++;
                }
            }
            if ((*s == 'e' || *s == 'E') &&
                (isdigit((unsigned char)*(s + 1)) ||
                 ((*(s + 1) == '+' || *(s + 1) == '-') && isdigit((unsigned char)*(s + 2))))) {
                if (i < 63) t.value[i++] = *s;
                s++;
                if (*s == '+' || *s == '-') {
                    if (i < 63) t.value[i++] = *s;
                    s++;
                }
                while (isdigit((unsigned char)*s) || (*s == '_' && isdigit((unsigned char)*(s + 1)))) {
                    if (*s == '_') { s++; continue; }
                    if (i < 63) t.value[i++] = *s;
                    s++;
                }
            }
            if (*s == '%') {
                s++; // Consommer '%' en conservant la valeur numérique (ex: 95% -> 95)
                t.value[i] = '\0';
                t.type = TOKEN_NUMBER;
            } else if (isalpha((unsigned char)*s)) {
                while (isalnum((unsigned char)*s) || *s == '_') {
                    if (i < 63) t.value[i++] = *s;
                    s++;
                }
                t.value[i] = '\0';
                t.type = TOK_UNIT_LITERAL;
            } else {
                t.value[i] = '\0';
                t.type = TOKEN_NUMBER;
            }
        }
    }
    // 4. Chaînes de caractères
    else if (*s == '"') {
        s++; // skip opening quote
        int i = 0;
        while (*s != '"' && *s != '\0') {
            char c = *s++;
            if (c == '\\') {
                switch (*s) {
                    case 'n': c = '\n'; s++; break;
                    case 't': c = '\t'; s++; break;
                    case 'r': c = '\r'; s++; break;
                    case '\\': case '"': c = *s++; break;
                }
            }
            if (i < 255) t.value[i++] = c;
        }
        if (*s == '"') s++; // skip closing quote
        t.value[i] = '\0';
        t.type = TOK_STRING;
    }
    // 4b. Littéraux caractère ('a', '\n', '\0', '\\', '\'')
    else if (*s == '\'') {
        s++; // skip opening quote
        unsigned char c = 0;
        if (*s == '\\' && *(s + 1) != '\0') {
            s++;
            switch (*s) {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case 'r': c = '\r'; break;
                case '0': c = '\0'; break;
                case '\\': c = '\\'; break;
                case '\'': c = '\''; break;
                case '"': c = '"'; break;
                default: c = (unsigned char)*s; break;
            }
            s++;
        } else if (*s != '\0' && *s != '\'') {
            c = (unsigned char)*s++;
        }
        if (*s == '\'') s++; // skip closing quote
        snprintf(t.value, sizeof(t.value), "%u", (unsigned int)c);
        t.type = TOKEN_NUMBER;
    }
    // 5. Opérateurs composés & ponctuation
    else if (*s == '@' && strncmp(s + 1, "asm", 3) == 0 && !isalnum((unsigned char)s[4]) && s[4] != '_') {
        t.type = TOK_ASM;
        strcpy(t.value, "@asm");
        s += 4;
    }
    else if (*s == '=' && *(s+1) == '>') { t.type = TOK_FAT_ARROW; strcpy(t.value, "=>"); s += 2; }
    else if (*s == '-' && *(s+1) == '>') { t.type = TOK_ARROW; strcpy(t.value, "->"); s += 2; }
    else if (*s == '+' && *(s+1) == '+') { t.type = TOK_PLUS_PLUS; strcpy(t.value, "++"); s += 2; }
    else if (*s == '-' && *(s+1) == '-') { t.type = TOK_MINUS_MINUS; strcpy(t.value, "--"); s += 2; }
    else if (*s == '+' && *(s+1) == '=') { t.type = TOK_PLUS_EQ; strcpy(t.value, "+="); s += 2; }
    else if (*s == '-' && *(s+1) == '=') { t.type = TOK_MINUS_EQ; strcpy(t.value, "-="); s += 2; }
    else if (*s == '*' && *(s+1) == '=') { t.type = TOK_STAR_EQ; strcpy(t.value, "*="); s += 2; }
    else if (*s == '/' && *(s+1) == '=') { t.type = TOK_SLASH_EQ; strcpy(t.value, "/="); s += 2; }
    else if (*s == '.' && *(s+1) == '.') { t.type = TOK_DOT_DOT; strcpy(t.value, ".."); s += 2; }
    else if (*s == '=' && *(s+1) == '=') { t.type = TOK_EQ; strcpy(t.value, "=="); s += 2; }
    else if (*s == '!' && *(s+1) == '=') { t.type = TOK_NEQ; strcpy(t.value, "!="); s += 2; }
    else if (*s == '<' && *(s+1) == '<') { t.type = TOK_SHL; strcpy(t.value, "<<"); s += 2; }
    else if (*s == '>' && *(s+1) == '>') { t.type = TOK_SHR; strcpy(t.value, ">>"); s += 2; }
    else if (*s == '<' && *(s+1) == '=') { t.type = TOK_LE; strcpy(t.value, "<="); s += 2; }
    else if (*s == '>' && *(s+1) == '=') { t.type = TOK_GE; strcpy(t.value, ">="); s += 2; }
    else if (*s == '|' && *(s+1) == '|') { t.type = TOK_OR_OR; strcpy(t.value, "||"); s += 2; }
    else if (*s == '&' && *(s+1) == '&') { t.type = TOK_AND_AND; strcpy(t.value, "&&"); s += 2; }
    else if (*s == '|') { t.type = TOK_PIPE; strcpy(t.value, "|"); s++; }
    else if (*s == '&') { t.type = TOK_AMP; strcpy(t.value, "&"); s++; }
    else if (*s == '^') { t.type = TOK_CARET; strcpy(t.value, "^"); s++; }
    else if (*s == '~') { t.type = TOK_TILDE; strcpy(t.value, "~"); s++; }
    else if (*s == '%') { t.type = TOK_PERCENT; strcpy(t.value, "%"); s++; }
    else if (*s == '{') { t.type = TOK_LBRACE; strcpy(t.value, "{"); s++; }
    else if (*s == '}') { t.type = TOK_RBRACE; strcpy(t.value, "}"); s++; }
    else if (*s == '(') { t.type = TOK_LPAREN; strcpy(t.value, "("); s++; }
    else if (*s == ')') { t.type = TOK_RPAREN; strcpy(t.value, ")"); s++; }
    else if (*s == '[') { t.type = TOK_LBRACKET; strcpy(t.value, "["); s++; }
    else if (*s == ']') { t.type = TOK_RBRACKET; strcpy(t.value, "]"); s++; }
    else if (*s == '.') { t.type = TOK_DOT; strcpy(t.value, "."); s++; }
    else if (*s == '!') { t.type = TOK_BANG; strcpy(t.value, "!"); s++; }
    else if (*s == ':' && *(s+1) == ':') { t.type = TOK_COLON_COLON; strcpy(t.value, "::"); s += 2; }
    else if (*s == ':' && *(s+1) == '=') { t.type = TOK_WALRUS; strcpy(t.value, ":="); s += 2; }
    else if (*s == ':') { t.type = TOK_COLON; strcpy(t.value, ":"); s++; }
    else if (*s == '*') { t.type = TOKEN_ASTERISK; strcpy(t.value, "*"); s++; }
    else if (*s == '+') { t.type = TOK_PLUS; strcpy(t.value, "+"); s++; }
    else if (*s == '-') { t.type = TOK_MINUS; strcpy(t.value, "-"); s++; }
    else if (*s == '/') { t.type = TOK_SLASH; strcpy(t.value, "/"); s++; }
    else if (*s == '=') { t.type = TOK_ASSIGN; strcpy(t.value, "="); s++; }
    else if (*s == '<') { t.type = TOK_LT; strcpy(t.value, "<"); s++; }
    else if (*s == '>') { t.type = TOK_GT; strcpy(t.value, ">"); s++; }
    else if (*s == ',') { t.type = TOK_COMMA; strcpy(t.value, ","); s++; }
    else if (*s == ';') { t.type = TOK_SEMICOLON; strcpy(t.value, ";"); s++; }
    else if (*s == '?') { t.type = TOK_QUESTION; strcpy(t.value, "?"); s++; }
    else { t.type = TOK_ERROR; t.value[0] = *s; t.value[1] = '\0'; s++; }

    *source = s;
    return t;
}

//---

//int main(int argc, char** argv) {
//    if (argc < 2) {
//        printf("Usage: ./test_lexer <fichier.phx>\n");
//        return 1;
//    }

    // Lecture du fichier (comme dans votre main.c)
//    FILE* f = fopen(argv[1], "r");
//    fseek(f, 0, SEEK_END);
//    long fsize = ftell(f);
//    fseek(f, 0, SEEK_SET);
//    char* source = malloc(fsize + 1);
//    fread(source, 1, fsize, f);
//    source[fsize] = 0;
 //   fclose(f);

//    const char* ptr = source;
//    Token t;

//    printf("--- Début de l'analyse lexicale ---\n");
//    do {
//        t = get_next_token(&ptr);
//        printf("Token trouvé : Type=%d, Valeur='%s'\n", t.type, t.value);
//    } while (t.type != TOK_EOF && t.type != TOK_ERROR);

//    free(source);
//   return 0;
//}
