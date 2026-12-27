// src/ide_engine.h — Socle déterministe IDE moderne (Indexation AST/Merkle, LSP, RRF, Git, Terminal, DAP, Outils IA)
#ifndef PHX_IDE_ENGINE_H
#define PHX_IDE_ENGINE_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define IDE_MAX_INDEXED_FILES 128
#define IDE_MAX_SYMBOLS       512
#define IDE_MAX_CHUNKS        512
#define IDE_MAX_SEARCH_HITS   64
#define IDE_MAX_BREAKPOINTS   32
#define IDE_MAX_TERM_LINES    64
#define IDE_MAX_GIT_LINES     64
#define IDE_MAX_STACK_FRAMES  16
#define IDE_MAX_VARS          24

typedef struct {
    char path[128];
    uint64_t merkle_hash;   // Hash incrémental FNV-1a (contenu + taille + mtime)
    long file_size;
    time_t mtime;
    int line_count;
} IdeIndexedFile;

typedef struct {
    char name[96];          // Nom du symbole (ex: build, PhoenixIDE, main)
    char kind[24];          // "fn", "module", "class", "view", "component", "config", "type", "struct"
    char file[128];         // Fichier source
    int  line;              // Ligne de début (1-based)
    int  end_line;          // Ligne de fin (1-based)
    char signature[160];    // Ligne de signature complète (compression contexte)
} IdeSymbol;

typedef struct {
    char file[128];
    char symbol[96];
    int  start_line;
    int  end_line;
    char snippet[512];      // Bloc AST logique complet (ou tronqué proprement)
    char imports[160];      // Dépendances/imports du fichier (graphe)
} IdeAstChunk;

typedef struct {
    char file[128];
    int  line;              // 1-based
    char text[180];
    float score;
} IdeSearchHit;

typedef struct {
    char file[128];
    int  line;              // 1-based
    int  enabled;
    int  hit_count;
} IdeBreakpoint;

typedef struct {
    char func_name[96];
    char file[128];
    int  line;
} IdeStackFrame;

typedef struct {
    char name[64];
    char type[32];
    char value[96];
} IdeDebugVar;

typedef struct {
    int  initialized;
    int  running;
    int  paused;
    int  cap_conditional_bp;
    int  cap_evaluate_hover;
    int  cap_set_variable;
    int  cap_step_back;
    char current_file[128];
    int  current_line;
    IdeBreakpoint breakpoints[IDE_MAX_BREAKPOINTS];
    int  bp_count;
    IdeStackFrame frames[IDE_MAX_STACK_FRAMES];
    int  frame_count;
    IdeDebugVar vars[IDE_MAX_VARS];
    int  var_count;
    char last_event[200];
} IdeDapState;

typedef struct {
    int  is_repo;
    char branch[96];
    char status_lines[IDE_MAX_GIT_LINES][180];
    int  status_count;
    char diff_lines[IDE_MAX_GIT_LINES][180];
    int  diff_count;
    char summary[200];
} IdeGitState;

typedef struct {
    IdeIndexedFile files[IDE_MAX_INDEXED_FILES];
    int file_count;
    uint64_t root_merkle_hash;

    IdeSymbol symbols[IDE_MAX_SYMBOLS];
    int symbol_count;

    IdeAstChunk chunks[IDE_MAX_CHUNKS];
    int chunk_count;

    IdeSearchHit search_hits[IDE_MAX_SEARCH_HITS];
    int search_hit_count;

    IdeGitState git;
    IdeDapState dap;

    char term_lines[IDE_MAX_TERM_LINES][200];
    int  term_line_count;
} PhxIdeEngine;

// Cycle de vie & Indexation incrémentale (AST + Merkle)
void ide_engine_init(PhxIdeEngine* eng);
int  ide_index_workspace_incremental(PhxIdeEngine* eng, const char* root_dir);

// LSP déterministe : Go to Definition, Autocomplétion, Références & Recherche rapide
int  ide_lsp_goto_definition(const PhxIdeEngine* eng, const char* symbol_name, char* file_out, size_t file_sz, int* line_out);
int  ide_lsp_complete(const PhxIdeEngine* eng, const char* prefix, char results[][96], char details[][96], int max_results);
int  ide_search_workspace(PhxIdeEngine* eng, const char* query);
int  ide_lsp_run_stdio_server(const char* root_dir);

// Pipeline Contexte IA : Récupération hybride (BM25 + Trigrammes + Graphe + RRF) & Assemblage budget tokens (ordre KV-cache)
void ide_assemble_ai_context(const PhxIdeEngine* eng,
                             const char* user_prompt,
                             const char* active_file,
                             char* const* active_lines,
                             int active_line_count,
                             int cursor_line,
                             const char* active_diagnostic,
                             char* system_out, size_t system_sz,
                             char* prompt_out, size_t prompt_sz);

// Orchestration d'outils agentiques (MCP-like : read_file, search, symbols, git_diff, check_syntax)
int  ide_try_execute_agent_tool(PhxIdeEngine* eng, const char* ai_reply, char* tool_out, size_t tool_out_sz);

// Git VCS réel (status, diff, add, log)
void ide_git_refresh(PhxIdeEngine* eng);
int  ide_git_stage_file(PhxIdeEngine* eng, const char* filename, char* status_out, size_t status_sz);

// Terminal shell intégré réel
void ide_term_push_line(PhxIdeEngine* eng, const char* line);
int  ide_term_exec_command(PhxIdeEngine* eng, const char* cmd);

// DAP (Debug Adapter Protocol : initialize, setBreakpoints, launch, continue, next, stepIn, stop)
void ide_dap_initialize(IdeDapState* dap);
int  ide_dap_toggle_breakpoint(IdeDapState* dap, const char* file, int line_1based);
int  ide_dap_has_breakpoint(const IdeDapState* dap, const char* file, int line_1based);
void ide_dap_launch(PhxIdeEngine* eng, const char* active_file, char* const* lines, int line_count);
void ide_dap_step(PhxIdeEngine* eng, char* const* lines, int line_count, int step_in);
void ide_dap_continue(PhxIdeEngine* eng, char* const* lines, int line_count);
void ide_dap_stop(IdeDapState* dap);

#endif
