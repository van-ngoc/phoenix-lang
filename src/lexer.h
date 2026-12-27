//lexer.h
#ifndef LEXER_H
#define LEXER_H

typedef enum {
    TOK_EOF,     // La fin de fichier doit être 0
    TOK_ERROR,   // Les erreurs à 1
    TOK_LET, 
    TOK_IDENTIFIER, 
    TOKEN_NUMBER,
    TOK_INT,
    TOK_COMMA,
    TOK_LPAREN, 
    TOK_RPAREN, 
    TOK_SEMICOLON, 
    TOK_ASSIGN, 
    TOKEN_STRUCT,       
    TOKEN_AMPERSAND,    
    TOKEN_ASTERISK,
    TOK_PLUS,
    TOK_MINUS,
    TOK_SLASH,
    TOK_LT,
    TOK_GT,
    TOK_EQ,
    TOK_IF,
    TOK_WHILE,
    TOK_FN, 
    TOK_LBRACE,
    TOK_RBRACE,
    TOK_RETURN,
    TOK_COLON,
    TOK_STRING,
    TOK_LBRACKET,
    TOK_RBRACKET,
    TOK_MODULE,
    TOK_ELSE,
    TOK_DOT,
    TOK_BANG,
    TOK_NEQ,
    TOK_LE,
    TOK_GE,
    TOK_TRUE,
    TOK_FALSE,
    TOK_IMPORT,
    TOK_UNIT_LITERAL,
    TOK_VIEW,
    TOK_COMPONENT,
    TOK_NULL,
    TOK_FAT_ARROW,
    TOK_PIPE,
    TOK_CONFIG,
    TOK_SETTINGS,
    TOK_TYPE,
    // Tokens Bottom-Up Phoenix-Lang (ASM/SILICON -> CORE -> Fortran/MATH -> COBOL/DOMAIN)
    TOK_WALRUS,      // :=
    TOK_PROGRAM,     // PROGRAM
    TOK_DATA,        // DATA
    TOK_RECORD,      // RECORD
    TOK_SILICON,     // SILICON
    TOK_MATH,        // MATH
    TOK_PROC,        // PROC
    TOK_MAIN_KW,     // MAIN
    TOK_END,         // END
    TOK_GIVES,       // GIVES
    TOK_WHEN,        // WHEN
    TOK_THEN,        // THEN
    TOK_OTHERWISE,   // OTHERWISE
    TOK_LOOP,        // LOOP
    TOK_DO,          // DO
    TOK_PARALLEL,    // PARALLEL
    TOK_TO,          // TO
    TOK_SET,         // SET
    TOK_COMPUTE,     // COMPUTE
    TOK_PERFORM,     // PERFORM
    TOK_EXEC,        // EXEC
    TOK_DISPLAY,     // DISPLAY
    TOK_GIVE,        // GIVE
    TOK_HALT,        // HALT
    TOK_ENUM_KW,     // ENUM
    TOK_CONST_KW,    // CONST
    TOK_SYSCALL_KW,  // SYSCALL
    TOK_USE_KW,      // USE
    TOK_SIZEOF_KW,   // SIZEOF
    TOK_OFFSET_KW,   // OFFSET
    TOK_FACT_KW,     // FACT
    TOK_QUERY_KW,    // QUERY
    // Tokens EBNF.md & Phoenix EBNF V2
    TOK_EXPORT,      // export
    TOK_FROM,        // from
    TOK_PUB,         // pub
    TOK_STRUCT,      // struct
    TOK_ENUM,        // enum
    TOK_INTERFACE,   // interface
    TOK_MUT,         // mut
    TOK_CONST,       // const
    TOK_STATIC,      // static
    TOK_SEQ,         // seq
    TOK_VEC,         // vec
    TOK_ASM,         // asm
    TOK_TRY,         // try
    TOK_CATCH,       // catch
    TOK_PANIC,       // panic
    TOK_DEFER,       // defer
    TOK_MATCH,       // match
    TOK_CASE,        // case
    TOK_FOR,         // for
    TOK_IN,          // in
    TOK_ARROW,       // ->
    TOK_OR_OR,       // ||
    TOK_AND_AND,     // &&
    TOK_AMP,         // &
    TOK_PERCENT,     // %
    TOK_EXTERN,      // extern
    TOK_BREAK,       // break
    TOK_CONTINUE,    // continue
    TOK_TILDE,       // ~
    TOK_CARET,       // ^
    TOK_SHL,         // <<
    TOK_SHR,         // >>
    TOK_QUESTION,    // ?
    TOK_PRIV,        // priv / private
    TOK_PLUS_PLUS,   // ++
    TOK_MINUS_MINUS, // --
    TOK_PLUS_EQ,     // +=
    TOK_MINUS_EQ,    // -=
    TOK_STAR_EQ,     // *=
    TOK_SLASH_EQ,    // /=
    TOK_DOT_DOT,     // ..
    TOK_COLON_COLON  // ::
} TokenType;

typedef struct {
    int line;
    int column;
} SourceLocation;

typedef struct {
    TokenType type;
    SourceLocation loc;
    int preceded_by_newline;
    char value[256];
} Token;

typedef struct {
    const char* buf_start;
    const char* last_pos;
    int last_line;
    int last_col;
    char filename[256];
} LexerContext;

// Suivi de position (fichier, ligne, colonne 1-based) résistant aux lookaheads et imports
void lexer_set_source(const char* buf_start, const char* filename);
LexerContext lexer_save_context(void);
void lexer_restore_context(LexerContext ctx);
const char* lexer_get_filename(void);

// La fonction principale du lexer
Token get_next_token(const char** source);

#endif
