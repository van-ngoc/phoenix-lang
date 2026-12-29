// src/ui_window.c — Backend graphique GLFW/OpenGL 100 % Production (zéro simulation)
#define _POSIX_C_SOURCE 200809L
#include "ui_window.h"
#include "ui_font_atlas.h"
#include "prod_runtime.h"
#include "ide_engine.h"
#include "parser.h"
#include "vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <pthread.h>
#include <GLFW/glfw3.h>
#include <GL/gl.h>

#define MAX_FILES 128
#define MAX_LINES 2048
#define MAX_LINE_LEN 256
#define MAX_CHATS 16
#define MAX_CHAT_MSGS 32
#define MAX_CHAT_TEXT 1024
#define MAX_MODELS 16
#define MAX_DEBUG_LOGS 16
#define MAX_UNDO 24
#define MAX_TABS 6
#define MAX_PALETTE_ITEMS 14

typedef struct {
    char** lines;
    int line_count;
    int cursor_line;
    int cursor_col;
} UndoSnapshot;

typedef struct {
    int is_user;
    char text[MAX_CHAT_TEXT];
} ChatMsg;

typedef struct {
    char title[64];
    ChatMsg msgs[MAX_CHAT_MSGS];
    int msg_count;
} Conversation;

typedef struct {
    int is_fixed;
    char message[220];
} DebugEntry;

typedef enum {
    FOCUS_EDITOR = 0,
    FOCUS_PROMPT = 1,
    FOCUS_MODEL_URL = 2,
    FOCUS_TERM_CMD = 3,
    FOCUS_SEARCH_WS = 4,
    FOCUS_PALETTE = 5,
    FOCUS_FIND = 6,
    FOCUS_REPLACE = 7
} FocusTarget;

typedef struct {
    PhxWidgetKind kind;
    char text[256];
    float x;
    float y;
    float w;
    float h;
} PhxUiWidget;

struct PhxNativeWindow {
    GLFWwindow* handle;
    char title[128];
    int width;
    int height;
    int vsync;
    int layout_id;
    int ui_mode; // 0 = IDE (phoenix-code-ide), 1 = UI déclarative (Panel/Section/Label/Button/...)
    PhxUiWidget widgets[128];
    int widget_count;
    int decl_scroll_y;
    char decl_status[256];
    char gpu_device[128];
    char gpu_memory[64];
    char gl_renderer[256];

    // Télémétrie matérielle réelle (nvidia-smi + /proc/meminfo)
    PhxHwStats hw;
    time_t last_hw_poll;

    // Socle déterministe IDE moderne (Indexation AST/Merkle, LSP, RRF, Git, Terminal, DAP, Outils IA)
    PhxIdeEngine ide;

    // Layout / Theme state (ui_workspace.phx)
    int show_terminal;
    int bottom_tab;        // 0 = Terminal, 1 = DAP/Debugger, 2 = Search, 3 = Git
    int theme_antigravity; // 0 = Phoenix Dark, 1 = Antigravity
    int active_menu;       // -1 = none, 0..3

    // LeftSidebar : Explorer + Conversations + Model Browser (100% réel)
    char files[MAX_FILES][256];
    unsigned char file_is_dir[MAX_FILES];
    int file_count;
    int selected_file;
    int explorer_scroll;
    int explorer_collapsed;
    char workspace_name[96];
    char expanded_dir[128];

    // Multi-onglets éditeur
    int open_tabs[MAX_TABS];
    int open_tab_count;

    Conversation chats[MAX_CHATS];
    int chat_count;
    int selected_chat;

    int model_format_idx;
    char model_url_input[200];
    PhxModelSearchResult search_results[10];
    int search_result_count;
    int selected_search_result;
    int search_busy;
    int search_status_dirty;
    char search_status[256];

    // Téléchargement asynchrone réel (aria2c / curl / ollama) avec progression live
    int dl_busy;
    int dl_percent;
    int dl_active_pid;
    int dl_done_refresh;
    int dl_status_dirty;
    char dl_status[256];
    char dl_saved_name[128];

    char models[MAX_MODELS][128];
    int model_count;
    int selected_model;
    char active_model[128];

    // Chargement asynchrone réel du modèle (llama-server / Ollama)
    int load_busy;
    int load_done;
    int load_ok;
    char load_status[256];
    char load_target_model[128];

    // Center Editor (édition colonne + Undo/Redo + Code Folding + Breakpoints)
    char* lines[MAX_LINES];
    int line_count;
    int scroll_y;
    int cursor_line;
    int cursor_col;
    int editor_dirty;
    unsigned char folded_lines[MAX_LINES];
    UndoSnapshot undo_stack[MAX_UNDO];
    int undo_count;
    int undo_pos;

    // Autocomplétion LSP (Ctrl+Space)
    int ac_open;
    char ac_items[8][96];
    char ac_details[8][96];
    int ac_count;
    int ac_selected;
    char ac_prefix[64];

    // Palette de commandes (Ctrl+P)
    int palette_open;
    char palette_query[128];
    int palette_selected;

    // Panneau bas : Terminal Shell / Recherche Workspace / Git VCS
    char term_cmd_input[200];
    char ws_search_input[128];
    int git_show_diff;

    // DebuggerPanel ErrorFeed (analyse AST réelle + Auto-Fix réel)
    DebugEntry debug_logs[MAX_DEBUG_LOGS];
    int debug_log_count;
    char last_status_log[256];

    // RightSidebar : AI Agent réel (Pipeline Contexte RRF + Outils + FIM + Ollama/llama-server)
    char prompt_text[200];
    FocusTarget focus;
    pthread_mutex_t ai_mutex;
    int ai_busy;
    int ai_active_pid;
    int ai_has_reply;
    char ai_pending_reply[MAX_CHAT_TEXT];
    int ai_chat_scroll;
    int ai_chat_auto_bottom;
    int ai_use_context;
    int fim_busy;
    int fim_has_result;
    char fim_pending[512];

    // État de glisser-déposer des barres de défilement (0=aucun, 1=Explorer, 2=Editor, 3=AI)
    int drag_scrollbar;
    float drag_thumb_offset;

    // État menu File complet (Auto Save, Récent, Sous-menus en cascade, Ctrl+K chord, survol souris)
    int auto_save;
    time_t last_autosave_ts;
    int untitled_counter;
    int chord_ctrl_k;
    int active_submenu;      // 0=aucun, 1=Profile, 2=Recent, 3=Share, 4=Preferences
    float active_submenu_y;
    double mouse_x;
    double mouse_y;
    char recent_items[8][256];
    int recent_count;

    // État menu Edit complet (Presse-papiers, Find & Replace inline)
    char clipboard_buf[1024];
    int find_open;
    int find_replace_mode;
    char find_query[128];
    char replace_query[128];
    int find_match_count;

    // Polices TrueType anti-aliasées (Noto Sans Medium UI + Hack Regular Code)
    GLuint font_ui_tex;
    GLuint font_code_tex;
    int font_ready;
};

typedef struct {
    int id;               // -1 = séparateur, >= 0 = action File
    const char* label;
    const char* shortcut;
    int submenu_id;       // 0 = aucun, 1..4 = sous-menu
} FileMenuEntry;

static const FileMenuEntry FILE_MENU_ENTRIES[] = {
    {  0, "New Text File",               "Ctrl+N",           0 },
    {  1, "New File...",                 "Ctrl+Alt+Super+N", 0 },
    {  2, "New Window",                  "Ctrl+Shift+N",     0 },
    {  3, "New Window with Profile",     ">",                1 },
    { -1, NULL,                          NULL,               0 },
    {  4, "Open File...",                "Ctrl+O",           0 },
    {  5, "Open Folder...",              "Ctrl+K Ctrl+O",    0 },
    {  6, "Open Workspace from File...", "",                 0 },
    {  7, "Open Recent",                 ">",                2 },
    { -1, NULL,                          NULL,               0 },
    {  8, "Add Folder to Workspace...",  "",                 0 },
    {  9, "Save Workspace As...",        "",                 0 },
    { 10, "Duplicate Workspace",         "",                 0 },
    { -1, NULL,                          NULL,               0 },
    { 11, "Save",                        "Ctrl+S",           0 },
    { 12, "Save As...",                  "Ctrl+Shift+S",     0 },
    { 13, "Save All",                    "",                 0 },
    { -1, NULL,                          NULL,               0 },
    { 14, "Share",                       ">",                3 },
    { -1, NULL,                          NULL,               0 },
    { 15, "Auto Save",                   "",                 0 },
    { 16, "Preferences",                 ">",                4 },
    { -1, NULL,                          NULL,               0 },
    { 17, "Revert File",                 "",                 0 },
    { 18, "Close Editor",                "Ctrl+W",           0 },
    { 19, "Close Folder",                "Ctrl+K F",         0 },
    { 20, "Close Window",                "Alt+F4",           0 },
    { -1, NULL,                          NULL,               0 },
    { 21, "Exit",                        "Ctrl+Q",           0 }
};

#define FILE_MENU_ENTRY_COUNT ((int)(sizeof(FILE_MENU_ENTRIES) / sizeof(FILE_MENU_ENTRIES[0])))

static const FileMenuEntry EDIT_MENU_ENTRIES[] = {
    {  0, "Undo",                       "Ctrl+Z",       0 },
    {  1, "Redo",                       "Ctrl+Y",       0 },
    { -1, NULL,                         NULL,           0 },
    {  2, "Cut",                        "Ctrl+X",       0 },
    {  3, "Copy",                       "Ctrl+C",       0 },
    {  4, "Paste",                      "Ctrl+V",       0 },
    { -1, NULL,                         NULL,           0 },
    {  5, "Find",                       "Ctrl+F",       0 },
    {  6, "Replace",                    "Ctrl+H",       0 },
    { -1, NULL,                         NULL,           0 },
    {  7, "Find in Files",              "Ctrl+Shift+F", 0 },
    {  8, "Replace in Files",           "Ctrl+Shift+H", 0 },
    { -1, NULL,                         NULL,           0 },
    {  9, "Toggle Line Comment",        "Ctrl+Shift+:", 0 },
    { 10, "Toggle Block Comment",       "Ctrl+Shift+A", 0 },
    { 11, "Emmet: Expand Abbreviation", "Tab",          0 }
};

#define EDIT_MENU_ENTRY_COUNT ((int)(sizeof(EDIT_MENU_ENTRIES) / sizeof(EDIT_MENU_ENTRIES[0])))

static const char* MODEL_FORMATS[4] = { "gguf", "safetensors", "diffusers", "exl2" };
static const char* MENU_TITLES[4] = { "File", "Edit", "AI Agents", "View" };
static const char* MENU_ITEMS[4][4] = {
    { "Save (Ctrl+S)", "Backup Snapshot", "Reload & Re-index", "Palette (Ctrl+P)" },
    { "Undo (Ctrl+Z)", "Redo (Ctrl+Y)", "Go to Def (F12)", "Auto-Fix File" },
    { "LSP Complete (Ctrl+Sp)", "FIM Complete (Alt+Sp)", "Natural->PHX (Run)", "Stop AI" },
    { "Toggle Terminal", "DAP Debugger", "Search (Ctrl+F)", "Git Status / Diff" }
};

static int glfw_initialized = 0;

static void push_debug_log(PhxNativeWindow* win, int is_fixed, const char* msg) {
    if (!win || !msg) return;
    if (win->debug_log_count >= MAX_DEBUG_LOGS) {
        memmove(&win->debug_logs[0], &win->debug_logs[1], sizeof(DebugEntry) * (MAX_DEBUG_LOGS - 1));
        win->debug_log_count = MAX_DEBUG_LOGS - 1;
    }
    win->debug_logs[win->debug_log_count].is_fixed = is_fixed;
    strncpy(win->debug_logs[win->debug_log_count].message, msg, 219);
    win->debug_logs[win->debug_log_count].message[219] = '\0';
    win->debug_log_count++;
}

static void persist_active_chat(PhxNativeWindow* win) {
    if (!win || win->chat_count <= 0) return;
    Conversation* c = &win->chats[win->selected_chat];
    char body[16384] = "";
    for (int i = 0; i < c->msg_count; i++) {
        char flat[MAX_CHAT_TEXT];
        size_t j = 0;
        for (const char* p = c->msgs[i].text; *p && j + 1 < sizeof(flat); p++) {
            flat[j++] = (*p == '\n' || *p == '\r') ? ' ' : *p;
        }
        flat[j] = '\0';
        char line[MAX_CHAT_TEXT + 8];
        snprintf(line, sizeof(line), "%s:%s\n", c->msgs[i].is_user ? "U" : "A", flat);
        if (strlen(body) + strlen(line) < sizeof(body) - 1) {
            strcat(body, line);
        }
    }
    phx_save_conversation_disk(win->selected_chat + 1, c->title, body);
}

static void push_chat_msg(PhxNativeWindow* win, int is_user, const char* text) {
    if (!win || win->chat_count <= 0 || !text) return;
    Conversation* c = &win->chats[win->selected_chat];
    if (c->msg_count >= MAX_CHAT_MSGS) {
        memmove(&c->msgs[0], &c->msgs[1], sizeof(ChatMsg) * (MAX_CHAT_MSGS - 1));
        c->msg_count = MAX_CHAT_MSGS - 1;
    }
    c->msgs[c->msg_count].is_user = is_user;
    strncpy(c->msgs[c->msg_count].text, text, MAX_CHAT_TEXT - 1);
    c->msgs[c->msg_count].text[MAX_CHAT_TEXT - 1] = '\0';
    c->msg_count++;
    win->ai_chat_auto_bottom = 1;
    persist_active_chat(win);
}

static void create_new_chat(PhxNativeWindow* win) {
    if (!win || win->chat_count >= MAX_CHATS) return;
    int idx = win->chat_count++;
    snprintf(win->chats[idx].title, sizeof(win->chats[idx].title), "Chat #%d", idx + 1);
    win->chats[idx].msg_count = 0;
    win->selected_chat = idx;
    win->ai_chat_scroll = 0;
    win->ai_chat_auto_bottom = 1;
    persist_active_chat(win);
}

static void load_saved_chats_from_disk(PhxNativeWindow* win) {
    win->chat_count = 0;
    for (int id = 1; id <= MAX_CHATS; id++) {
        char buf[4096];
        if (phx_load_conversation_disk(id, buf, sizeof(buf)) != 0) break;
        int idx = win->chat_count++;
        snprintf(win->chats[idx].title, sizeof(win->chats[idx].title), "Chat #%d", id);
        win->chats[idx].msg_count = 0;
        char* p = buf;
        while (*p) {
            char* nl = strchr(p, '\n');
            if (nl) *nl = '\0';
            if (strncmp(p, "title=", 6) == 0) {
                strncpy(win->chats[idx].title, p + 6, 63);
            } else if ((p[0] == 'U' || p[0] == 'A') && p[1] == ':' && win->chats[idx].msg_count < MAX_CHAT_MSGS) {
                int m = win->chats[idx].msg_count++;
                win->chats[idx].msgs[m].is_user = (p[0] == 'U') ? 1 : 0;
                strncpy(win->chats[idx].msgs[m].text, p + 2, MAX_CHAT_TEXT - 1);
                win->chats[idx].msgs[m].text[MAX_CHAT_TEXT - 1] = '\0';
            }
            if (!nl) break;
            p = nl + 1;
        }
    }
    if (win->chat_count == 0) {
        create_new_chat(win);
    }
    win->selected_chat = 0;
}

static void free_undo_snapshot(UndoSnapshot* snap) {
    if (!snap || !snap->lines) return;
    for (int i = 0; i < snap->line_count; i++) {
        free(snap->lines[i]);
    }
    free(snap->lines);
    snap->lines = NULL;
    snap->line_count = 0;
}

static void clear_undo_history(PhxNativeWindow* win) {
    for (int i = 0; i < win->undo_count; i++) {
        free_undo_snapshot(&win->undo_stack[i]);
    }
    win->undo_count = 0;
    win->undo_pos = 0;
}

static void clamp_cursor(PhxNativeWindow* win) {
    if (win->line_count <= 0) {
        win->cursor_line = 0;
        win->cursor_col = 0;
        return;
    }
    if (win->cursor_line < 0) win->cursor_line = 0;
    if (win->cursor_line >= win->line_count) win->cursor_line = win->line_count - 1;
    int len = win->lines[win->cursor_line] ? (int)strlen(win->lines[win->cursor_line]) : 0;
    if (win->cursor_col < 0) win->cursor_col = 0;
    if (win->cursor_col > len) win->cursor_col = len;
}

static void push_undo_snapshot(PhxNativeWindow* win) {
    if (!win || win->line_count <= 0) return;
    for (int i = win->undo_pos; i < win->undo_count; i++) {
        free_undo_snapshot(&win->undo_stack[i]);
    }
    win->undo_count = win->undo_pos;
    if (win->undo_count >= MAX_UNDO) {
        free_undo_snapshot(&win->undo_stack[0]);
        memmove(&win->undo_stack[0], &win->undo_stack[1], sizeof(UndoSnapshot) * (MAX_UNDO - 1));
        win->undo_count = MAX_UNDO - 1;
        win->undo_pos = win->undo_count;
    }
    UndoSnapshot* snap = &win->undo_stack[win->undo_count];
    snap->lines = (char**)calloc((size_t)win->line_count, sizeof(char*));
    if (!snap->lines) return;
    snap->line_count = win->line_count;
    for (int i = 0; i < win->line_count; i++) {
        snap->lines[i] = strdup(win->lines[i] ? win->lines[i] : "");
    }
    snap->cursor_line = win->cursor_line;
    snap->cursor_col = win->cursor_col;
    win->undo_count++;
    win->undo_pos = win->undo_count;
}

static void restore_undo_snapshot(PhxNativeWindow* win, const UndoSnapshot* snap) {
    if (!win || !snap || snap->line_count <= 0) return;
    for (int i = 0; i < win->line_count; i++) {
        free(win->lines[i]);
        win->lines[i] = NULL;
    }
    int n = snap->line_count;
    if (n > MAX_LINES) n = MAX_LINES;
    for (int i = 0; i < n; i++) {
        win->lines[i] = strdup(snap->lines[i] ? snap->lines[i] : "");
    }
    win->line_count = n;
    win->cursor_line = snap->cursor_line;
    win->cursor_col = snap->cursor_col;
    clamp_cursor(win);
    win->editor_dirty = 1;
}

static void perform_undo(PhxNativeWindow* win) {
    if (!win || win->undo_pos <= 0) {
        strcpy(win->last_status_log, "[UNDO] Aucune action precedente.");
        return;
    }
    if (win->undo_pos == win->undo_count) {
        // Sauvegarder l'état courant pour permettre Redo
        if (win->undo_count < MAX_UNDO) {
            UndoSnapshot* cur = &win->undo_stack[win->undo_count];
            cur->lines = (char**)calloc((size_t)win->line_count, sizeof(char*));
            if (cur->lines) {
                cur->line_count = win->line_count;
                for (int i = 0; i < win->line_count; i++) {
                    cur->lines[i] = strdup(win->lines[i] ? win->lines[i] : "");
                }
                cur->cursor_line = win->cursor_line;
                cur->cursor_col = win->cursor_col;
                win->undo_count++;
            }
        }
    }
    win->undo_pos--;
    restore_undo_snapshot(win, &win->undo_stack[win->undo_pos]);
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[UNDO] Annule (historique %d/%d)", win->undo_pos, win->undo_count);
}

static void perform_redo(PhxNativeWindow* win) {
    if (!win || win->undo_pos + 1 >= win->undo_count) {
        strcpy(win->last_status_log, "[REDO] Aucune action a retablir.");
        return;
    }
    win->undo_pos++;
    restore_undo_snapshot(win, &win->undo_stack[win->undo_pos]);
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[REDO] Retabli (historique %d/%d)", win->undo_pos, win->undo_count);
}

static int line_can_fold(const char* line) {
    if (!line) return 0;
    int open_b = 0, close_b = 0;
    for (const char* p = line; *p; p++) {
        if (p[0] == '/' && p[1] == '/') break;
        if (*p == '{') open_b++;
        else if (*p == '}') close_b++;
    }
    return (open_b > close_b) ? 1 : 0;
}

static int find_fold_end(const PhxNativeWindow* win, int start_line) {
    if (!win || start_line < 0 || start_line >= win->line_count) return start_line;
    int depth = 0;
    for (int i = start_line; i < win->line_count; i++) {
        const char* line = win->lines[i] ? win->lines[i] : "";
        for (const char* p = line; *p; p++) {
            if (p[0] == '/' && p[1] == '/') break;
            if (*p == '{') depth++;
            else if (*p == '}') {
                depth--;
                if (depth <= 0 && i > start_line) return i;
            }
        }
    }
    return start_line;
}

static int build_visible_line_map(const PhxNativeWindow* win, int* vis_lines, int max_vis) {
    int count = 0;
    int skip_until = -1;
    for (int i = 0; i < win->line_count && count < max_vis; i++) {
        if (i <= skip_until) continue;
        vis_lines[count++] = i;
        if (win->folded_lines[i] && line_can_fold(win->lines[i])) {
            int end_l = find_fold_end(win, i);
            if (end_l > i) skip_until = end_l;
        }
    }
    return count;
}

static void register_open_tab(PhxNativeWindow* win, int file_idx) {
    if (!win || file_idx < 0 || file_idx >= win->file_count) return;
    for (int i = 0; i < win->open_tab_count; i++) {
        if (win->open_tabs[i] == file_idx) return;
    }
    if (win->open_tab_count < MAX_TABS) {
        win->open_tabs[win->open_tab_count++] = file_idx;
    } else {
        memmove(&win->open_tabs[0], &win->open_tabs[1], sizeof(int) * (MAX_TABS - 1));
        win->open_tabs[MAX_TABS - 1] = file_idx;
    }
}

static void clear_loaded_lines(PhxNativeWindow* win) {
    for (int i = 0; i < win->line_count; i++) {
        free(win->lines[i]);
        win->lines[i] = NULL;
    }
    win->line_count = 0;
    win->scroll_y = 0;
    win->cursor_line = 0;
    win->cursor_col = 0;
    win->editor_dirty = 0;
    win->ac_open = 0;
    memset(win->folded_lines, 0, sizeof(win->folded_lines));
    clear_undo_history(win);
}

static void analyze_open_file(PhxNativeWindow* win, const char* filename) {
    FILE* f = fopen(filename, "r");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) { fclose(f); return; }
    char* buf = (char*)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);

    const char* ptr = buf;
    Node* ast = parse_app(&ptr);
    char msg[220];
    if (ast) {
        snprintf(msg, sizeof(msg), "%s : AST valide", filename);
        push_debug_log(win, 1, msg);
    } else {
        const char* perr = parser_get_last_error();
        snprintf(msg, sizeof(msg), "%s : %.150s", filename, (perr && *perr) ? perr : "Erreur de syntaxe");
        push_debug_log(win, 0, msg);
    }
    free(buf);
}

static void save_current_file(PhxNativeWindow* win) {
    if (win->file_count <= 0) return;
    const char* filename = win->files[win->selected_file];
    FILE* f = fopen(filename, "w");
    if (!f) {
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[SAVE] Erreur ecriture : %s", filename);
        return;
    }
    for (int i = 0; i < win->line_count; i++) {
        fprintf(f, "%s\n", win->lines[i] ? win->lines[i] : "");
    }
    fclose(f);
    win->editor_dirty = 0;
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[SAVE] Enregistre sur disque : %s (%d lignes)", filename, win->line_count);
    size_t n = strlen(filename);
    if (n > 4 && strcmp(filename + n - 4, ".phx") == 0) {
        analyze_open_file(win, filename);
    }
    ide_index_workspace_incremental(&win->ide, ".");
    ide_git_refresh(&win->ide);
}

static void load_file_into_editor(PhxNativeWindow* win, const char* filename) {
    clear_loaded_lines(win);
    FILE* f = fopen(filename, "r");
    if (!f) {
        win->lines[win->line_count++] = strdup("// Impossible d'ouvrir le fichier");
        return;
    }
    char buf[MAX_LINE_LEN];
    while (fgets(buf, sizeof(buf), f) && win->line_count < MAX_LINES) {
        size_t len = strlen(buf);
        while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) {
            buf[--len] = '\0';
        }
        win->lines[win->line_count++] = strdup(buf);
    }
    fclose(f);
    if (win->line_count == 0) {
        win->lines[win->line_count++] = strdup("");
    }
    if (win->selected_file >= 0 && win->selected_file < win->file_count) {
        register_open_tab(win, win->selected_file);
    }
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[EDITOR] Ouvert : %s (%d lignes)", filename, win->line_count);
    size_t fnlen = strlen(filename);
    if (fnlen > 4 && strcmp(filename + fnlen - 4, ".phx") == 0) {
        analyze_open_file(win, filename);
    }
}

static void run_autofix_on_current_file(PhxNativeWindow* win) {
    if (win->file_count <= 0) return;
    if (win->editor_dirty) save_current_file(win);
    const char* filename = win->files[win->selected_file];
    FILE* f = fopen(filename, "r");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* buf = (char*)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);

    int changed = 0;
    char* fixed = phx_auto_fix_source(buf, parser_get_last_error(), &changed);
    free(buf);
    if (changed) {
        FILE* wf = fopen(filename, "w");
        if (wf) {
            fwrite(fixed, 1, strlen(fixed), wf);
            fclose(wf);
        }
        char msg[200];
        snprintf(msg, sizeof(msg), "Auto-fix ecrit sur %s", filename);
        push_debug_log(win, 1, msg);
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[DEBUGGER] %s", msg);
        load_file_into_editor(win, filename);
    } else {
        char msg[200];
        snprintf(msg, sizeof(msg), "%s : aucune correction requise", filename);
        push_debug_log(win, 1, msg);
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[DEBUGGER] %s", msg);
    }
    free(fixed);
}

static int cmp_str_entry(const void* a, const void* b) {
    return strcmp((const char*)a, (const char*)b);
}

static void trigger_fim_completion(PhxNativeWindow* win);

static void scan_workspace_files(PhxNativeWindow* win) {
    char prev_active[256] = "";
    if (win->file_count > 0 && win->selected_file >= 0 && win->selected_file < win->file_count &&
        !win->file_is_dir[win->selected_file]) {
        snprintf(prev_active, sizeof(prev_active), "%s", win->files[win->selected_file]);
    }
    char cwd[256] = "";
    if (getcwd(cwd, sizeof(cwd)) != NULL && cwd[0]) {
        const char* base = strrchr(cwd, '/');
        snprintf(win->workspace_name, sizeof(win->workspace_name), "%.95s", base ? (base + 1) : cwd);
    } else {
        snprintf(win->workspace_name, sizeof(win->workspace_name), "workspace");
    }

    char dirs_tmp[32][256];
    int dir_n = 0;
    char files_tmp[MAX_FILES][256];
    int file_n = 0;

    DIR* dir = opendir(".");
    if (!dir) return;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        struct stat st;
        if (stat(ent->d_name, &st) == 0 && S_ISDIR(st.st_mode)) {
            if (dir_n < 32) {
                snprintf(dirs_tmp[dir_n++], 256, "%.250s", ent->d_name);
            }
            continue;
        }
        size_t n = strlen(ent->d_name);
        int is_interesting = (n > 4 && strcmp(ent->d_name + n - 4, ".phx") == 0) ||
                             (n > 3 && strcmp(ent->d_name + n - 3, ".md") == 0) ||
                             (n > 3 && strcmp(ent->d_name + n - 3, ".sh") == 0) ||
                             (n > 2 && strcmp(ent->d_name + n - 2, ".c") == 0) ||
                             (n > 2 && strcmp(ent->d_name + n - 2, ".h") == 0) ||
                             (n > 4 && strcmp(ent->d_name + n - 4, ".txt") == 0);
        if (is_interesting && file_n < MAX_FILES) {
            snprintf(files_tmp[file_n++], 256, "%.250s", ent->d_name);
        }
    }
    closedir(dir);

    if (dir_n > 1) qsort(dirs_tmp, (size_t)dir_n, sizeof(dirs_tmp[0]), cmp_str_entry);
    if (file_n > 1) qsort(files_tmp, (size_t)file_n, sizeof(files_tmp[0]), cmp_str_entry);

    win->file_count = 0;
    win->selected_file = 0;
    win->open_tab_count = 0;
    memset(win->file_is_dir, 0, sizeof(win->file_is_dir));

    for (int d = 0; d < dir_n && win->file_count < MAX_FILES; d++) {
        snprintf(win->files[win->file_count], 256, "%.255s", dirs_tmp[d]);
        win->file_is_dir[win->file_count] = 1;
        win->file_count++;

        // Si ce sous-dossier est déplié, insérer ses fichiers directement dessous
        if (win->expanded_dir[0] != '\0' && strcmp(win->expanded_dir, dirs_tmp[d]) == 0) {
            DIR* sub = opendir(dirs_tmp[d]);
            if (sub) {
                char sub_files[32][256];
                int sn = 0;
                struct dirent* se;
                while ((se = readdir(sub)) != NULL && sn < 32) {
                    if (se->d_name[0] == '.') continue;
                    char spath[256];
                    snprintf(spath, sizeof(spath), "%.120s/%.120s", dirs_tmp[d], se->d_name);
                    struct stat sst;
                    if (stat(spath, &sst) == 0 && !S_ISDIR(sst.st_mode)) {
                        snprintf(sub_files[sn++], 256, "%s", spath);
                    }
                }
                closedir(sub);
                if (sn > 1) qsort(sub_files, (size_t)sn, sizeof(sub_files[0]), cmp_str_entry);
                for (int k = 0; k < sn && win->file_count < MAX_FILES; k++) {
                    snprintf(win->files[win->file_count], 256, "%.255s", sub_files[k]);
                    win->file_is_dir[win->file_count] = 0;
                    win->file_count++;
                }
            }
        }
    }

    for (int f = 0; f < file_n && win->file_count < MAX_FILES; f++) {
        snprintf(win->files[win->file_count], 256, "%.255s", files_tmp[f]);
        win->file_is_dir[win->file_count] = 0;
        win->file_count++;
    }

    win->explorer_scroll = 0;
    int first_file_idx = -1;
    for (int i = 0; i < win->file_count; i++) {
        if (win->file_is_dir[i]) continue;
        if (first_file_idx < 0) first_file_idx = i;
        if ((prev_active[0] && strcmp(win->files[i], prev_active) == 0) ||
            (!prev_active[0] && strcmp(win->files[i], "main.phx") == 0)) {
            win->selected_file = i;
            if (i >= 4) win->explorer_scroll = i - 2;
            break;
        }
    }
    if (win->file_count > 0 && win->file_is_dir[win->selected_file] && first_file_idx >= 0) {
        win->selected_file = first_file_idx;
    }
    if (win->file_count > 0 && !win->file_is_dir[win->selected_file]) {
        load_file_into_editor(win, win->files[win->selected_file]);
    } else if (win->line_count == 0) {
        win->lines[win->line_count++] = strdup("// Aucun fichier .phx dans le dossier courant");
    }
    int indexed = ide_index_workspace_incremental(&win->ide, ".");
    ide_git_refresh(&win->ide);
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[INDEX] %d fichier(s), %d symbole(s), %d blocs AST (%d MAJ) | Merkle=%08llx",
             win->ide.file_count, win->ide.symbol_count, win->ide.chunk_count, indexed,
             (unsigned long long)(win->ide.root_merkle_hash & 0xFFFFFFFFULL));
}

static void open_file_and_jump(PhxNativeWindow* win, const char* filename, int line_1based) {
    if (!win || !filename || !*filename) return;
    int found = -1;
    for (int i = 0; i < win->file_count; i++) {
        if (strcmp(win->files[i], filename) == 0) {
            found = i;
            break;
        }
    }
    if (found < 0 && win->file_count < MAX_FILES) {
        found = win->file_count++;
        snprintf(win->files[found], sizeof(win->files[found]), "%s", filename);
    }
    if (found >= 0) {
        if (win->selected_file != found || win->line_count <= 0) {
            win->selected_file = found;
            load_file_into_editor(win, win->files[found]);
        } else {
            register_open_tab(win, found);
        }
        int target = line_1based - 1;
        if (target < 0) target = 0;
        if (target >= win->line_count) target = win->line_count - 1;
        win->cursor_line = target;
        win->cursor_col = 0;
        win->scroll_y = (target > 4) ? (target - 4) : 0;
        win->focus = FOCUS_EDITOR;
        // Déplier si la ligne cible était cachée par un pli
        memset(win->folded_lines, 0, sizeof(win->folded_lines));
    }
}

static int is_ident_ch(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

static void extract_word_at_cursor(const PhxNativeWindow* win, char* out, size_t out_sz, int* start_col_out) {
    out[0] = '\0';
    if (start_col_out) *start_col_out = win->cursor_col;
    if (!win || win->cursor_line < 0 || win->cursor_line >= win->line_count) return;
    const char* line = win->lines[win->cursor_line];
    if (!line) return;
    int len = (int)strlen(line);
    int col = win->cursor_col;
    if (col > len) col = len;
    int s = col;
    while (s > 0 && is_ident_ch(line[s - 1])) s--;
    int e = col;
    while (e < len && is_ident_ch(line[e])) e++;
    int wlen = e - s;
    if (wlen <= 0) return;
    if ((size_t)wlen >= out_sz) wlen = (int)out_sz - 1;
    memcpy(out, line + s, (size_t)wlen);
    out[wlen] = '\0';
    if (start_col_out) *start_col_out = s;
}

static void insert_text_at_cursor(PhxNativeWindow* win, const char* text) {
    if (!win || !text || !*text) return;
    clamp_cursor(win);
    if (win->line_count <= 0) return;
    push_undo_snapshot(win);

    for (const char* p = text; *p; p++) {
        if (*p == '\r') continue;
        if (*p == '\n') {
            if (win->line_count >= MAX_LINES - 1) break;
            char* cur = win->lines[win->cursor_line] ? win->lines[win->cursor_line] : "";
            int len = (int)strlen(cur);
            if (win->cursor_col > len) win->cursor_col = len;
            char* tail = strdup(cur + win->cursor_col);
            char* head = (char*)malloc((size_t)win->cursor_col + 1);
            if (head) {
                memcpy(head, cur, (size_t)win->cursor_col);
                head[win->cursor_col] = '\0';
                free(win->lines[win->cursor_line]);
                win->lines[win->cursor_line] = head;
            }
            int pos = win->cursor_line + 1;
            for (int i = win->line_count; i > pos; i--) {
                win->lines[i] = win->lines[i - 1];
            }
            win->lines[pos] = tail ? tail : strdup("");
            win->line_count++;
            win->cursor_line = pos;
            win->cursor_col = 0;
        } else if ((unsigned char)*p >= 32 && (unsigned char)*p <= 126) {
            char* cur = win->lines[win->cursor_line];
            int len = cur ? (int)strlen(cur) : 0;
            if (len < MAX_LINE_LEN - 2) {
                if (win->cursor_col > len) win->cursor_col = len;
                char* nl = (char*)malloc((size_t)len + 2);
                if (nl) {
                    if (cur && win->cursor_col > 0) memcpy(nl, cur, (size_t)win->cursor_col);
                    nl[win->cursor_col] = *p;
                    if (cur && len > win->cursor_col) {
                        memcpy(nl + win->cursor_col + 1, cur + win->cursor_col, (size_t)(len - win->cursor_col));
                    }
                    nl[len + 1] = '\0';
                    free(cur);
                    win->lines[win->cursor_line] = nl;
                    win->cursor_col++;
                }
            }
        }
    }
    win->editor_dirty = 1;
}

static void trigger_lsp_autocomplete(PhxNativeWindow* win) {
    if (!win) return;
    char word[64] = "";
    int start_col = 0;
    extract_word_at_cursor(win, word, sizeof(word), &start_col);
    int n = ide_lsp_complete(&win->ide, word, win->ac_items, win->ac_details, 8);
    if (n > 0) {
        win->ac_open = 1;
        win->ac_count = n;
        win->ac_selected = 0;
        snprintf(win->ac_prefix, sizeof(win->ac_prefix), "%s", word);
        snprintf(win->last_status_log, sizeof(win->last_status_log),
                 "[LSP] %d suggestion(s) pour '%s' (Up/Down + Tab/Enter)", n, word);
    } else {
        win->ac_open = 0;
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[LSP] Aucune suggestion pour '%s'", word);
    }
}

static void apply_lsp_autocomplete(PhxNativeWindow* win) {
    if (!win || !win->ac_open || win->ac_count <= 0) return;
    if (win->ac_selected < 0 || win->ac_selected >= win->ac_count) win->ac_selected = 0;
    const char* chosen = win->ac_items[win->ac_selected];
    size_t plen = strlen(win->ac_prefix);
    const char* suffix = (strlen(chosen) >= plen) ? (chosen + plen) : chosen;
    insert_text_at_cursor(win, suffix);
    win->ac_open = 0;
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[LSP] Insere : %s", chosen);
}

static void trigger_lsp_goto_def(PhxNativeWindow* win) {
    if (!win) return;
    char word[96] = "";
    extract_word_at_cursor(win, word, sizeof(word), NULL);
    if (!word[0]) {
        strcpy(win->last_status_log, "[LSP] Placez le curseur sur un symbole puis F12.");
        return;
    }
    char target_file[128] = "";
    int target_line = 1;
    if (ide_lsp_goto_definition(&win->ide, word, target_file, sizeof(target_file), &target_line)) {
        open_file_and_jump(win, target_file, target_line);
        snprintf(win->last_status_log, sizeof(win->last_status_log),
                 "[LSP] Definition de '%s' -> %s:%d", word, target_file, target_line);
    } else {
        snprintf(win->last_status_log, sizeof(win->last_status_log),
                 "[LSP] Definition introuvable pour '%s'", word);
    }
}

static void run_build_task(PhxNativeWindow* win) {
    if (!win) return;
    if (win->editor_dirty) save_current_file(win);
    win->show_terminal = 1;
    win->bottom_tab = 0;
    const char* cur = (win->file_count > 0) ? win->files[win->selected_file] : "main.phx";
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "phxc --check %s", cur);
    int rc = ide_term_exec_command(&win->ide, cmd);
    ide_index_workspace_incremental(&win->ide, ".");
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[BUILD] %.220s -> %s", cmd, rc == 0 ? "OK" : "ERREUR");
}

typedef struct {
    int kind; // 0=cmd, 1=file, 2=symbol
    int id;
    char label[128];
    char detail[96];
} PaletteItem;

static int str_contains_ci(const char* hay, const char* needle) {
    if (!needle || !*needle) return 1;
    if (!hay) return 0;
    size_t nlen = strlen(needle);
    for (const char* p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nlen) return 1;
    }
    return 0;
}

static int build_palette_items(const PhxNativeWindow* win, PaletteItem* out, int max_out) {
    static const char* CMDS[12][2] = {
        { "Build / Check Syntax (Ctrl+B)",       "Task" },
        { "Save Active File (Ctrl+S)",           "File" },
        { "LSP: Go to Definition (F12)",         "LSP"  },
        { "LSP: Autocomplete (Ctrl+Space)",      "LSP"  },
        { "AI: FIM Complete at Cursor (Alt+Sp)", "AI"   },
        { "DAP: Launch Debugger",                "DAP"  },
        { "DAP: Step Next",                      "DAP"  },
        { "DAP: Stop Session",                   "DAP"  },
        { "Workspace: Search in Files (Ctrl+F)", "Find" },
        { "Workspace: Re-index AST & Merkle",    "Idx"  },
        { "Git: Refresh Status & Diff",          "Git"  },
        { "Editor: Auto-Fix Current File",       "Fix"  }
    };
    int n = 0;
    for (int i = 0; i < 12 && n < max_out; i++) {
        if (str_contains_ci(CMDS[i][0], win->palette_query)) {
            out[n].kind = 0;
            out[n].id = i;
            snprintf(out[n].label, sizeof(out[n].label), "%s", CMDS[i][0]);
            snprintf(out[n].detail, sizeof(out[n].detail), "[%s]", CMDS[i][1]);
            n++;
        }
    }
    for (int i = 0; i < win->file_count && n < max_out; i++) {
        if (str_contains_ci(win->files[i], win->palette_query)) {
            out[n].kind = 1;
            out[n].id = i;
            snprintf(out[n].label, sizeof(out[n].label), "Ouvrir : %s", win->files[i]);
            snprintf(out[n].detail, sizeof(out[n].detail), "[File]");
            n++;
        }
    }
    for (int i = 0; i < win->ide.symbol_count && n < max_out; i++) {
        if (str_contains_ci(win->ide.symbols[i].name, win->palette_query)) {
            out[n].kind = 2;
            out[n].id = i;
            snprintf(out[n].label, sizeof(out[n].label), "@%s (%s)", win->ide.symbols[i].name, win->ide.symbols[i].kind);
            snprintf(out[n].detail, sizeof(out[n].detail), "%s:%d", win->ide.symbols[i].file, win->ide.symbols[i].line);
            n++;
        }
    }
    return n;
}

static void execute_palette_item(PhxNativeWindow* win, const PaletteItem* item) {
    if (!win || !item) return;
    win->palette_open = 0;
    win->focus = FOCUS_EDITOR;
    if (item->kind == 1 && item->id >= 0 && item->id < win->file_count) {
        open_file_and_jump(win, win->files[item->id], 1);
        return;
    }
    if (item->kind == 2 && item->id >= 0 && item->id < win->ide.symbol_count) {
        open_file_and_jump(win, win->ide.symbols[item->id].file, win->ide.symbols[item->id].line);
        return;
    }
    const char* cur = (win->file_count > 0) ? win->files[win->selected_file] : "main.phx";
    switch (item->id) {
        case 0: run_build_task(win); break;
        case 1: save_current_file(win); break;
        case 2: trigger_lsp_goto_def(win); break;
        case 3: trigger_lsp_autocomplete(win); break;
        case 4: trigger_fim_completion(win); break;
        case 5:
            win->show_terminal = 1; win->bottom_tab = 1;
            ide_dap_launch(&win->ide, cur, win->lines, win->line_count);
            snprintf(win->last_status_log, sizeof(win->last_status_log), "%s", win->ide.dap.last_event);
            break;
        case 6:
            win->show_terminal = 1; win->bottom_tab = 1;
            ide_dap_step(&win->ide, win->lines, win->line_count, 0);
            snprintf(win->last_status_log, sizeof(win->last_status_log), "%s", win->ide.dap.last_event);
            break;
        case 7:
            ide_dap_stop(&win->ide.dap);
            snprintf(win->last_status_log, sizeof(win->last_status_log), "%s", win->ide.dap.last_event);
            break;
        case 8:
            win->show_terminal = 1; win->bottom_tab = 2; win->focus = FOCUS_SEARCH_WS;
            break;
        case 9: {
            int upd = ide_index_workspace_incremental(&win->ide, ".");
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[INDEX] %d fichiers, %d symboles, %d blocs AST (%d MAJ)",
                     win->ide.file_count, win->ide.symbol_count, win->ide.chunk_count, upd);
            break;
        }
        case 10:
            win->show_terminal = 1; win->bottom_tab = 3;
            ide_git_refresh(&win->ide);
            snprintf(win->last_status_log, sizeof(win->last_status_log), "[GIT] %s", win->ide.git.summary);
            break;
        case 11:
            win->show_terminal = 1; win->bottom_tab = 1;
            run_autofix_on_current_file(win);
            break;
        default: break;
    }
}

// ============================================================
// MENU FILE COMPLET (VS Code-like : 22 actions + 4 sous-menus)
// ============================================================

static const char* path_basename(const char* path) {
    if (!path) return "";
    const char* slash = strrchr(path, '/');
    return slash ? (slash + 1) : path;
}

static void save_recent_items_disk(const PhxNativeWindow* win) {
    mkdir("./data", 0755);
    FILE* f = fopen("./data/recent_items.txt", "w");
    if (!f) return;
    for (int i = 0; i < win->recent_count; i++) {
        fprintf(f, "%s\n", win->recent_items[i]);
    }
    fclose(f);
}

static void load_recent_items_disk(PhxNativeWindow* win) {
    win->recent_count = 0;
    FILE* f = fopen("./data/recent_items.txt", "r");
    if (!f) return;
    char buf[256];
    while (fgets(buf, sizeof(buf), f) && win->recent_count < 8) {
        size_t len = strlen(buf);
        while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) buf[--len] = '\0';
        if (len > 0) {
            snprintf(win->recent_items[win->recent_count++], 256, "%s", buf);
        }
    }
    fclose(f);
}

static void push_recent_item(PhxNativeWindow* win, const char* path) {
    if (!win || !path || !*path) return;
    int existing = -1;
    for (int i = 0; i < win->recent_count; i++) {
        if (strcmp(win->recent_items[i], path) == 0) { existing = i; break; }
    }
    if (existing >= 0) {
        char tmp[256];
        snprintf(tmp, sizeof(tmp), "%s", win->recent_items[existing]);
        for (int i = existing; i > 0; i--) {
            snprintf(win->recent_items[i], 256, "%s", win->recent_items[i - 1]);
        }
        snprintf(win->recent_items[0], 256, "%s", tmp);
    } else {
        int lim = (win->recent_count < 8) ? win->recent_count : 7;
        for (int i = lim; i > 0; i--) {
            snprintf(win->recent_items[i], 256, "%s", win->recent_items[i - 1]);
        }
        snprintf(win->recent_items[0], 256, "%.255s", path);
        if (win->recent_count < 8) win->recent_count++;
    }
    save_recent_items_disk(win);
}

static void file_action_new_text_file(PhxNativeWindow* win) {
    if (!win || win->file_count >= MAX_FILES) return;
    win->untitled_counter++;
    char fname[128];
    snprintf(fname, sizeof(fname), "untitled-%d.phx", win->untitled_counter);
    int idx = win->file_count++;
    snprintf(win->files[idx], sizeof(win->files[idx]), "%s", fname);
    win->selected_file = idx;
    clear_loaded_lines(win);
    win->lines[win->line_count++] = strdup("// Nouveau fichier Phoenix");
    win->lines[win->line_count++] = strdup("");
    win->editor_dirty = 1;
    register_open_tab(win, idx);
    win->focus = FOCUS_EDITOR;
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[FILE] Nouveau fichier texte : %s (Ctrl+S pour enregistrer)", fname);
}

static void file_action_new_file_dialog(PhxNativeWindow* win) {
    if (!win) return;
    char name[256] = "";
    if (phx_prompt_text_dialog_real("New File...", "Nom du nouveau fichier (ex: module.phx) :", "nouveau.phx",
                                    name, sizeof(name)) != 0) {
        strcpy(win->last_status_log, "[FILE] Creation annulee.");
        return;
    }
    FILE* f = fopen(name, "a");
    if (!f) {
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[FILE] Impossible de creer : %.180s", name);
        return;
    }
    fclose(f);
    win->explorer_collapsed = 0;
    open_file_and_jump(win, name, 1);
    push_recent_item(win, name);
    ide_index_workspace_incremental(&win->ide, ".");
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[FILE] Cree et ouvert : %.180s", name);
}

static void explorer_action_new_folder(PhxNativeWindow* win) {
    if (!win) return;
    char dname[256] = "";
    if (phx_prompt_text_dialog_real("New Folder...", "Nom du nouveau dossier :", "nouveau_dossier",
                                    dname, sizeof(dname)) != 0 || !dname[0]) {
        strcpy(win->last_status_log, "[EXPLORER] Creation de dossier annulee.");
        return;
    }
    if (mkdir(dname, 0755) != 0) {
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[EXPLORER] Erreur creation dossier : %.160s", dname);
        return;
    }
    win->explorer_collapsed = 0;
    scan_workspace_files(win);
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[EXPLORER] Dossier cree : %.170s", dname);
}

static void explorer_action_collapse_all(PhxNativeWindow* win) {
    if (!win) return;
    if (win->expanded_dir[0] != '\0') {
        win->expanded_dir[0] = '\0';
        scan_workspace_files(win);
        win->explorer_scroll = 0;
        strcpy(win->last_status_log, "[EXPLORER] Tous les sous-dossiers replies.");
    } else {
        win->explorer_collapsed = !win->explorer_collapsed;
        win->explorer_scroll = 0;
        snprintf(win->last_status_log, sizeof(win->last_status_log),
                 "[EXPLORER] Arborescence %s.", win->explorer_collapsed ? "repliee" : "depliee");
    }
}

static void file_action_open_file(PhxNativeWindow* win) {
    if (!win) return;
    char picked[256] = "";
    if (phx_open_file_picker_real(picked, sizeof(picked)) == 0) {
        open_file_and_jump(win, picked, 1);
        push_recent_item(win, picked);
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[FILE] Ouvert : %.180s", picked);
    }
}

static void file_action_open_folder_path(PhxNativeWindow* win, const char* dir_path) {
    if (!win || !dir_path || !*dir_path) return;
    if (chdir(dir_path) != 0) {
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[FILE] Dossier introuvable : %.180s", dir_path);
        return;
    }
    push_recent_item(win, dir_path);
    ide_engine_init(&win->ide);
    scan_workspace_files(win);
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[FOLDER] Dossier ouvert : %.150s (%d fichiers)", dir_path, win->file_count);
}

static void file_action_open_folder(PhxNativeWindow* win) {
    char dir_path[256] = "";
    if (phx_open_folder_picker_real(dir_path, sizeof(dir_path)) == 0) {
        file_action_open_folder_path(win, dir_path);
    }
}

static void file_action_open_workspace(PhxNativeWindow* win) {
    char ws_path[256] = "";
    if (phx_open_file_picker_real(ws_path, sizeof(ws_path)) != 0) return;
    FILE* f = fopen(ws_path, "r");
    if (!f) {
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[WORKSPACE] Impossible de lire : %.160s", ws_path);
        return;
    }
    char line[320];
    char root_dir[256] = "";
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (strncmp(line, "root=", 5) == 0) {
            snprintf(root_dir, sizeof(root_dir), "%.255s", line + 5);
        }
    }
    fclose(f);
    if (root_dir[0]) {
        file_action_open_folder_path(win, root_dir);
    } else {
        open_file_and_jump(win, ws_path, 1);
    }
    push_recent_item(win, ws_path);
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[WORKSPACE] Charge : %.170s", ws_path);
}

static void file_action_add_folder_workspace(PhxNativeWindow* win) {
    char dir_path[256] = "";
    if (phx_open_folder_picker_real(dir_path, sizeof(dir_path)) != 0) return;
    DIR* dir = opendir(dir_path);
    if (!dir) {
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[WORKSPACE] Impossible d'ouvrir : %.160s", dir_path);
        return;
    }
    int added = 0;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL && win->file_count < MAX_FILES) {
        if (ent->d_name[0] == '.') continue;
        size_t n = strlen(ent->d_name);
        int ok = (n > 4 && strcmp(ent->d_name + n - 4, ".phx") == 0) ||
                 (n > 3 && strcmp(ent->d_name + n - 3, ".md") == 0) ||
                 (n > 3 && strcmp(ent->d_name + n - 3, ".sh") == 0) ||
                 (n > 2 && strcmp(ent->d_name + n - 2, ".c") == 0) ||
                 (n > 2 && strcmp(ent->d_name + n - 2, ".h") == 0);
        if (!ok) continue;
        char full[256];
        snprintf(full, sizeof(full), "%.160s/%.90s", dir_path, ent->d_name);
        int dup = 0;
        for (int i = 0; i < win->file_count; i++) {
            if (strcmp(win->files[i], full) == 0) { dup = 1; break; }
        }
        if (!dup) {
            snprintf(win->files[win->file_count++], 256, "%s", full);
            added++;
        }
    }
    closedir(dir);
    ide_index_workspace_incremental(&win->ide, dir_path);
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[WORKSPACE] Dossier ajoute : %.120s (+%d fichiers)", dir_path, added);
}

static void file_action_save_workspace_as(PhxNativeWindow* win) {
    char out_path[256] = "";
    if (phx_save_file_dialog_real("phoenix.phx-workspace", out_path, sizeof(out_path)) != 0) return;
    FILE* f = fopen(out_path, "w");
    if (!f) {
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[WORKSPACE] Erreur ecriture : %.160s", out_path);
        return;
    }
    char cwd[256] = ".";
    if (getcwd(cwd, sizeof(cwd)) == NULL) strcpy(cwd, ".");
    fprintf(f, "# Phoenix Code IDE Workspace\n");
    fprintf(f, "root=%s\n", cwd);
    fprintf(f, "auto_save=%d\n", win->auto_save);
    fprintf(f, "active_model=%s\n", win->active_model);
    for (int t = 0; t < win->open_tab_count; t++) {
        int fi = win->open_tabs[t];
        if (fi >= 0 && fi < win->file_count) {
            fprintf(f, "tab=%s\n", win->files[fi]);
        }
    }
    fclose(f);
    push_recent_item(win, out_path);
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[WORKSPACE] Enregistre : %.170s", out_path);
}

static void file_action_save_as(PhxNativeWindow* win) {
    if (!win) return;
    const char* cur = (win->file_count > 0 && win->selected_file >= 0 && win->selected_file < win->file_count)
                      ? win->files[win->selected_file] : "untitled.phx";
    char out_path[256] = "";
    if (phx_save_file_dialog_real(cur, out_path, sizeof(out_path)) != 0) return;
    FILE* f = fopen(out_path, "w");
    if (!f) {
        snprintf(win->last_status_log, sizeof(win->last_status_log), "[SAVE AS] Erreur ecriture : %.160s", out_path);
        return;
    }
    for (int i = 0; i < win->line_count; i++) {
        fprintf(f, "%s\n", win->lines[i] ? win->lines[i] : "");
    }
    fclose(f);
    win->editor_dirty = 0;
    int found = -1;
    for (int i = 0; i < win->file_count; i++) {
        if (strcmp(win->files[i], out_path) == 0) { found = i; break; }
    }
    if (found < 0 && win->file_count < MAX_FILES) {
        found = win->file_count++;
        snprintf(win->files[found], 256, "%s", out_path);
    }
    if (found >= 0) {
        win->selected_file = found;
        register_open_tab(win, found);
    }
    push_recent_item(win, out_path);
    ide_index_workspace_incremental(&win->ide, ".");
    ide_git_refresh(&win->ide);
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[SAVE AS] Enregistre : %.170s", out_path);
}

static void file_action_save_all(PhxNativeWindow* win) {
    if (!win) return;
    if (win->editor_dirty && win->file_count > 0) {
        save_current_file(win);
    }
    persist_active_chat(win);
    save_recent_items_disk(win);
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[SAVE ALL] Fichier actif + conversations enregistres.");
}

static void file_action_revert_file(PhxNativeWindow* win) {
    if (!win || win->file_count <= 0 || win->selected_file < 0 || win->selected_file >= win->file_count) return;
    const char* cur = win->files[win->selected_file];
    load_file_into_editor(win, cur);
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[REVERT] Revenu a la version disque : %.170s", cur);
}

static void file_action_close_editor(PhxNativeWindow* win) {
    if (!win) return;
    if (win->open_tab_count <= 0) {
        clear_loaded_lines(win);
        win->lines[win->line_count++] = strdup("// Aucun editeur ouvert — Ctrl+N ou File > Open File...");
        return;
    }
    int rm = -1;
    for (int i = 0; i < win->open_tab_count; i++) {
        if (win->open_tabs[i] == win->selected_file) { rm = i; break; }
    }
    if (rm >= 0) {
        for (int i = rm; i < win->open_tab_count - 1; i++) {
            win->open_tabs[i] = win->open_tabs[i + 1];
        }
        win->open_tab_count--;
    }
    if (win->open_tab_count > 0) {
        int next_idx = win->open_tabs[win->open_tab_count - 1];
        if (next_idx >= 0 && next_idx < win->file_count) {
            win->selected_file = next_idx;
            load_file_into_editor(win, win->files[next_idx]);
        }
    } else {
        clear_loaded_lines(win);
        win->lines[win->line_count++] = strdup("// Editeur ferme — Ctrl+N (nouveau) ou Ctrl+O (ouvrir)");
    }
    strcpy(win->last_status_log, "[FILE] Onglet editeur ferme.");
}

static void file_action_close_folder(PhxNativeWindow* win) {
    if (!win) return;
    win->file_count = 0;
    win->selected_file = 0;
    win->open_tab_count = 0;
    win->explorer_scroll = 0;
    clear_loaded_lines(win);
    win->lines[win->line_count++] = strdup("// Dossier ferme — File > Open Folder... (Ctrl+K Ctrl+O)");
    strcpy(win->last_status_log, "[FILE] Dossier workspace ferme.");
}

static void execute_file_menu_action(PhxNativeWindow* win, int action_id) {
    if (!win) return;
    char cwd[256] = ".";
    if (getcwd(cwd, sizeof(cwd)) == NULL) strcpy(cwd, ".");
    switch (action_id) {
        case 0: file_action_new_text_file(win); break;
        case 1: file_action_new_file_dialog(win); break;
        case 2:
            if (phx_spawn_new_window_real("default", cwd) == 0) {
                strcpy(win->last_status_log, "[WINDOW] Nouvelle fenetre Phoenix IDE lancee.");
            }
            break;
        case 4: file_action_open_file(win); break;
        case 5: file_action_open_folder(win); break;
        case 6: file_action_open_workspace(win); break;
        case 8: file_action_add_folder_workspace(win); break;
        case 9: file_action_save_workspace_as(win); break;
        case 10:
            if (phx_spawn_new_window_real("duplicate", cwd) == 0) {
                snprintf(win->last_status_log, sizeof(win->last_status_log),
                         "[WORKSPACE] Duplique dans une nouvelle fenetre : %.150s", cwd);
            }
            break;
        case 11: save_current_file(win); break;
        case 12: file_action_save_as(win); break;
        case 13: file_action_save_all(win); break;
        case 15:
            win->auto_save = !win->auto_save;
            win->last_autosave_ts = time(NULL);
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[AUTO SAVE] %s", win->auto_save ? "Active (sauvegarde auto toutes les 2s)" : "Desactive");
            break;
        case 17: file_action_revert_file(win); break;
        case 18: file_action_close_editor(win); break;
        case 19: file_action_close_folder(win); break;
        case 20:
        case 21:
            if (win->auto_save && win->editor_dirty) save_current_file(win);
            if (win->handle) glfwSetWindowShouldClose(win->handle, GLFW_TRUE);
            break;
        default: break;
    }
}

static int get_file_submenu_items(const PhxNativeWindow* win, int submenu_id, char labels[][160], int max_items) {
    int n = 0;
    if (submenu_id == 1) {
        const char* p[3] = { "Default Profile", "Antigravity Dark Profile", "Minimal / Fast Profile" };
        for (int i = 0; i < 3 && n < max_items; i++) snprintf(labels[n++], 160, "%s", p[i]);
    } else if (submenu_id == 2) {
        if (win->recent_count == 0) {
            snprintf(labels[n++], 160, "(Aucun element recent)");
        } else {
            for (int i = 0; i < win->recent_count && n < max_items - 1; i++) {
                snprintf(labels[n++], 160, "%.150s", win->recent_items[i]);
            }
            snprintf(labels[n++], 160, "Clear Recently Opened");
        }
    } else if (submenu_id == 3) {
        const char* s[3] = { "Export Backup Snapshot", "Copy Active File Path", "Export Workspace Summary" };
        for (int i = 0; i < 3 && n < max_items; i++) snprintf(labels[n++], 160, "%s", s[i]);
    } else if (submenu_id == 4) {
        snprintf(labels[n++], 160, "Theme : %s", win->theme_antigravity ? "Antigravity" : "Phoenix Dark");
        snprintf(labels[n++], 160, "VSync : %s", win->vsync ? "ON" : "OFF");
        snprintf(labels[n++], 160, "AI Context Pipeline : %s", win->ai_use_context ? "ON" : "OFF");
        snprintf(labels[n++], 160, "Reload & Re-index Workspace");
        snprintf(labels[n++], 160, "Open config.phx");
    }
    return n;
}

static void execute_file_submenu_action(PhxNativeWindow* win, int submenu_id, int idx) {
    if (!win || idx < 0) return;
    char cwd[256] = ".";
    if (getcwd(cwd, sizeof(cwd)) == NULL) strcpy(cwd, ".");
    if (submenu_id == 1) {
        const char* prof = (idx == 1) ? "antigravity" : (idx == 2 ? "minimal" : "default");
        if (phx_spawn_new_window_real(prof, cwd) == 0) {
            snprintf(win->last_status_log, sizeof(win->last_status_log), "[WINDOW] Nouvelle fenetre (profil: %s)", prof);
        }
    } else if (submenu_id == 2) {
        if (win->recent_count == 0) return;
        if (idx == win->recent_count) {
            win->recent_count = 0;
            save_recent_items_disk(win);
            strcpy(win->last_status_log, "[RECENT] Historique efface.");
        } else if (idx < win->recent_count) {
            char target[256];
            snprintf(target, sizeof(target), "%s", win->recent_items[idx]);
            struct stat st;
            if (stat(target, &st) == 0 && S_ISDIR(st.st_mode)) {
                file_action_open_folder_path(win, target);
            } else {
                open_file_and_jump(win, target, 1);
                push_recent_item(win, target);
            }
        }
    } else if (submenu_id == 3) {
        const char* cur = (win->file_count > 0 && win->selected_file < win->file_count) ? win->files[win->selected_file] : "";
        if (idx == 0) {
            char snap[256];
            if (phx_create_real_snapshot(cur, win->line_count, &win->hw, snap, sizeof(snap)) == 0) {
                snprintf(win->last_status_log, sizeof(win->last_status_log), "[SHARE] Snapshot cree : %.170s", snap);
            }
        } else if (idx == 1 && cur[0]) {
            char full[512];
            if (cur[0] == '/') snprintf(full, sizeof(full), "%s", cur);
            else snprintf(full, sizeof(full), "%.250s/%.250s", cwd, cur);
            phx_copy_to_clipboard_real(full);
            snprintf(win->last_status_log, sizeof(win->last_status_log), "[SHARE] Chemin copie : %.180s", full);
        } else if (idx == 2) {
            mkdir("./data", 0755);
            FILE* f = fopen("./data/workspace_share.md", "w");
            if (f) {
                fprintf(f, "# Phoenix Code IDE Workspace Summary\n\n- Root: `%s`\n- Files: %d\n- Symbols: %d\n\n",
                        cwd, win->ide.file_count, win->ide.symbol_count);
                for (int i = 0; i < win->ide.symbol_count && i < 40; i++) {
                    fprintf(f, "- `%s` (%s) — `%s:%d`\n",
                            win->ide.symbols[i].name, win->ide.symbols[i].kind,
                            win->ide.symbols[i].file, win->ide.symbols[i].line);
                }
                fclose(f);
                strcpy(win->last_status_log, "[SHARE] Resume exporte -> ./data/workspace_share.md");
            }
        }
    } else if (submenu_id == 4) {
        if (idx == 0) {
            win->theme_antigravity = !win->theme_antigravity;
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[PREFS] Theme : %s", win->theme_antigravity ? "Antigravity" : "Phoenix Dark");
        } else if (idx == 1) {
            ui_window_set_vsync(win, !win->vsync);
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[PREFS] VSync : %s", win->vsync ? "ON" : "OFF");
        } else if (idx == 2) {
            win->ai_use_context = !win->ai_use_context;
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[PREFS] AI Context Pipeline : %s", win->ai_use_context ? "ON" : "OFF");
        } else if (idx == 3) {
            scan_workspace_files(win);
        } else if (idx == 4) {
            open_file_and_jump(win, "config.phx", 1);
        }
    }
}

static void compute_file_menu_geometry(int win_h, float menu_y,
                                       float* out_w, float* out_h, float* out_row_h, float* out_sep_h) {
    float avail = (float)win_h - menu_y - 12.0f;
    float row_h = (avail >= 605.0f) ? 24.0f : (avail >= 520.0f ? 21.0f : 18.0f);
    float sep_h = (avail >= 605.0f) ? 9.0f  : 7.0f;
    float total_h = 10.0f;
    for (int i = 0; i < FILE_MENU_ENTRY_COUNT; i++) {
        total_h += (FILE_MENU_ENTRIES[i].id < 0) ? sep_h : row_h;
    }
    if (out_w) *out_w = 316.0f;
    if (out_h) *out_h = total_h;
    if (out_row_h) *out_row_h = row_h;
    if (out_sep_h) *out_sep_h = sep_h;
}

// ============================================================
// MENU EDIT COMPLET (12 actions : Undo/Redo, Cut/Copy/Paste,
// Find/Replace, Find/Replace in Files, Comments, Emmet)
// ============================================================

static void compute_edit_menu_geometry(float* out_w, float* out_h, float* out_row_h, float* out_sep_h) {
    float row_h = 26.0f;
    float sep_h = 10.0f;
    float total_h = 10.0f;
    for (int i = 0; i < EDIT_MENU_ENTRY_COUNT; i++) {
        total_h += (EDIT_MENU_ENTRIES[i].id < 0) ? sep_h : row_h;
    }
    if (out_w) *out_w = 316.0f;
    if (out_h) *out_h = total_h;
    if (out_row_h) *out_row_h = row_h;
    if (out_sep_h) *out_sep_h = sep_h;
}

static void edit_action_copy(PhxNativeWindow* win) {
    if (!win) return;
    const char* src = NULL;
    if (win->focus == FOCUS_PROMPT) src = win->prompt_text;
    else if (win->focus == FOCUS_MODEL_URL) src = win->model_url_input;
    else if (win->focus == FOCUS_TERM_CMD) src = win->term_cmd_input;
    else if (win->focus == FOCUS_SEARCH_WS) src = win->ws_search_input;
    else if (win->focus == FOCUS_FIND) src = win->find_query;
    else if (win->focus == FOCUS_REPLACE) src = win->replace_query;
    else if (win->cursor_line >= 0 && win->cursor_line < win->line_count) src = win->lines[win->cursor_line];
    if (!src) src = "";
    snprintf(win->clipboard_buf, sizeof(win->clipboard_buf), "%.1023s", src);
    if (win->handle) glfwSetClipboardString(win->handle, win->clipboard_buf);
    phx_copy_to_clipboard_real(win->clipboard_buf);
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[EDIT] Copie dans le presse-papiers (%zu octets).", strlen(win->clipboard_buf));
}

static void edit_action_cut(PhxNativeWindow* win) {
    if (!win) return;
    edit_action_copy(win);
    if (win->focus == FOCUS_PROMPT) { win->prompt_text[0] = '\0'; return; }
    if (win->focus == FOCUS_MODEL_URL) { win->model_url_input[0] = '\0'; return; }
    if (win->focus == FOCUS_TERM_CMD) { win->term_cmd_input[0] = '\0'; return; }
    if (win->focus == FOCUS_SEARCH_WS) { win->ws_search_input[0] = '\0'; return; }
    if (win->focus == FOCUS_FIND) { win->find_query[0] = '\0'; return; }
    if (win->focus == FOCUS_REPLACE) { win->replace_query[0] = '\0'; return; }
    if (win->cursor_line >= 0 && win->cursor_line < win->line_count) {
        push_undo_snapshot(win);
        free(win->lines[win->cursor_line]);
        if (win->line_count == 1) {
            win->lines[0] = strdup("");
            win->cursor_line = 0;
            win->cursor_col = 0;
        } else {
            for (int i = win->cursor_line; i < win->line_count - 1; i++) {
                win->lines[i] = win->lines[i + 1];
            }
            win->lines[win->line_count - 1] = NULL;
            win->line_count--;
            if (win->cursor_line >= win->line_count) win->cursor_line = win->line_count - 1;
            win->cursor_col = 0;
        }
        win->editor_dirty = 1;
        strcpy(win->last_status_log, "[EDIT] Ligne coupee (Ctrl+Z pour annuler).");
    }
}

static void append_text_to_input(char* dst, size_t dst_sz, const char* src) {
    if (!dst || !src || dst_sz == 0) return;
    size_t dlen = strlen(dst);
    for (const char* p = src; *p && dlen + 1 < dst_sz; p++) {
        if ((unsigned char)*p >= 32 && (unsigned char)*p <= 126) {
            dst[dlen++] = *p;
        }
    }
    dst[dlen] = '\0';
}

static void edit_action_paste(PhxNativeWindow* win) {
    if (!win) return;
    const char* clip = win->handle ? glfwGetClipboardString(win->handle) : NULL;
    if (!clip || !*clip) clip = win->clipboard_buf;
    if (!clip || !*clip) {
        strcpy(win->last_status_log, "[EDIT] Presse-papiers vide.");
        return;
    }
    if (win->focus == FOCUS_PROMPT) {
        append_text_to_input(win->prompt_text, sizeof(win->prompt_text), clip);
    } else if (win->focus == FOCUS_MODEL_URL) {
        append_text_to_input(win->model_url_input, sizeof(win->model_url_input), clip);
    } else if (win->focus == FOCUS_TERM_CMD) {
        append_text_to_input(win->term_cmd_input, sizeof(win->term_cmd_input), clip);
    } else if (win->focus == FOCUS_SEARCH_WS) {
        append_text_to_input(win->ws_search_input, sizeof(win->ws_search_input), clip);
    } else if (win->focus == FOCUS_FIND) {
        append_text_to_input(win->find_query, sizeof(win->find_query), clip);
    } else if (win->focus == FOCUS_REPLACE) {
        append_text_to_input(win->replace_query, sizeof(win->replace_query), clip);
    } else {
        insert_text_at_cursor(win, clip);
    }
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[EDIT] Colle depuis le presse-papiers (%zu octets).", strlen(clip));
}

static int edit_count_find_matches(PhxNativeWindow* win) {
    if (!win || !win->find_query[0]) {
        if (win) win->find_match_count = 0;
        return 0;
    }
    size_t qlen = strlen(win->find_query);
    int total = 0;
    for (int i = 0; i < win->line_count; i++) {
        const char* p = win->lines[i];
        while (p && (p = strstr(p, win->find_query)) != NULL) {
            total++;
            p += qlen;
        }
    }
    win->find_match_count = total;
    return total;
}

static int edit_find_next(PhxNativeWindow* win, int backwards) {
    if (!win || !win->find_query[0] || win->line_count <= 0) return 0;
    edit_count_find_matches(win);
    int start_l = win->cursor_line;
    if (start_l < 0 || start_l >= win->line_count) start_l = 0;

    for (int step = 0; step < win->line_count; step++) {
        int ln = backwards
                 ? (start_l - 1 - step + win->line_count * 2) % win->line_count
                 : (start_l + (step == 0 ? 0 : step)) % win->line_count;
        const char* line = win->lines[ln] ? win->lines[ln] : "";
        const char* search_from = line;
        if (!backwards && step == 0) {
            int col = win->cursor_col + 1;
            int llen = (int)strlen(line);
            if (col <= llen) search_from = line + col;
            else continue;
        }
        const char* hit = strstr(search_from, win->find_query);
        if (hit) {
            win->cursor_line = ln;
            win->cursor_col = (int)(hit - line);
            win->scroll_y = (ln > 4) ? (ln - 4) : 0;
            memset(win->folded_lines, 0, sizeof(win->folded_lines));
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[FIND] '%s' -> ligne %d, col %d (%d occurrence(s))",
                     win->find_query, ln + 1, win->cursor_col + 1, win->find_match_count);
            return 1;
        }
    }
    // Vérifier aussi début de la ligne courante si boucle complète
    const char* cur_line = win->lines[start_l] ? win->lines[start_l] : "";
    const char* hit = strstr(cur_line, win->find_query);
    if (hit) {
        win->cursor_line = start_l;
        win->cursor_col = (int)(hit - cur_line);
        win->scroll_y = (start_l > 4) ? (start_l - 4) : 0;
        return 1;
    }
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[FIND] Aucune occurrence pour '%s'", win->find_query);
    return 0;
}

static int edit_replace_current(PhxNativeWindow* win) {
    if (!win || !win->find_query[0] || win->line_count <= 0) return 0;
    clamp_cursor(win);
    const char* line = win->lines[win->cursor_line] ? win->lines[win->cursor_line] : "";
    size_t qlen = strlen(win->find_query);
    size_t rlen = strlen(win->replace_query);
    const char* hit = NULL;
    if (win->cursor_col <= (int)strlen(line) && strncmp(line + win->cursor_col, win->find_query, qlen) == 0) {
        hit = line + win->cursor_col;
    } else {
        hit = strstr(line, win->find_query);
    }
    if (!hit) {
        if (!edit_find_next(win, 0)) return 0;
        line = win->lines[win->cursor_line] ? win->lines[win->cursor_line] : "";
        hit = strstr(line + win->cursor_col, win->find_query);
        if (!hit) return 0;
    }
    push_undo_snapshot(win);
    size_t pre = (size_t)(hit - line);
    size_t post = strlen(hit + qlen);
    size_t nlen = pre + rlen + post;
    if (nlen >= MAX_LINE_LEN) nlen = MAX_LINE_LEN - 1;
    char* nl = (char*)malloc(nlen + 1);
    if (!nl) return 0;
    size_t pos = 0;
    if (pre > 0) {
        size_t take = pre < nlen ? pre : nlen;
        memcpy(nl + pos, line, take); pos += take;
    }
    if (rlen > 0 && pos < nlen) {
        size_t take = (pos + rlen <= nlen) ? rlen : (nlen - pos);
        memcpy(nl + pos, win->replace_query, take); pos += take;
    }
    if (post > 0 && pos < nlen) {
        size_t take = (pos + post <= nlen) ? post : (nlen - pos);
        memcpy(nl + pos, hit + qlen, take); pos += take;
    }
    nl[pos] = '\0';
    free(win->lines[win->cursor_line]);
    win->lines[win->cursor_line] = nl;
    win->cursor_col = (int)(pre + rlen);
    win->editor_dirty = 1;
    edit_count_find_matches(win);
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[REPLACE] Remplace '%s' -> '%s' (%d restante(s))",
             win->find_query, win->replace_query, win->find_match_count);
    edit_find_next(win, 0);
    return 1;
}

static int edit_replace_all(PhxNativeWindow* win) {
    if (!win || !win->find_query[0] || win->line_count <= 0) return 0;
    size_t qlen = strlen(win->find_query);
    size_t rlen = strlen(win->replace_query);
    int total = 0;
    push_undo_snapshot(win);
    for (int i = 0; i < win->line_count; i++) {
        char* line = win->lines[i];
        if (!line || !strstr(line, win->find_query)) continue;
        char out[MAX_LINE_LEN];
        size_t opos = 0;
        const char* p = line;
        while (*p && opos + 1 < sizeof(out)) {
            if (strncmp(p, win->find_query, qlen) == 0) {
                size_t take = (opos + rlen < sizeof(out)) ? rlen : (sizeof(out) - 1 - opos);
                memcpy(out + opos, win->replace_query, take);
                opos += take;
                p += qlen;
                total++;
            } else {
                out[opos++] = *p++;
            }
        }
        out[opos] = '\0';
        free(win->lines[i]);
        win->lines[i] = strdup(out);
    }
    if (total > 0) win->editor_dirty = 1;
    edit_count_find_matches(win);
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[REPLACE ALL] %d remplacement(s) effectue(s) dans le fichier actif.", total);
    return total;
}

static void edit_replace_in_files(PhxNativeWindow* win) {
    if (!win) return;
    char pattern[128] = "";
    char repl[128] = "";
    const char* def_pat = win->find_query[0] ? win->find_query : win->ws_search_input;
    if (phx_prompt_text_dialog_real("Replace in Files (1/2)", "Texte a rechercher dans le projet :",
                                    def_pat, pattern, sizeof(pattern)) != 0 || !pattern[0]) {
        strcpy(win->last_status_log, "[REPLACE IN FILES] Annule.");
        return;
    }
    if (phx_prompt_text_dialog_real("Replace in Files (2/2)", "Remplacer par :",
                                    win->replace_query, repl, sizeof(repl)) != 0) {
        strcpy(win->last_status_log, "[REPLACE IN FILES] Annule.");
        return;
    }

    size_t plen = strlen(pattern);
    size_t rlen = strlen(repl);
    int files_touched = 0;
    int total_repl = 0;
    for (int f = 0; f < win->ide.file_count; f++) {
        const char* path = win->ide.files[f].path;
        FILE* fp = fopen(path, "r");
        if (!fp) continue;
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (sz <= 0 || sz > 262144) { fclose(fp); continue; }
        char* src = (char*)malloc((size_t)sz + 1);
        if (!src) { fclose(fp); continue; }
        size_t n = fread(src, 1, (size_t)sz, fp);
        src[n] = '\0';
        fclose(fp);

        if (!strstr(src, pattern)) { free(src); continue; }
        size_t cap = n * 2 + 1024;
        char* dst = (char*)malloc(cap);
        if (!dst) { free(src); continue; }
        size_t opos = 0;
        int fcount = 0;
        const char* p = src;
        while (*p && opos + rlen + 4 < cap) {
            if (strncmp(p, pattern, plen) == 0) {
                memcpy(dst + opos, repl, rlen);
                opos += rlen;
                p += plen;
                fcount++;
            } else {
                dst[opos++] = *p++;
            }
        }
        dst[opos] = '\0';
        free(src);

        if (fcount > 0) {
            FILE* wf = fopen(path, "w");
            if (wf) {
                fwrite(dst, 1, opos, wf);
                fclose(wf);
                files_touched++;
                total_repl += fcount;
            }
        }
        free(dst);
    }

    if (files_touched > 0 && win->file_count > 0) {
        load_file_into_editor(win, win->files[win->selected_file]);
        ide_index_workspace_incremental(&win->ide, ".");
        ide_git_refresh(&win->ide);
    }
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[REPLACE IN FILES] %d remplacement(s) dans %d fichier(s).", total_repl, files_touched);
}

static void edit_toggle_line_comment(PhxNativeWindow* win) {
    if (!win || win->cursor_line < 0 || win->cursor_line >= win->line_count) return;
    push_undo_snapshot(win);
    char* line = win->lines[win->cursor_line] ? win->lines[win->cursor_line] : "";
    int indent = 0;
    while (line[indent] == ' ' || line[indent] == '\t') indent++;
    char out[MAX_LINE_LEN];
    if (strncmp(line + indent, "// ", 3) == 0) {
        snprintf(out, sizeof(out), "%.*s%s", indent, line, line + indent + 3);
    } else if (strncmp(line + indent, "//", 2) == 0) {
        snprintf(out, sizeof(out), "%.*s%s", indent, line, line + indent + 2);
    } else {
        snprintf(out, sizeof(out), "%.*s// %s", indent, line, line + indent);
    }
    free(win->lines[win->cursor_line]);
    win->lines[win->cursor_line] = strdup(out);
    clamp_cursor(win);
    win->editor_dirty = 1;
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[COMMENT] Ligne %d commentee/decommentee.", win->cursor_line + 1);
}

static void edit_toggle_block_comment(PhxNativeWindow* win) {
    if (!win || win->cursor_line < 0 || win->cursor_line >= win->line_count) return;
    push_undo_snapshot(win);
    char* line = win->lines[win->cursor_line] ? win->lines[win->cursor_line] : "";
    int indent = 0;
    while (line[indent] == ' ' || line[indent] == '\t') indent++;
    size_t len = strlen(line);
    size_t end = len;
    while (end > (size_t)indent && (line[end - 1] == ' ' || line[end - 1] == '\t')) end--;
    char out[MAX_LINE_LEN];
    if (end - (size_t)indent >= 4 &&
        strncmp(line + indent, "/*", 2) == 0 &&
        strncmp(line + end - 2, "*/", 2) == 0) {
        size_t inner_start = (size_t)indent + 2;
        size_t inner_end = end - 2;
        if (inner_start < inner_end && line[inner_start] == ' ') inner_start++;
        if (inner_end > inner_start && line[inner_end - 1] == ' ') inner_end--;
        snprintf(out, sizeof(out), "%.*s%.*s", indent, line, (int)(inner_end - inner_start), line + inner_start);
    } else {
        snprintf(out, sizeof(out), "%.*s/* %.*s */", indent, line, (int)(end - (size_t)indent), line + indent);
    }
    free(win->lines[win->cursor_line]);
    win->lines[win->cursor_line] = strdup(out);
    clamp_cursor(win);
    win->editor_dirty = 1;
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[COMMENT] Bloc /* ... */ bascule ligne %d.", win->cursor_line + 1);
}

static int edit_emmet_expand(PhxNativeWindow* win, int silent_if_none) {
    if (!win || win->cursor_line < 0 || win->cursor_line >= win->line_count) return 0;
    clamp_cursor(win);
    char* line = win->lines[win->cursor_line] ? win->lines[win->cursor_line] : "";
    int col = win->cursor_col;
    int s = col;
    while (s > 0 && line[s - 1] != ' ' && line[s - 1] != '\t') s--;
    int alen = col - s;
    if (alen <= 0 || alen >= 96) {
        if (!silent_if_none) strcpy(win->last_status_log, "[EMMET] Placez le curseur apres une abreviation (ex: div.card, ul>li*3, fn, !).");
        return 0;
    }
    char abbr[96];
    memcpy(abbr, line + s, (size_t)alen);
    abbr[alen] = '\0';

    char exp[512] = "";
    if (strcmp(abbr, "!") == 0) {
        snprintf(exp, sizeof(exp), "<!DOCTYPE html>\n<html>\n<head><title>Phoenix</title></head>\n<body></body>\n</html>");
    } else if (strcmp(abbr, "fn") == 0) {
        snprintf(exp, sizeof(exp), "fn name() {\n    return 0;\n}");
    } else if (strcmp(abbr, "comp") == 0) {
        snprintf(exp, sizeof(exp), "component Widget {\n    \n}");
    } else if (strcmp(abbr, "view") == 0) {
        snprintf(exp, sizeof(exp), "view MainView {\n    \n}");
    } else if (strcmp(abbr, "mod") == 0) {
        snprintf(exp, sizeof(exp), "module App {\n    \n}");
    } else if (strcmp(abbr, "for") == 0) {
        snprintf(exp, sizeof(exp), "for (let i = 0; i < n; i++) {\n    \n}");
    } else if (strcmp(abbr, "if") == 0) {
        snprintf(exp, sizeof(exp), "if (cond) {\n    \n}");
    } else {
        // Syntaxe Emmet : parent>child*N ou tag.class#id ou balise HTML standard
        char* gt = strchr(abbr, '>');
        if (gt) {
            char parent[32] = "";
            char child_spec[48] = "";
            size_t plen = (size_t)(gt - abbr);
            if (plen > 0 && plen < sizeof(parent)) {
                memcpy(parent, abbr, plen);
                parent[plen] = '\0';
                snprintf(child_spec, sizeof(child_spec), "%s", gt + 1);
                int mult = 1;
                char* star = strchr(child_spec, '*');
                if (star) {
                    *star = '\0';
                    mult = atoi(star + 1);
                    if (mult < 1) mult = 1;
                    if (mult > 6) mult = 6;
                }
                if (child_spec[0]) {
                    snprintf(exp, sizeof(exp), "<%s>", parent);
                    for (int m = 0; m < mult && strlen(exp) + 32 < sizeof(exp); m++) {
                        char piece[64];
                        snprintf(piece, sizeof(piece), "<%s></%s>", child_spec, child_spec);
                        strcat(exp, piece);
                    }
                    strcat(exp, "</");
                    strncat(exp, parent, sizeof(exp) - strlen(exp) - 3);
                    strcat(exp, ">");
                }
            }
        } else {
            char tag[32] = "", cls[48] = "", id[48] = "";
            const char* p = abbr;
            size_t j = 0;
            while (*p && *p != '.' && *p != '#' && *p != '*' && j + 1 < sizeof(tag)) tag[j++] = *p++;
            tag[j] = '\0';
            int mult = 1;
            while (*p) {
                if (*p == '.') {
                    p++; j = 0;
                    while (*p && *p != '.' && *p != '#' && *p != '*' && j + 1 < sizeof(cls)) cls[j++] = *p++;
                    cls[j] = '\0';
                } else if (*p == '#') {
                    p++; j = 0;
                    while (*p && *p != '.' && *p != '#' && *p != '*' && j + 1 < sizeof(id)) id[j++] = *p++;
                    id[j] = '\0';
                } else if (*p == '*') {
                    mult = atoi(p + 1);
                    if (mult < 1) mult = 1;
                    if (mult > 6) mult = 6;
                    break;
                } else break;
            }
            static const char* KNOWN_TAGS[] = {
                "div", "span", "p", "a", "ul", "ol", "li", "section", "header",
                "footer", "nav", "main", "button", "input", "form", "h1", "h2", "h3", "img"
            };
            int is_known = (cls[0] != '\0' || id[0] != '\0' || mult > 1);
            if (!is_known) {
                for (size_t k = 0; k < sizeof(KNOWN_TAGS) / sizeof(KNOWN_TAGS[0]); k++) {
                    if (strcmp(tag, KNOWN_TAGS[k]) == 0) { is_known = 1; break; }
                }
            }
            if (is_known && tag[0] && isalpha((unsigned char)tag[0])) {
                char single[180];
                if (id[0] && cls[0]) snprintf(single, sizeof(single), "<%s id=\"%s\" class=\"%s\"></%s>", tag, id, cls, tag);
                else if (cls[0]) snprintf(single, sizeof(single), "<%s class=\"%s\"></%s>", tag, cls, tag);
                else if (id[0]) snprintf(single, sizeof(single), "<%s id=\"%s\"></%s>", tag, id, tag);
                else snprintf(single, sizeof(single), "<%s></%s>", tag, tag);
                for (int m = 0; m < mult && strlen(exp) + strlen(single) + 2 < sizeof(exp); m++) {
                    if (m > 0) strcat(exp, "\n");
                    strcat(exp, single);
                }
            }
        }
    }

    if (!exp[0]) {
        if (!silent_if_none) {
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[EMMET] Abreviation non reconnue : '%s' (ex: div.card, ul>li*3, fn, !)", abbr);
        }
        return 0;
    }

    // Supprimer l'abréviation puis insérer l'expansion (Undo inclus)
    push_undo_snapshot(win);
    size_t llen = strlen(line);
    memmove(line + s, line + col, llen - (size_t)col + 1);
    win->cursor_col = s;
    insert_text_at_cursor(win, exp);
    snprintf(win->last_status_log, sizeof(win->last_status_log), "[EMMET] Expand '%s' -> OK", abbr);
    return 1;
}

static void execute_edit_menu_action(PhxNativeWindow* win, int action_id) {
    if (!win) return;
    switch (action_id) {
        case 0: perform_undo(win); break;
        case 1: perform_redo(win); break;
        case 2: edit_action_cut(win); break;
        case 3: edit_action_copy(win); break;
        case 4: edit_action_paste(win); break;
        case 5:
            win->find_open = 1;
            win->find_replace_mode = 0;
            win->focus = FOCUS_FIND;
            edit_count_find_matches(win);
            strcpy(win->last_status_log, "[FIND] Recherche dans le fichier actif (Entree = Suivant, Esc = Fermer)");
            break;
        case 6:
            win->find_open = 1;
            win->find_replace_mode = 1;
            win->focus = FOCUS_FIND;
            edit_count_find_matches(win);
            strcpy(win->last_status_log, "[REPLACE] Rechercher & Remplacer (Tab = changer champ, Entree = Suivant)");
            break;
        case 7:
            win->show_terminal = 1;
            win->bottom_tab = 2;
            win->focus = FOCUS_SEARCH_WS;
            strcpy(win->last_status_log, "[FIND IN FILES] Recherche dans tout le workspace (Ctrl+Shift+F)");
            break;
        case 8:
            edit_replace_in_files(win);
            break;
        case 9:
            edit_toggle_line_comment(win);
            break;
        case 10:
            edit_toggle_block_comment(win);
            break;
        case 11:
            edit_emmet_expand(win, 0);
            break;
        default: break;
    }
}

static void refresh_real_models(PhxNativeWindow* win) {
    win->model_count = phx_scan_real_models(win->models, MAX_MODELS);
    if (win->selected_model >= win->model_count) {
        win->selected_model = (win->model_count > 0) ? (win->model_count - 1) : 0;
    }
}

typedef struct {
    PhxNativeWindow* win;
    char query[200];
    char format[32];
} SearchJob;

static void* search_worker_thread(void* arg) {
    SearchJob* job = (SearchJob*)arg;
    PhxNativeWindow* win = job->win;
    PhxModelSearchResult tmp_res[10];
    char status[256] = "";
    int n = phx_search_models_real(job->query, job->format, tmp_res, 10, status, sizeof(status));

    pthread_mutex_lock(&win->ai_mutex);
    win->search_result_count = n;
    for (int i = 0; i < n; i++) win->search_results[i] = tmp_res[i];
    win->selected_search_result = 0;
    strncpy(win->search_status, status, sizeof(win->search_status) - 1);
    win->search_status[sizeof(win->search_status) - 1] = '\0';
    win->search_status_dirty = 1;
    win->search_busy = 0;
    pthread_mutex_unlock(&win->ai_mutex);

    free(job);
    return NULL;
}

static void start_model_search_async(PhxNativeWindow* win) {
    if (!win) return;
    pthread_mutex_lock(&win->ai_mutex);
    if (win->search_busy) {
        pthread_mutex_unlock(&win->ai_mutex);
        return;
    }
    win->search_busy = 1;
    strcpy(win->search_status, "[SEARCH] Recherche sur Ollama & HuggingFace en cours...");
    pthread_mutex_unlock(&win->ai_mutex);

    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[SEARCH] Recherche '%s' (%s) sur Ollama & HuggingFace...",
             win->model_url_input[0] ? win->model_url_input : "coder",
             MODEL_FORMATS[win->model_format_idx]);

    SearchJob* job = (SearchJob*)calloc(1, sizeof(SearchJob));
    job->win = win;
    snprintf(job->query, sizeof(job->query), "%s", win->model_url_input[0] ? win->model_url_input : "coder");
    snprintf(job->format, sizeof(job->format), "%s", MODEL_FORMATS[win->model_format_idx]);

    pthread_t th;
    if (pthread_create(&th, NULL, search_worker_thread, job) == 0) {
        pthread_detach(th);
    } else {
        free(job);
        pthread_mutex_lock(&win->ai_mutex);
        win->search_busy = 0;
        pthread_mutex_unlock(&win->ai_mutex);
    }
}

typedef struct {
    PhxNativeWindow* win;
    char source[320];
    char format[32];
} DownloadJob;

static void download_progress_cb(int percent, const char* info, void* user_data) {
    PhxNativeWindow* win = (PhxNativeWindow*)user_data;
    if (!win) return;
    pthread_mutex_lock(&win->ai_mutex);
    win->dl_percent = percent;
    if (info && *info) {
        strncpy(win->dl_status, info, sizeof(win->dl_status) - 1);
        win->dl_status[sizeof(win->dl_status) - 1] = '\0';
        win->dl_status_dirty = 1;
    }
    pthread_mutex_unlock(&win->ai_mutex);
}

static void* download_worker_thread(void* arg) {
    DownloadJob* job = (DownloadJob*)arg;
    PhxNativeWindow* win = job->win;
    char saved_name[128] = "";
    char final_status[256] = "";

    int rc = phx_download_model_blocking(job->source, job->format,
                                         download_progress_cb, win,
                                         &win->dl_active_pid,
                                         saved_name, sizeof(saved_name),
                                         final_status, sizeof(final_status));

    pthread_mutex_lock(&win->ai_mutex);
    strncpy(win->dl_status, final_status, sizeof(win->dl_status) - 1);
    win->dl_status[sizeof(win->dl_status) - 1] = '\0';
    win->dl_status_dirty = 1;
    if (rc == 0) {
        win->dl_percent = 100;
        strncpy(win->dl_saved_name, saved_name, sizeof(win->dl_saved_name) - 1);
        win->dl_saved_name[sizeof(win->dl_saved_name) - 1] = '\0';
        win->dl_done_refresh = 1;
    } else {
        win->dl_percent = 0;
    }
    win->dl_active_pid = 0;
    win->dl_busy = 0;
    pthread_mutex_unlock(&win->ai_mutex);

    free(job);
    return NULL;
}

static void cancel_active_download(PhxNativeWindow* win) {
    if (!win) return;
    pthread_mutex_lock(&win->ai_mutex);
    int pid = win->dl_active_pid;
    pthread_mutex_unlock(&win->ai_mutex);
    if (pid > 0) {
        phx_ai_abort_pid(pid);
        strcpy(win->last_status_log, "[DOWNLOAD] Annulation du telechargement en cours...");
    }
}

static void download_selected_or_url(PhxNativeWindow* win) {
    if (!win) return;
    pthread_mutex_lock(&win->ai_mutex);
    if (win->dl_busy) {
        pthread_mutex_unlock(&win->ai_mutex);
        cancel_active_download(win);
        return;
    }

    const char* target = NULL;
    if (strncmp(win->model_url_input, "http://", 7) == 0 ||
        strncmp(win->model_url_input, "https://", 8) == 0) {
        target = win->model_url_input;
    } else if (win->search_result_count > 0 && win->selected_search_result >= 0 &&
               win->selected_search_result < win->search_result_count) {
        target = win->search_results[win->selected_search_result].download_url;
    } else if (win->model_url_input[0] != '\0') {
        target = win->model_url_input;
    }

    char target_copy[320] = "";
    if (target) strncpy(target_copy, target, sizeof(target_copy) - 1);
    if (target_copy[0] == '\0') {
        pthread_mutex_unlock(&win->ai_mutex);
        strcpy(win->last_status_log, "[DOWNLOAD] Tapez un nom puis 'Chercher', ou collez une URL https://.");
        return;
    }

    win->dl_busy = 1;
    win->dl_percent = 0;
    win->dl_done_refresh = 0;
    snprintf(win->dl_status, sizeof(win->dl_status), "[DOWNLOAD] Preparation : %.160s...", target_copy);
    win->dl_status_dirty = 1;
    pthread_mutex_unlock(&win->ai_mutex);

    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[DOWNLOAD] Resolution & telechargement de '%s'...", target_copy);

    DownloadJob* job = (DownloadJob*)calloc(1, sizeof(DownloadJob));
    if (!job) {
        pthread_mutex_lock(&win->ai_mutex);
        win->dl_busy = 0;
        pthread_mutex_unlock(&win->ai_mutex);
        return;
    }
    job->win = win;
    snprintf(job->source, sizeof(job->source), "%s", target_copy);
    snprintf(job->format, sizeof(job->format), "%s", MODEL_FORMATS[win->model_format_idx]);

    pthread_t th;
    if (pthread_create(&th, NULL, download_worker_thread, job) == 0) {
        pthread_detach(th);
    } else {
        free(job);
        pthread_mutex_lock(&win->ai_mutex);
        win->dl_busy = 0;
        pthread_mutex_unlock(&win->ai_mutex);
    }
}

typedef struct {
    float sec1_y, sec1_h;
    int max_files_vis;
    float sec2_y, sec2_h;
    int max_chats_vis;
    float sec3_y;
    float input_y;
    float btns_y;
    float prog_y;
    float res_y, res_h;
    int max_res_vis;
    float loc_y;
    float list_y, list_h;
    int max_models_vis;
    float act_y;
} LeftSidebarLayout;

static void compute_left_sidebar_layout(float content_y, float win_h, float status_h, LeftSidebarLayout* L) {
    int compact = (win_h < 820.0f);
    L->sec1_y = content_y;
    L->max_files_vis = compact ? 5 : 7;
    L->sec1_h = compact ? 130.0f : 176.0f;

    L->sec2_y = L->sec1_y + L->sec1_h;
    L->max_chats_vis = compact ? 2 : 3;
    L->sec2_h = compact ? 94.0f : 118.0f;

    L->sec3_y = L->sec2_y + L->sec2_h;
    L->input_y = L->sec3_y + 24.0f;
    L->btns_y  = L->input_y + 28.0f;
    L->prog_y  = L->btns_y + 28.0f;
    L->res_y   = L->prog_y + 22.0f;
    L->max_res_vis = compact ? 5 : 6;
    L->res_h   = (float)L->max_res_vis * 20.0f + 4.0f;

    L->loc_y   = L->res_y + L->res_h + 8.0f;
    L->list_y  = L->loc_y + 22.0f;

    float bottom_limit = win_h - status_h - 46.0f;
    float avail_list_h = bottom_limit - L->list_y;
    if (avail_list_h < 64.0f) avail_list_h = 64.0f;
    if (avail_list_h > 124.0f) avail_list_h = 124.0f;
    L->list_h = avail_list_h;
    L->max_models_vis = (int)((L->list_h - 4.0f) / 20.0f);
    if (L->max_models_vis < 2) L->max_models_vis = 2;
    L->act_y = L->list_y + L->list_h + 4.0f;
}

typedef struct {
    PhxNativeWindow* win;
    char model_name[128];
} LoadJob;

static void* load_worker_thread(void* arg) {
    LoadJob* job = (LoadJob*)arg;
    PhxNativeWindow* win = job->win;
    char status[256] = "";
    int rc = phx_load_model_real(job->model_name, status, sizeof(status));

    pthread_mutex_lock(&win->ai_mutex);
    strncpy(win->load_status, status, sizeof(win->load_status) - 1);
    win->load_status[sizeof(win->load_status) - 1] = '\0';
    win->load_ok = (rc == 0) ? 1 : 0;
    strncpy(win->load_target_model, job->model_name, sizeof(win->load_target_model) - 1);
    win->load_target_model[sizeof(win->load_target_model) - 1] = '\0';
    win->load_done = 1;
    win->load_busy = 0;
    pthread_mutex_unlock(&win->ai_mutex);

    free(job);
    return NULL;
}

static void load_selected_model(PhxNativeWindow* win) {
    if (!win || win->model_count <= 0 || win->selected_model < 0 || win->selected_model >= win->model_count) {
        strcpy(win->last_status_log, "[LOAD] Aucun modele local selectionne.");
        return;
    }
    pthread_mutex_lock(&win->ai_mutex);
    if (win->load_busy) {
        pthread_mutex_unlock(&win->ai_mutex);
        return;
    }
    win->load_busy = 1;
    win->load_done = 0;
    pthread_mutex_unlock(&win->ai_mutex);

    const char* m = win->models[win->selected_model];
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[LOAD] Demarrage serveur IA (llama-server :8080) pour %s...", m);

    LoadJob* job = (LoadJob*)calloc(1, sizeof(LoadJob));
    if (!job) {
        pthread_mutex_lock(&win->ai_mutex);
        win->load_busy = 0;
        pthread_mutex_unlock(&win->ai_mutex);
        return;
    }
    job->win = win;
    strncpy(job->model_name, m, sizeof(job->model_name) - 1);

    pthread_t th;
    if (pthread_create(&th, NULL, load_worker_thread, job) == 0) {
        pthread_detach(th);
    } else {
        free(job);
        pthread_mutex_lock(&win->ai_mutex);
        win->load_busy = 0;
        pthread_mutex_unlock(&win->ai_mutex);
    }
}

static void delete_selected_model(PhxNativeWindow* win) {
    if (!win || win->model_count <= 0 || win->selected_model < 0 || win->selected_model >= win->model_count) {
        strcpy(win->last_status_log, "[DELETE] Aucun modele local selectionne a supprimer.");
        return;
    }
    char mname[128];
    strncpy(mname, win->models[win->selected_model], sizeof(mname) - 1);
    mname[sizeof(mname) - 1] = '\0';
    if (phx_delete_real_model(mname, win->last_status_log, sizeof(win->last_status_log)) == 0) {
        if (strcmp(win->active_model, mname) == 0) {
            win->active_model[0] = '\0';
        }
        refresh_real_models(win);
    }
}

static void init_production_ui_state(PhxNativeWindow* win) {
    ide_engine_init(&win->ide);
    win->show_terminal = 1;
    win->bottom_tab = 0;
    win->theme_antigravity = 1;
    win->active_menu = -1;
    win->model_format_idx = 0;
    win->focus = FOCUS_EDITOR;
    pthread_mutex_init(&win->ai_mutex, NULL);
    win->ai_busy = 0;
    win->ai_active_pid = 0;
    win->ai_has_reply = 0;
    win->ai_use_context = 1;
    win->fim_busy = 0;
    win->fim_has_result = 0;
    win->fim_pending[0] = '\0';
    win->search_result_count = 0;
    win->selected_search_result = 0;
    win->search_busy = 0;
    win->search_status_dirty = 0;
    win->dl_busy = 0;
    win->dl_percent = 0;
    win->dl_active_pid = 0;
    win->dl_done_refresh = 0;
    win->dl_status_dirty = 0;
    win->dl_status[0] = '\0';
    win->dl_saved_name[0] = '\0';
    win->selected_model = 0;
    win->active_model[0] = '\0';
    win->explorer_scroll = 0;
    win->ai_chat_scroll = 0;
    win->ai_chat_auto_bottom = 1;
    win->drag_scrollbar = 0;
    win->drag_thumb_offset = 0.0f;
    win->load_busy = 0;
    win->load_done = 0;
    win->load_ok = 0;
    win->load_status[0] = '\0';
    win->load_target_model[0] = '\0';
    win->cursor_col = 0;
    win->undo_count = 0;
    win->undo_pos = 0;
    win->open_tab_count = 0;
    win->ac_open = 0;
    win->palette_open = 0;
    win->palette_query[0] = '\0';
    win->palette_selected = 0;
    win->term_cmd_input[0] = '\0';
    win->ws_search_input[0] = '\0';
    win->git_show_diff = 0;
    win->auto_save = 0;
    win->last_autosave_ts = time(NULL);
    win->untitled_counter = 0;
    win->chord_ctrl_k = 0;
    win->active_submenu = 0;
    win->active_submenu_y = 0.0f;
    win->mouse_x = 0.0;
    win->mouse_y = 0.0;
    const char* prof = getenv("PHX_PROFILE");
    if (prof && strcmp(prof, "minimal") == 0) {
        win->show_terminal = 0;
    } else if (prof && strcmp(prof, "antigravity") == 0) {
        win->theme_antigravity = 1;
    }
    load_recent_items_disk(win);

    // 100% REEL : télémétrie matérielle, modèles disque/Ollama, conversations ./data/
    phx_query_hw_stats(&win->hw);
    win->last_hw_poll = time(NULL);
    refresh_real_models(win);
    load_saved_chats_from_disk(win);
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[PROD] Mode Production actif | GPU=%s (%dC) | RAM=%d/%dMB | Modeles=%d",
             win->hw.gpu_name, win->hw.gpu_temp_c, win->hw.ram_used_mb, win->hw.ram_total_mb, win->model_count);
}

// ============================================================
// THREAD ASYNCHRONE D'INFÉRENCE IA RÉELLE (Pipeline Contexte + FIM)
// ============================================================

typedef struct {
    PhxNativeWindow* win;
    int use_context;
    char system_prompt[3072];
    char full_prompt[6144];
    char active_model[128];
} AiJob;

static void* ai_worker_thread(void* arg) {
    AiJob* job = (AiJob*)arg;
    PhxNativeWindow* win = job->win;
    char reply[MAX_CHAT_TEXT];
    if (job->use_context && job->system_prompt[0]) {
        phx_ai_query_with_context(job->system_prompt, job->full_prompt, job->active_model,
                                  reply, sizeof(reply), &win->ai_active_pid);
    } else {
        phx_ai_query_real(job->full_prompt, job->active_model, reply, sizeof(reply), &win->ai_active_pid);
    }

    pthread_mutex_lock(&win->ai_mutex);
    snprintf(win->ai_pending_reply, sizeof(win->ai_pending_reply), "%s", reply);
    win->ai_has_reply = 1;
    win->ai_busy = 0;
    win->ai_active_pid = 0;
    pthread_mutex_unlock(&win->ai_mutex);

    free(job);
    return NULL;
}

static void run_natural_engine_in_ide(PhxNativeWindow* win, const char* explicit_prompt) {
    if (!win) return;
    char prompt_buf[1024] = "";
    if (explicit_prompt && explicit_prompt[0] != '\0') {
        snprintf(prompt_buf, sizeof(prompt_buf), "%.1000s", explicit_prompt);
    } else if (win->prompt_text[0] != '\0') {
        snprintf(prompt_buf, sizeof(prompt_buf), "%.1000s", win->prompt_text);
        win->prompt_text[0] = '\0';
    } else {
        // Si le champ prompt est vide, lire le texte du fichier actif si c'est du langage naturel
        char ed_buf[1024] = "";
        size_t pos = 0;
        for (int i = 0; i < win->line_count && i < 12 && pos + 2 < sizeof(ed_buf); i++) {
            if (win->lines[i] && win->lines[i][0] != '\0') {
                int w = snprintf(ed_buf + pos, sizeof(ed_buf) - pos, "%s ", win->lines[i]);
                if (w > 0) pos += (size_t)w;
            }
        }
        if (ed_buf[0] != '\0' && phx_is_natural_source(ed_buf)) {
            snprintf(prompt_buf, sizeof(prompt_buf), "%.1000s", ed_buf);
        } else {
            if (phx_prompt_text_dialog_real("Engine.Natural -> Phoenix-Lang 64-bit",
                                            "Decrivez le programme en langage naturel :",
                                            "Calcule la somme de 1 a 100",
                                            prompt_buf, sizeof(prompt_buf)) != 0 || !prompt_buf[0]) {
                strcpy(win->last_status_log, "[NATURAL] Saisissez une consigne dans le prompt IA puis cliquez Nat->PHX.");
                return;
            }
        }
    }

    push_chat_msg(win, 1, prompt_buf);

    char gen_code[4096] = "";
    char eng[64] = "";
    if (phx_natural_to_phx(prompt_buf, 1, gen_code, sizeof(gen_code), eng, sizeof(eng)) != 0) {
        push_chat_msg(win, 0, "[ENGINE.NATURAL] Erreur de traduction.");
        return;
    }
    if (strcmp(eng, "IA-LOCALE") == 0) {
        const char* chk_ptr = gen_code;
        if (!parse_app(&chk_ptr)) {
            phx_natural_to_phx(prompt_buf, 0, gen_code, sizeof(gen_code), eng, sizeof(eng));
        }
    }

    // Sauvegarder dans natural_gen.phx, rafraîchir l'explorateur et ouvrir dans l'éditeur
    FILE* f = fopen("natural_gen.phx", "wb");
    if (f) {
        fwrite(gen_code, 1, strlen(gen_code), f);
        fclose(f);
    }
    scan_workspace_files(win);
    open_file_and_jump(win, "natural_gen.phx", 1);

    // Compiler et exécuter immédiatement dans le terminal intégré de l'IDE
    win->show_terminal = 1;
    win->bottom_tab = 0;
    int rc = ide_term_exec_command(&win->ide, "phxc natural_gen.phx");

    char chat_reply[MAX_CHAT_TEXT];
    snprintf(chat_reply, sizeof(chat_reply),
             "[ENGINE.NATURAL:%s] Code Phoenix-Lang 64-bit genere dans natural_gen.phx et execute (rc=%d).\n%.700s",
             eng, rc, gen_code);
    push_chat_msg(win, 0, chat_reply);
    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[ENGINE.NATURAL:%s] natural_gen.phx genere, ouvert et execute (rc=%d)", eng, rc);
}

static void submit_ai_prompt_real(PhxNativeWindow* win) {
    if (!win || win->prompt_text[0] == '\0') return;
    if (strncmp(win->prompt_text, "/natural ", 9) == 0 || strncmp(win->prompt_text, "/nat ", 5) == 0) {
        const char* p = (win->prompt_text[2] == 'a' && win->prompt_text[3] == 't' && win->prompt_text[4] == ' ')
                        ? (win->prompt_text + 5) : (win->prompt_text + 9);
        char pcopy[256];
        snprintf(pcopy, sizeof(pcopy), "%.250s", p);
        win->prompt_text[0] = '\0';
        run_natural_engine_in_ide(win, pcopy);
        return;
    }
    pthread_mutex_lock(&win->ai_mutex);
    if (win->ai_busy) {
        pthread_mutex_unlock(&win->ai_mutex);
        return;
    }
    win->ai_busy = 1;
    pthread_mutex_unlock(&win->ai_mutex);

    push_chat_msg(win, 1, win->prompt_text);

    AiJob* job = (AiJob*)calloc(1, sizeof(AiJob));
    if (!job) {
        pthread_mutex_lock(&win->ai_mutex);
        win->ai_busy = 0;
        pthread_mutex_unlock(&win->ai_mutex);
        return;
    }
    job->win = win;
    job->use_context = win->ai_use_context;
    snprintf(job->active_model, sizeof(job->active_model), "%s", win->active_model);

    if (win->ai_use_context) {
        const char* cur_file = (win->file_count > 0) ? win->files[win->selected_file] : "untitled.phx";
        const char* latest_diag = (win->debug_log_count > 0) ? win->debug_logs[win->debug_log_count - 1].message : "";
        ide_assemble_ai_context(&win->ide, win->prompt_text, cur_file,
                                win->lines, win->line_count, win->cursor_line, latest_diag,
                                job->system_prompt, sizeof(job->system_prompt),
                                job->full_prompt, sizeof(job->full_prompt));
        snprintf(win->last_status_log, sizeof(win->last_status_log),
                 "[AI+CTX] Requete RRF+KV-Cache envoyee (%s | %d f / %d sym)...",
                 win->active_model[0] ? win->active_model : "auto",
                 win->ide.file_count, win->ide.symbol_count);
    } else {
        snprintf(job->full_prompt, sizeof(job->full_prompt), "%s", win->prompt_text);
        snprintf(win->last_status_log, sizeof(win->last_status_log),
                 "[AI] Requete directe envoyee (%s)...",
                 win->active_model[0] ? win->active_model : "auto");
    }
    win->prompt_text[0] = '\0';

    pthread_t th;
    if (pthread_create(&th, NULL, ai_worker_thread, job) == 0) {
        pthread_detach(th);
    } else {
        free(job);
        pthread_mutex_lock(&win->ai_mutex);
        win->ai_busy = 0;
        pthread_mutex_unlock(&win->ai_mutex);
    }
}

typedef struct {
    PhxNativeWindow* win;
    char prefix[1536];
    char suffix[768];
    char active_model[128];
} FimJob;

static void* fim_worker_thread(void* arg) {
    FimJob* job = (FimJob*)arg;
    PhxNativeWindow* win = job->win;
    char comp[512] = "";
    int rc = phx_ai_fim_complete(job->prefix, job->suffix, job->active_model, comp, sizeof(comp), &win->ai_active_pid);

    pthread_mutex_lock(&win->ai_mutex);
    if (rc == 0 && comp[0] != '\0') {
        snprintf(win->fim_pending, sizeof(win->fim_pending), "%s", comp);
        win->fim_has_result = 1;
    } else {
        snprintf(win->last_status_log, sizeof(win->last_status_log),
                 "[FIM] Indisponible (%s)", comp[0] ? comp : "aucun serveur IA actif");
    }
    win->fim_busy = 0;
    win->ai_active_pid = 0;
    pthread_mutex_unlock(&win->ai_mutex);

    free(job);
    return NULL;
}

static void trigger_fim_completion(PhxNativeWindow* win) {
    if (!win || win->line_count <= 0) return;
    pthread_mutex_lock(&win->ai_mutex);
    if (win->fim_busy || win->ai_busy) {
        pthread_mutex_unlock(&win->ai_mutex);
        return;
    }
    win->fim_busy = 1;
    pthread_mutex_unlock(&win->ai_mutex);

    clamp_cursor(win);
    FimJob* job = (FimJob*)calloc(1, sizeof(FimJob));
    if (!job) {
        pthread_mutex_lock(&win->ai_mutex);
        win->fim_busy = 0;
        pthread_mutex_unlock(&win->ai_mutex);
        return;
    }
    job->win = win;
    snprintf(job->active_model, sizeof(job->active_model), "%s", win->active_model);

    // Extraire le préfixe (15 lignes avant + début ligne courante) et le suffixe (fin ligne courante + 8 lignes après)
    int start_l = win->cursor_line - 15;
    if (start_l < 0) start_l = 0;
    size_t pos = 0;
    for (int i = start_l; i < win->cursor_line && pos + 8 < sizeof(job->prefix); i++) {
        pos += (size_t)snprintf(job->prefix + pos, sizeof(job->prefix) - pos, "%s\n", win->lines[i] ? win->lines[i] : "");
    }
    const char* cur = win->lines[win->cursor_line] ? win->lines[win->cursor_line] : "";
    int clen = (int)strlen(cur);
    int ccol = win->cursor_col <= clen ? win->cursor_col : clen;
    if (pos + (size_t)ccol + 2 < sizeof(job->prefix)) {
        memcpy(job->prefix + pos, cur, (size_t)ccol);
        job->prefix[pos + (size_t)ccol] = '\0';
    }

    size_t spos = 0;
    spos += (size_t)snprintf(job->suffix + spos, sizeof(job->suffix) - spos, "%s\n", cur + ccol);
    int end_l = win->cursor_line + 8;
    if (end_l >= win->line_count) end_l = win->line_count - 1;
    for (int i = win->cursor_line + 1; i <= end_l && spos + 8 < sizeof(job->suffix); i++) {
        spos += (size_t)snprintf(job->suffix + spos, sizeof(job->suffix) - spos, "%s\n", win->lines[i] ? win->lines[i] : "");
    }

    snprintf(win->last_status_log, sizeof(win->last_status_log),
             "[FIM] Prediction Fill-in-the-Middle en cours (%s)...",
             win->active_model[0] ? win->active_model : "auto");

    pthread_t th;
    if (pthread_create(&th, NULL, fim_worker_thread, job) == 0) {
        pthread_detach(th);
    } else {
        free(job);
        pthread_mutex_lock(&win->ai_mutex);
        win->fim_busy = 0;
        pthread_mutex_unlock(&win->ai_mutex);
    }
}

// ============================================================
// RENDU OPENGL
// ============================================================

static GLuint upload_alpha_atlas(const unsigned char* alpha_pixels, int w, int h) {
    size_t total = (size_t)w * (size_t)h;
    unsigned char* rgba = (unsigned char*)malloc(total * 4);
    if (!rgba) return 0;
    for (size_t i = 0; i < total; i++) {
        rgba[i * 4 + 0] = 255;
        rgba[i * 4 + 1] = 255;
        rgba[i * 4 + 2] = 255;
        rgba[i * 4 + 3] = alpha_pixels[i];
    }
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    free(rgba);
    return tex;
}

static void init_font_texture(PhxNativeWindow* win) {
    if (win->font_ready) return;
    win->font_ui_tex = upload_alpha_atlas(PHX_FONT_UI_PIXELS, PHX_FONT_UI_W, PHX_FONT_UI_H);
    win->font_code_tex = upload_alpha_atlas(PHX_FONT_CODE_PIXELS, PHX_FONT_CODE_W, PHX_FONT_CODE_H);
    win->font_ready = (win->font_ui_tex != 0 && win->font_code_tex != 0) ? 1 : 0;
}

static int decode_utf8_glyph_index(const unsigned char** pp) {
    const unsigned char* p = *pp;
    unsigned int cp = 0;
    if (p[0] < 0x80) {
        cp = p[0];
        *pp = p + 1;
    } else if ((p[0] & 0xE0) == 0xC0 && p[1] != 0) {
        cp = ((unsigned int)(p[0] & 0x1F) << 6) | (unsigned int)(p[1] & 0x3F);
        *pp = p + 2;
    } else if ((p[0] & 0xF0) == 0xE0 && p[1] != 0 && p[2] != 0) {
        cp = ((unsigned int)(p[0] & 0x0F) << 12) | ((unsigned int)(p[1] & 0x3F) << 6) | (unsigned int)(p[2] & 0x3F);
        *pp = p + 3;
        if (cp == 0x2022 || cp == 0x00B7) cp = 0xB7; // bullet -> middle dot
        else if (cp == 0x2013 || cp == 0x2014) cp = '-';
        else if (cp == 0x2018 || cp == 0x2019) cp = '\'';
        else if (cp == 0x201C || cp == 0x201D) cp = '"';
        else if (cp == 0x2192) cp = '>';
        else cp = ' ';
    } else if ((p[0] & 0xF8) == 0xF0 && p[1] != 0 && p[2] != 0 && p[3] != 0) {
        *pp = p + 4;
        cp = ' ';
    } else {
        *pp = p + 1;
        cp = ' ';
    }

    if (cp >= 32 && cp <= 126) return (int)(cp - 32);
    if (cp >= 160 && cp <= 255) return 95 + (int)(cp - 160);
    return 0; // espace
}

static float measure_text_w(int is_code, float px_size, const char* text) {
    if (!text) return 0.0f;
    const PhxFontGlyph* glyphs = is_code ? PHX_FONT_CODE_GLYPHS : PHX_FONT_UI_GLYPHS;
    float s = px_size / (float)PHX_FONT_BASE_PX;
    float w = 0.0f;
    const unsigned char* p = (const unsigned char*)text;
    while (*p) {
        if (*p == '\t') {
            w += (float)glyphs[0].advance * s * 4.0f;
            p++;
            continue;
        }
        int idx = decode_utf8_glyph_index(&p);
        w += (float)glyphs[idx].advance * s;
    }
    return w;
}

static void draw_rect(float x, float y, float w, float h, float r, float g, float b, float a) {
    glDisable(GL_TEXTURE_2D);
    glColor4f(r, g, b, a);
    glBegin(GL_QUADS);
    glVertex2f(x,     y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x,     y + h);
    glEnd();
}

static void draw_rect_border(float x, float y, float w, float h, float r, float g, float b, float a) {
    draw_rect(x, y, w, 1.0f, r, g, b, a);
    draw_rect(x, y + h - 1.0f, w, 1.0f, r, g, b, a);
    draw_rect(x, y, 1.0f, h, r, g, b, a);
    draw_rect(x + w - 1.0f, y, 1.0f, h, r, g, b, a);
}

static void draw_text_ex(PhxNativeWindow* win, int is_code, float x, float y, float px_size, float max_w,
                         float r, float g, float b, const char* text) {
    if (!text || !win->font_ready) return;
    const PhxFontGlyph* glyphs = is_code ? PHX_FONT_CODE_GLYPHS : PHX_FONT_UI_GLYPHS;
    float aw = (float)(is_code ? PHX_FONT_CODE_W : PHX_FONT_UI_W);
    float ah = (float)(is_code ? PHX_FONT_CODE_H : PHX_FONT_UI_H);
    GLuint tex = is_code ? win->font_code_tex : win->font_ui_tex;
    float s = px_size / (float)PHX_FONT_BASE_PX;
    float top_trim = is_code ? 4.0f : 6.0f;

    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex);
    glColor4f(r, g, b, 1.0f);
    glBegin(GL_QUADS);
    float cx = x;
    const unsigned char* p = (const unsigned char*)text;
    while (*p) {
        if (*p == '\t') {
            cx += (float)glyphs[0].advance * s * 4.0f;
            p++;
            continue;
        }
        int idx = decode_utf8_glyph_index(&p);
        const PhxFontGlyph* gl = &glyphs[idx];
        float adv = (float)gl->advance * s;
        if (max_w > 0.0f && (cx + adv - x) > max_w) break;

        if (gl->w > 0 && gl->h > 0) {
            float gx = (float)((int)(cx + (float)gl->xoff * s + 10000.5f) - 10000);
            float gy = (float)((int)(y + ((float)gl->yoff - top_trim) * s + 10000.5f) - 10000);
            float gw = (float)gl->w * s;
            float gh = (float)gl->h * s;

            float u0 = (float)gl->x / aw;
            float v0 = (float)gl->y / ah;
            float u1 = (float)(gl->x + gl->w) / aw;
            float v1 = (float)(gl->y + gl->h) / ah;

            glTexCoord2f(u0, v0); glVertex2f(gx,      gy);
            glTexCoord2f(u1, v0); glVertex2f(gx + gw, gy);
            glTexCoord2f(u1, v1); glVertex2f(gx + gw, gy + gh);
            glTexCoord2f(u0, v1); glVertex2f(gx,      gy + gh);
        }
        cx += adv;
    }
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

static void draw_text_centered(PhxNativeWindow* win, int is_code,
                               float rx, float ry, float rw, float rh, float px_size,
                               float r, float g, float b, const char* text) {
    if (!text) return;
    float tw = measure_text_w(is_code, px_size, text);
    float tx = rx + (rw - tw) * 0.5f;
    if (tx < rx + 4.0f) tx = rx + 4.0f;
    float ty = ry + (rh - px_size * 0.85f) * 0.5f;
    draw_text_ex(win, is_code, tx, ty, px_size, rw - 8.0f, r, g, b, text);
}

static int is_struct_kw(const char* tok, size_t len) {
    static const char* kws[] = {
        "import", "module", "class", "view", "component", "config",
        "settings", "process", "function", "fn", "struct", "type", "enum",
        "PROGRAM", "DATA", "RECORD", "ENUM", "CONST", "USE",
        "SILICON", "MATH", "PROC", "MAIN", "END", "GIVES",
        "PTR", "ARENA", "VAULT", "AFX", "LOGIC", "DOMAIN", "STR", "NATURAL"
    };
    for (size_t i = 0; i < sizeof(kws) / sizeof(kws[0]); i++) {
        if (strlen(kws[i]) == len && strncmp(tok, kws[i], len) == 0) return 1;
    }
    return 0;
}

static int is_ctrl_kw(const char* tok, size_t len) {
    static const char* kws[] = {
        "let", "const", "var", "if", "else", "while", "for", "return",
        "true", "false", "null", "break", "continue", "match", "async", "await",
        "WHEN", "THEN", "OTHERWISE", "LOOP", "DO", "PARALLEL", "TO", "SET",
        "COMPUTE", "PERFORM", "EXEC", "DISPLAY", "GIVE", "HALT",
        "SYSCALL", "SIZEOF", "OFFSET", "FACT", "QUERY",
        "MOV", "ADD", "SUB", "MUL", "DIV", "LOAD64", "STORE64", "OUT", "RET"
    };
    for (size_t i = 0; i < sizeof(kws) / sizeof(kws[0]); i++) {
        if (strlen(kws[i]) == len && strncmp(tok, kws[i], len) == 0) return 1;
    }
    return 0;
}

static void draw_code_line_highlighted(PhxNativeWindow* win, float x, float y, float px_size,
                                       float max_w, const char* line) {
    if (!line || !*line) return;
    float cx = x;
    const char* p = line;
    while (*p && (cx - x) < max_w) {
        // Commentaire //
        if (p[0] == '/' && p[1] == '/') {
            draw_text_ex(win, 1, cx, y, px_size, max_w - (cx - x), 0.48f, 0.56f, 0.66f, p);
            return;
        }
        // Chaîne "..." ou '...'
        if (*p == '"' || *p == '\'') {
            char q = *p;
            const char* s = p++;
            while (*p && *p != q) {
                if (*p == '\\' && p[1]) p += 2;
                else p++;
            }
            if (*p == q) p++;
            size_t len = (size_t)(p - s);
            char seg[256];
            if (len >= sizeof(seg)) len = sizeof(seg) - 1;
            memcpy(seg, s, len);
            seg[len] = '\0';
            draw_text_ex(win, 1, cx, y, px_size, max_w - (cx - x), 0.54f, 0.88f, 0.56f, seg);
            cx += measure_text_w(1, px_size, seg);
            continue;
        }
        // Nombre
        if (isdigit((unsigned char)*p)) {
            const char* s = p;
            while (*p && (isalnum((unsigned char)*p) || *p == '.')) p++;
            size_t len = (size_t)(p - s);
            char seg[64];
            if (len >= sizeof(seg)) len = sizeof(seg) - 1;
            memcpy(seg, s, len);
            seg[len] = '\0';
            draw_text_ex(win, 1, cx, y, px_size, max_w - (cx - x), 0.96f, 0.72f, 0.42f, seg);
            cx += measure_text_w(1, px_size, seg);
            continue;
        }
        // Identifiant / Mot-clé / Type
        if (isalpha((unsigned char)*p) || *p == '_') {
            const char* s = p;
            while (*p && (isalnum((unsigned char)*p) || *p == '_')) p++;
            size_t len = (size_t)(p - s);
            char seg[128];
            if (len >= sizeof(seg)) len = sizeof(seg) - 1;
            memcpy(seg, s, len);
            seg[len] = '\0';
            float cr = 0.88f, cg = 0.91f, cb = 0.96f;
            if (is_struct_kw(s, len)) {
                cr = 0.98f; cg = 0.54f; cb = 0.25f;
            } else if (is_ctrl_kw(s, len)) {
                cr = 0.74f; cg = 0.58f; cb = 0.98f;
            } else if (isupper((unsigned char)s[0])) {
                cr = 0.44f; cg = 0.84f; cb = 0.96f;
            } else if (*p == '(') {
                cr = 0.56f; cg = 0.78f; cb = 1.00f;
            }
            draw_text_ex(win, 1, cx, y, px_size, max_w - (cx - x), cr, cg, cb, seg);
            cx += measure_text_w(1, px_size, seg);
            continue;
        }
        // Espaces / ponctuation regroupés
        const char* s = p++;
        while (*p && !isalnum((unsigned char)*p) && *p != '_' && *p != '"' && *p != '\'' &&
               !(p[0] == '/' && p[1] == '/')) {
            p++;
        }
        size_t len = (size_t)(p - s);
        char seg[128];
        if (len >= sizeof(seg)) len = sizeof(seg) - 1;
        memcpy(seg, s, len);
        seg[len] = '\0';
        draw_text_ex(win, 1, cx, y, px_size, max_w - (cx - x), 0.76f, 0.80f, 0.88f, seg);
        cx += measure_text_w(1, px_size, seg);
    }
}

// ============================================================
// BARRES DE DÉFILEMENT + BOUTONS ▲/▼ (Explorer, Éditeur, AI)
// ============================================================

typedef struct {
    float x, y, w, h;
    float btn_h;
    float track_y, track_h;
    float thumb_y, thumb_h;
    int   max_scroll;
    int   scroll_val;
} PhxScrollbar;

static void compute_scrollbar(float x, float y, float w, float h,
                              int visible_span, int total_span, int scroll_val,
                              PhxScrollbar* sb) {
    sb->x = x;
    sb->y = y;
    sb->w = w;
    sb->h = h;
    sb->btn_h = (h >= 54.0f) ? 16.0f : (h * 0.25f);
    sb->track_y = y + sb->btn_h + 1.0f;
    sb->track_h = h - 2.0f * sb->btn_h - 2.0f;
    if (sb->track_h < 12.0f) sb->track_h = 12.0f;

    int max_s = total_span - visible_span;
    if (max_s < 0) max_s = 0;
    sb->max_scroll = max_s;
    if (scroll_val < 0) scroll_val = 0;
    if (scroll_val > max_s) scroll_val = max_s;
    sb->scroll_val = scroll_val;

    if (max_s == 0 || total_span <= 0) {
        sb->thumb_h = sb->track_h;
        sb->thumb_y = sb->track_y;
    } else {
        float ratio = (float)visible_span / (float)total_span;
        float th = sb->track_h * ratio;
        if (th < 22.0f) th = 22.0f;
        if (th > sb->track_h) th = sb->track_h;
        sb->thumb_h = th;
        float travel = sb->track_h - th;
        sb->thumb_y = sb->track_y + (travel * (float)scroll_val / (float)max_s);
    }
}

static void draw_triangle(float x1, float y1, float x2, float y2, float x3, float y3,
                          float r, float g, float b, float a) {
    glDisable(GL_TEXTURE_2D);
    glColor4f(r, g, b, a);
    glBegin(GL_TRIANGLES);
    glVertex2f(x1, y1);
    glVertex2f(x2, y2);
    glVertex2f(x3, y3);
    glEnd();
}

static void draw_line_seg(float x1, float y1, float x2, float y2, float r, float g, float b, float a) {
    glDisable(GL_TEXTURE_2D);
    glColor4f(r, g, b, a);
    glLineWidth(1.3f);
    glBegin(GL_LINES);
    glVertex2f(x1, y1);
    glVertex2f(x2, y2);
    glEnd();
}

// Icône 1 : New File (page + badge +)
static void draw_icon_new_file(float bx, float by, float r, float g, float b) {
    float x = bx + 5.0f, y = by + 2.0f;
    // Contour document avec coin plié
    draw_line_seg(x, y, x + 6, y, r, g, b, 1.0f);
    draw_line_seg(x + 6, y, x + 10, y + 4, r, g, b, 1.0f);
    draw_line_seg(x + 10, y + 4, x + 10, y + 7, r, g, b, 1.0f);
    draw_line_seg(x, y, x, y + 13, r, g, b, 1.0f);
    draw_line_seg(x, y + 13, x + 6, y + 13, r, g, b, 1.0f);
    // Signe + en bas à droite
    draw_line_seg(x + 9.5f, y + 8.0f, x + 9.5f, y + 14.0f, r, g, b, 1.0f);
    draw_line_seg(x + 6.5f, y + 11.0f, x + 12.5f, y + 11.0f, r, g, b, 1.0f);
}

// Icône 2 : New Folder (dossier + badge +)
static void draw_icon_new_folder(float bx, float by, float r, float g, float b) {
    float x = bx + 4.0f, y = by + 3.0f;
    // Onglet + corps dossier
    draw_line_seg(x, y, x + 5, y, r, g, b, 1.0f);
    draw_line_seg(x + 5, y, x + 7, y + 2, r, g, b, 1.0f);
    draw_line_seg(x + 7, y + 2, x + 13, y + 2, r, g, b, 1.0f);
    draw_line_seg(x + 13, y + 2, x + 13, y + 6, r, g, b, 1.0f);
    draw_line_seg(x, y, x, y + 11, r, g, b, 1.0f);
    draw_line_seg(x, y + 11, x + 6, y + 11, r, g, b, 1.0f);
    // Signe + en bas à droite
    draw_line_seg(x + 10.5f, y + 7.0f, x + 10.5f, y + 13.0f, r, g, b, 1.0f);
    draw_line_seg(x + 7.5f, y + 10.0f, x + 13.5f, y + 10.0f, r, g, b, 1.0f);
}

// Icône 3 : Refresh Explorer (flèche circulaire)
static void draw_icon_refresh(float bx, float by, float r, float g, float b) {
    float cx = bx + 11.0f, cy = by + 9.0f;
    // Arc octogonal ouvert à droite
    float pts[7][2] = {
        { cx + 4.5f, cy - 2.5f },
        { cx + 2.0f, cy - 5.0f },
        { cx - 2.5f, cy - 4.5f },
        { cx - 5.0f, cy - 1.0f },
        { cx - 4.0f, cy + 3.5f },
        { cx + 0.0f, cy + 5.0f },
        { cx + 4.0f, cy + 3.0f }
    };
    for (int i = 0; i < 6; i++) {
        draw_line_seg(pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1], r, g, b, 1.0f);
    }
    // Pointe de flèche en haut à droite
    draw_line_seg(cx + 4.5f, cy - 2.5f, cx + 4.5f, cy - 5.5f, r, g, b, 1.0f);
    draw_line_seg(cx + 4.5f, cy - 2.5f, cx + 1.5f, cy - 2.5f, r, g, b, 1.0f);
}

// Icône 4 : Collapse Folders (carrés empilés avec -)
static void draw_icon_collapse_all(float bx, float by, float r, float g, float b) {
    float x = bx + 5.0f, y = by + 3.0f;
    // Carré avant
    draw_rect_border(x, y, 10.0f, 10.0f, r, g, b, 1.0f);
    // Bord décalé arrière (bas + droite)
    draw_line_seg(x + 3.0f, y + 12.0f, x + 12.0f, y + 12.0f, r, g, b, 0.85f);
    draw_line_seg(x + 12.0f, y + 3.0f, x + 12.0f, y + 12.0f, r, g, b, 0.85f);
    // Trait "-" au centre
    draw_line_seg(x + 2.5f, y + 5.0f, x + 7.5f, y + 5.0f, r, g, b, 1.0f);
}

static void draw_scrollbar(const PhxScrollbar* sb, int is_dragging, float acc_r, float acc_g, float acc_b) {
    // Fond piste
    draw_rect(sb->x, sb->y, sb->w, sb->h, 0.055f, 0.065f, 0.098f, 1.0f);
    draw_rect_border(sb->x, sb->y, sb->w, sb->h, 0.16f, 0.19f, 0.27f, 1.0f);

    float cx = sb->x + sb->w * 0.5f;
    float tri_w = sb->w * 0.28f;
    float tri_h = sb->btn_h * 0.28f;

    // Bouton ▲ haut
    draw_rect(sb->x + 1.0f, sb->y + 1.0f, sb->w - 2.0f, sb->btn_h - 1.0f, 0.12f, 0.15f, 0.22f, 1.0f);
    float up_cy = sb->y + sb->btn_h * 0.5f;
    float arrow_col = (sb->scroll_val > 0) ? 0.86f : 0.40f;
    draw_triangle(cx, up_cy - tri_h,
                  cx - tri_w, up_cy + tri_h,
                  cx + tri_w, up_cy + tri_h,
                  arrow_col, arrow_col + 0.03f, arrow_col + 0.08f, 1.0f);

    // Bouton ▼ bas
    float dn_y = sb->y + sb->h - sb->btn_h;
    draw_rect(sb->x + 1.0f, dn_y, sb->w - 2.0f, sb->btn_h - 1.0f, 0.12f, 0.15f, 0.22f, 1.0f);
    float dn_cy = dn_y + sb->btn_h * 0.5f;
    float dn_col = (sb->scroll_val < sb->max_scroll) ? 0.86f : 0.40f;
    draw_triangle(cx - tri_w, dn_cy - tri_h,
                  cx + tri_w, dn_cy - tri_h,
                  cx, dn_cy + tri_h,
                  dn_col, dn_col + 0.03f, dn_col + 0.08f, 1.0f);

    // Curseur (thumb)
    if (is_dragging) {
        draw_rect(sb->x + 2.0f, sb->thumb_y, sb->w - 4.0f, sb->thumb_h, acc_r, acc_g, acc_b, 0.95f);
    } else if (sb->max_scroll > 0) {
        draw_rect(sb->x + 2.0f, sb->thumb_y, sb->w - 4.0f, sb->thumb_h, 0.28f, 0.34f, 0.48f, 0.95f);
    } else {
        draw_rect(sb->x + 2.0f, sb->thumb_y, sb->w - 4.0f, sb->thumb_h, 0.15f, 0.18f, 0.25f, 0.65f);
    }
}

static float compute_chat_metrics(const Conversation* c, float chat_px, float chat_max_w, float chat_lh,
                                  int msg_lines[MAX_CHAT_MSGS], float msg_heights[MAX_CHAT_MSGS]) {
    float total_h = 0.0f;
    for (int i = 0; i < c->msg_count; i++) {
        const char* p = c->msgs[i].text;
        int nlines = 0;
        while (*p && nlines < 18) {
            int col = 0;
            int last_sp = -1;
            char probe[128];
            while (p[col] && p[col] != '\n' && col < 120) {
                if (p[col] == ' ') last_sp = col;
                probe[col] = p[col];
                probe[col + 1] = '\0';
                if (measure_text_w(0, chat_px, probe) > chat_max_w) break;
                col++;
            }
            if (p[col] == '\0') {
                nlines++;
                break;
            } else if (p[col] == '\n') {
                nlines++;
                p += col + 1;
            } else {
                int take = (last_sp > 0) ? last_sp : (col > 0 ? col : 1);
                nlines++;
                p += take;
                while (*p == ' ') p++;
            }
        }
        if (nlines < 1) nlines = 1;
        msg_lines[i] = nlines;
        msg_heights[i] = 28.0f + (float)nlines * chat_lh;
        total_h += msg_heights[i] + 8.0f;
    }
    return total_h;
}

static void get_panel_scrollbars(PhxNativeWindow* win, int win_w, int win_h,
                                 LeftSidebarLayout* L_out,
                                 PhxScrollbar* sb_exp, PhxScrollbar* sb_ed, PhxScrollbar* sb_ai) {
    float menu_h = 30.0f;
    float top_h = 38.0f;
    float left_w = 310.0f;
    float right_w = 340.0f;
    float status_h = 26.0f;
    float term_h = win->show_terminal ? 190.0f : 0.0f;
    float content_y = menu_h + top_h;
    float center_w = (float)win_w - left_w - right_w;
    if (center_w < 260.0f) center_w = 260.0f;
    float editor_h = (float)win_h - content_y - status_h - term_h;
    if (editor_h < 120.0f) editor_h = 120.0f;
    float right_x = left_w + center_w;

    LeftSidebarLayout L;
    compute_left_sidebar_layout(content_y, (float)win_h, status_h, &L);
    if (L_out) *L_out = L;

    // 1. Scrollbar Explorateur
    float exp_sb_y = L.sec1_y + 24.0f;
    float exp_sb_h = L.sec2_y - exp_sb_y - 4.0f;
    int exp_total = win->explorer_collapsed ? 0 : win->file_count;
    compute_scrollbar(left_w - 18.0f, exp_sb_y, 14.0f, exp_sb_h,
                      L.max_files_vis, exp_total, win->explorer_scroll, sb_exp);
    win->explorer_scroll = sb_exp->scroll_val;

    // 2. Scrollbar Éditeur (tient compte du pliage de code)
    int vis_map[MAX_LINES];
    int total_vis = build_visible_line_map(win, vis_map, MAX_LINES);
    int ed_vis = (int)((editor_h - 14.0f) / 20.0f);
    if (ed_vis < 1) ed_vis = 1;
    compute_scrollbar(right_x - 16.0f, content_y + 2.0f, 15.0f, editor_h - 4.0f,
                      ed_vis, total_vis, win->scroll_y, sb_ed);
    win->scroll_y = sb_ed->scroll_val;

    // 3. Scrollbar AI Chat (en pixels, au-dessus de la barre Contexte/FIM)
    float chat_y = content_y + 10.0f;
    float prompt_y = (float)win_h - status_h - 92.0f;
    float ctx_bar_y = prompt_y - 28.0f;
    float chat_view_h = ctx_bar_y - chat_y - 6.0f;
    if (chat_view_h < 40.0f) chat_view_h = 40.0f;

    float total_chat_h = 0.0f;
    if (win->chat_count > 0 && win->selected_chat >= 0 && win->selected_chat < win->chat_count) {
        int tmp_lines[MAX_CHAT_MSGS];
        float tmp_heights[MAX_CHAT_MSGS];
        float chat_max_w = right_w - 66.0f;
        total_chat_h = compute_chat_metrics(&win->chats[win->selected_chat], 13.0f, chat_max_w, 17.0f,
                                            tmp_lines, tmp_heights);
    }
    int max_ai_s = (int)(total_chat_h - chat_view_h);
    if (max_ai_s < 0) max_ai_s = 0;
    if (win->ai_chat_auto_bottom) {
        win->ai_chat_scroll = max_ai_s;
        win->ai_chat_auto_bottom = 0;
    }
    compute_scrollbar((float)win_w - 17.0f, chat_y, 15.0f, chat_view_h,
                      (int)chat_view_h, (int)total_chat_h, win->ai_chat_scroll, sb_ai);
    win->ai_chat_scroll = sb_ai->scroll_val;
}

static int in_rect(double mx, double my, float x, float y, float w, float h) {
    return mx >= x && mx <= (x + w) && my >= y && my <= (y + h);
}

static int handle_scrollbar_press(double mx, double my, const PhxScrollbar* sb, int step,
                                  int* scroll_val, int* drag_target, int target_id, float* drag_offset) {
    if (!in_rect(mx, my, sb->x, sb->y, sb->w, sb->h)) return 0;

    // Bouton ▲ haut
    if (my <= sb->y + sb->btn_h) {
        *scroll_val -= step;
        if (*scroll_val < 0) *scroll_val = 0;
        return 1;
    }
    // Bouton ▼ bas
    if (my >= sb->y + sb->h - sb->btn_h) {
        *scroll_val += step;
        if (*scroll_val > sb->max_scroll) *scroll_val = sb->max_scroll;
        return 1;
    }
    // Curseur (début glisser-déposer)
    if (my >= sb->thumb_y && my <= sb->thumb_y + sb->thumb_h) {
        *drag_target = target_id;
        *drag_offset = (float)my - sb->thumb_y;
        return 1;
    }
    // Clic direct dans la piste -> saut proportionnel + début glisser
    if (sb->max_scroll > 0 && sb->track_h > sb->thumb_h) {
        float pos = ((float)my - sb->track_y - sb->thumb_h * 0.5f) / (sb->track_h - sb->thumb_h);
        if (pos < 0.0f) pos = 0.0f;
        if (pos > 1.0f) pos = 1.0f;
        *scroll_val = (int)(pos * (float)sb->max_scroll + 0.5f);
        *drag_target = target_id;
        *drag_offset = sb->thumb_h * 0.5f;
    }
    return 1;
}

// ============================================================
// CALLBACKS CLAVIER / SOURIS
// ============================================================

static void on_cursor_pos(GLFWwindow* handle, double mx, double my) {
    PhxNativeWindow* win = (PhxNativeWindow*)glfwGetWindowUserPointer(handle);
    if (!win) return;
    win->mouse_x = mx;
    win->mouse_y = my;
    if (win->ui_mode == 1) return;

    // Ouverture automatique en cascade des sous-menus du menu File au survol
    if (win->active_menu == 0) {
        int win_w = 0, win_h = 0;
        glfwGetWindowSize(handle, &win_w, &win_h);
        float menu_x = 12.0f;
        float menu_h = 30.0f;
        float fm_w = 0.0f, fm_h = 0.0f, row_h = 24.0f, sep_h = 9.0f;
        compute_file_menu_geometry(win_h, menu_h, &fm_w, &fm_h, &row_h, &sep_h);
        if (in_rect(mx, my, menu_x, menu_h, fm_w, fm_h)) {
            float cy = menu_h + 5.0f;
            for (int i = 0; i < FILE_MENU_ENTRY_COUNT; i++) {
                float eh = (FILE_MENU_ENTRIES[i].id < 0) ? sep_h : row_h;
                if (FILE_MENU_ENTRIES[i].id >= 0 && my >= cy && my < cy + eh) {
                    if (FILE_MENU_ENTRIES[i].submenu_id > 0) {
                        win->active_submenu = FILE_MENU_ENTRIES[i].submenu_id;
                        win->active_submenu_y = cy;
                    } else {
                        win->active_submenu = 0;
                    }
                    break;
                }
                cy += eh;
            }
        }
    }

    if (win->drag_scrollbar == 0) return;

    int win_w = 0, win_h = 0;
    glfwGetWindowSize(handle, &win_w, &win_h);
    PhxScrollbar sb_exp, sb_ed, sb_ai;
    get_panel_scrollbars(win, win_w, win_h, NULL, &sb_exp, &sb_ed, &sb_ai);

    const PhxScrollbar* sb = NULL;
    int* target_scroll = NULL;
    if (win->drag_scrollbar == 1) { sb = &sb_exp; target_scroll = &win->explorer_scroll; }
    else if (win->drag_scrollbar == 2) { sb = &sb_ed; target_scroll = &win->scroll_y; }
    else if (win->drag_scrollbar == 3) { sb = &sb_ai; target_scroll = &win->ai_chat_scroll; }
    if (!sb || !target_scroll || sb->max_scroll <= 0 || sb->track_h <= sb->thumb_h) return;

    float pos = ((float)my - win->drag_thumb_offset - sb->track_y) / (sb->track_h - sb->thumb_h);
    if (pos < 0.0f) pos = 0.0f;
    if (pos > 1.0f) pos = 1.0f;
    *target_scroll = (int)(pos * (float)sb->max_scroll + 0.5f);
}

static void on_scroll(GLFWwindow* handle, double xoff, double yoff) {
    (void)xoff;
    PhxNativeWindow* win = (PhxNativeWindow*)glfwGetWindowUserPointer(handle);
    if (!win) return;
    if (win->ui_mode == 1) {
        win->decl_scroll_y -= (int)(yoff * 40.0);
        if (win->decl_scroll_y < 0) win->decl_scroll_y = 0;
        return;
    }

    int win_w = 0, win_h = 0;
    glfwGetWindowSize(handle, &win_w, &win_h);
    double mx = 0.0, my = 0.0;
    glfwGetCursorPos(handle, &mx, &my);

    LeftSidebarLayout L;
    PhxScrollbar sb_exp, sb_ed, sb_ai;
    get_panel_scrollbars(win, win_w, win_h, &L, &sb_exp, &sb_ed, &sb_ai);

    float left_w = 310.0f;
    float right_w = 340.0f;
    float center_w = (float)win_w - left_w - right_w;
    if (center_w < 260.0f) center_w = 260.0f;
    float right_x = left_w + center_w;

    // 1. Molette dans l'Explorateur
    if (mx < left_w && my >= L.sec1_y && my < L.sec2_y) {
        win->explorer_scroll -= (yoff > 0.0 ? 1 : -1);
        if (win->explorer_scroll < 0) win->explorer_scroll = 0;
        if (win->explorer_scroll > sb_exp.max_scroll) win->explorer_scroll = sb_exp.max_scroll;
        return;
    }
    // 2. Molette dans la partie AI
    if (mx >= right_x) {
        win->ai_chat_scroll -= (int)(yoff * 44.0);
        if (win->ai_chat_scroll < 0) win->ai_chat_scroll = 0;
        if (win->ai_chat_scroll > sb_ai.max_scroll) win->ai_chat_scroll = sb_ai.max_scroll;
        return;
    }
    // 3. Molette dans l'Éditeur
    win->scroll_y -= (int)(yoff * 3.0);
    if (win->scroll_y < 0) win->scroll_y = 0;
    if (win->scroll_y > sb_ed.max_scroll) win->scroll_y = sb_ed.max_scroll;
}

static void on_char(GLFWwindow* handle, unsigned int codepoint) {
    PhxNativeWindow* win = (PhxNativeWindow*)glfwGetWindowUserPointer(handle);
    if (!win || codepoint < 32 || codepoint > 126) return;
    if (win->ui_mode == 1) return;

    if (win->focus == FOCUS_PALETTE) {
        size_t len = strlen(win->palette_query);
        if (len < sizeof(win->palette_query) - 2) {
            win->palette_query[len] = (char)codepoint;
            win->palette_query[len + 1] = '\0';
            win->palette_selected = 0;
        }
    } else if (win->focus == FOCUS_PROMPT) {
        size_t len = strlen(win->prompt_text);
        if (len < sizeof(win->prompt_text) - 2) {
            win->prompt_text[len] = (char)codepoint;
            win->prompt_text[len + 1] = '\0';
        }
    } else if (win->focus == FOCUS_MODEL_URL) {
        size_t len = strlen(win->model_url_input);
        if (len < sizeof(win->model_url_input) - 2) {
            win->model_url_input[len] = (char)codepoint;
            win->model_url_input[len + 1] = '\0';
        }
    } else if (win->focus == FOCUS_TERM_CMD) {
        size_t len = strlen(win->term_cmd_input);
        if (len < sizeof(win->term_cmd_input) - 2) {
            win->term_cmd_input[len] = (char)codepoint;
            win->term_cmd_input[len + 1] = '\0';
        }
    } else if (win->focus == FOCUS_SEARCH_WS) {
        size_t len = strlen(win->ws_search_input);
        if (len < sizeof(win->ws_search_input) - 2) {
            win->ws_search_input[len] = (char)codepoint;
            win->ws_search_input[len + 1] = '\0';
        }
    } else if (win->focus == FOCUS_FIND) {
        size_t len = strlen(win->find_query);
        if (len < sizeof(win->find_query) - 2) {
            win->find_query[len] = (char)codepoint;
            win->find_query[len + 1] = '\0';
            edit_count_find_matches(win);
        }
    } else if (win->focus == FOCUS_REPLACE) {
        size_t len = strlen(win->replace_query);
        if (len < sizeof(win->replace_query) - 2) {
            win->replace_query[len] = (char)codepoint;
            win->replace_query[len + 1] = '\0';
        }
    } else if (win->focus == FOCUS_EDITOR && win->cursor_line >= 0 && win->cursor_line < win->line_count) {
        clamp_cursor(win);
        char ch_str[2] = { (char)codepoint, '\0' };
        insert_text_at_cursor(win, ch_str);
        if (win->ac_open) {
            trigger_lsp_autocomplete(win);
        }
    }
}

static void on_key(GLFWwindow* handle, int key, int scancode, int action, int mods) {
    (void)scancode;
    PhxNativeWindow* win = (PhxNativeWindow*)glfwGetWindowUserPointer(handle);
    if (!win) return;
    if (action != GLFW_PRESS && action != GLFW_REPEAT) return;
    if (win->ui_mode == 1) {
        if (key == GLFW_KEY_ESCAPE || ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_Q)) {
            glfwSetWindowShouldClose(handle, GLFW_TRUE);
        } else if (key == GLFW_KEY_DOWN || key == GLFW_KEY_PAGE_DOWN) {
            win->decl_scroll_y += (key == GLFW_KEY_PAGE_DOWN) ? 160 : 40;
        } else if (key == GLFW_KEY_UP || key == GLFW_KEY_PAGE_UP) {
            win->decl_scroll_y -= (key == GLFW_KEY_PAGE_UP) ? 160 : 40;
            if (win->decl_scroll_y < 0) win->decl_scroll_y = 0;
        }
        return;
    }

    // Raccourcis globaux IDE & Menu File (y compris accord Ctrl+K)
    if (win->chord_ctrl_k) {
        win->chord_ctrl_k = 0;
        if (key == GLFW_KEY_O) {
            file_action_open_folder(win);
            return;
        }
        if (key == GLFW_KEY_F) {
            file_action_close_folder(win);
            return;
        }
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_K) {
        win->chord_ctrl_k = 1;
        strcpy(win->last_status_log, "[CHORD] Ctrl+K presse : appuyez sur Ctrl+O (Open Folder) ou F (Close Folder)...");
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && (mods & GLFW_MOD_SHIFT) && key == GLFW_KEY_S) {
        file_action_save_as(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_S) {
        save_current_file(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && (mods & GLFW_MOD_ALT) && key == GLFW_KEY_N) {
        file_action_new_file_dialog(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && (mods & GLFW_MOD_SHIFT) && key == GLFW_KEY_N) {
        execute_file_menu_action(win, 2);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_N) {
        file_action_new_text_file(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_O) {
        file_action_open_file(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_W) {
        file_action_close_editor(win);
        return;
    }
    if (((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_Q) ||
        ((mods & GLFW_MOD_ALT) && key == GLFW_KEY_F4)) {
        execute_file_menu_action(win, 21);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_P) {
        win->palette_open = !win->palette_open;
        if (win->palette_open) {
            win->palette_query[0] = '\0';
            win->palette_selected = 0;
            win->focus = FOCUS_PALETTE;
        } else {
            win->focus = FOCUS_EDITOR;
        }
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && (mods & GLFW_MOD_SHIFT) && key == GLFW_KEY_F) {
        execute_edit_menu_action(win, 7);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_F) {
        execute_edit_menu_action(win, 5);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && (mods & GLFW_MOD_SHIFT) && key == GLFW_KEY_H) {
        execute_edit_menu_action(win, 8);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_H) {
        execute_edit_menu_action(win, 6);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_X) {
        edit_action_cut(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_C) {
        edit_action_copy(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_V) {
        edit_action_paste(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && (mods & GLFW_MOD_SHIFT) && key == GLFW_KEY_A) {
        edit_toggle_block_comment(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) &&
        (key == GLFW_KEY_SLASH ||
         ((mods & GLFW_MOD_SHIFT) && (key == GLFW_KEY_SEMICOLON || key == GLFW_KEY_PERIOD)))) {
        edit_toggle_line_comment(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_B) {
        run_build_task(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_Z) {
        perform_undo(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_Y) {
        perform_redo(win);
        return;
    }
    if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_SPACE) {
        win->focus = FOCUS_EDITOR;
        trigger_lsp_autocomplete(win);
        return;
    }
    if ((mods & GLFW_MOD_ALT) && key == GLFW_KEY_SPACE) {
        win->focus = FOCUS_EDITOR;
        trigger_fim_completion(win);
        return;
    }
    if (key == GLFW_KEY_F12) {
        trigger_lsp_goto_def(win);
        return;
    }

    if (key == GLFW_KEY_ESCAPE) {
        if (win->palette_open) {
            win->palette_open = 0;
            win->focus = FOCUS_EDITOR;
        } else if (win->find_open) {
            win->find_open = 0;
            win->focus = FOCUS_EDITOR;
        } else if (win->ac_open) {
            win->ac_open = 0;
        } else if (win->active_menu != -1) {
            win->active_menu = -1;
            win->active_submenu = 0;
        } else if (win->focus != FOCUS_EDITOR) {
            win->focus = FOCUS_EDITOR;
        } else {
            glfwSetWindowShouldClose(handle, GLFW_TRUE);
        }
        return;
    }

    // Palette de commandes (Ctrl+P)
    if (win->focus == FOCUS_PALETTE && win->palette_open) {
        PaletteItem items[MAX_PALETTE_ITEMS];
        int n = build_palette_items(win, items, MAX_PALETTE_ITEMS);
        if (key == GLFW_KEY_BACKSPACE) {
            size_t len = strlen(win->palette_query);
            if (len > 0) win->palette_query[len - 1] = '\0';
            win->palette_selected = 0;
        } else if (key == GLFW_KEY_DOWN && n > 0) {
            win->palette_selected = (win->palette_selected + 1) % n;
        } else if (key == GLFW_KEY_UP && n > 0) {
            win->palette_selected = (win->palette_selected - 1 + n) % n;
        } else if (key == GLFW_KEY_ENTER && n > 0) {
            int sel = win->palette_selected;
            if (sel < 0 || sel >= n) sel = 0;
            execute_palette_item(win, &items[sel]);
        }
        return;
    }

    if (win->focus == FOCUS_PROMPT) {
        if (key == GLFW_KEY_BACKSPACE) {
            size_t len = strlen(win->prompt_text);
            if (len > 0) win->prompt_text[len - 1] = '\0';
        } else if (key == GLFW_KEY_ENTER) {
            submit_ai_prompt_real(win);
        }
    } else if (win->focus == FOCUS_MODEL_URL) {
        if (key == GLFW_KEY_BACKSPACE) {
            size_t len = strlen(win->model_url_input);
            if (len > 0) win->model_url_input[len - 1] = '\0';
        } else if (key == GLFW_KEY_ENTER) {
            if (strncmp(win->model_url_input, "http://", 7) == 0 ||
                strncmp(win->model_url_input, "https://", 8) == 0) {
                download_selected_or_url(win);
            } else {
                start_model_search_async(win);
            }
        }
    } else if (win->focus == FOCUS_TERM_CMD) {
        if (key == GLFW_KEY_BACKSPACE) {
            size_t len = strlen(win->term_cmd_input);
            if (len > 0) win->term_cmd_input[len - 1] = '\0';
        } else if (key == GLFW_KEY_ENTER && win->term_cmd_input[0] != '\0') {
            int rc = ide_term_exec_command(&win->ide, win->term_cmd_input);
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[TERM] '%s' -> exit=%d", win->term_cmd_input, rc);
            win->term_cmd_input[0] = '\0';
            ide_git_refresh(&win->ide);
        }
    } else if (win->focus == FOCUS_SEARCH_WS) {
        if (key == GLFW_KEY_BACKSPACE) {
            size_t len = strlen(win->ws_search_input);
            if (len > 0) win->ws_search_input[len - 1] = '\0';
        } else if (key == GLFW_KEY_ENTER && win->ws_search_input[0] != '\0') {
            int hits = ide_search_workspace(&win->ide, win->ws_search_input);
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[SEARCH] '%s' : %d resultat(s) dans %d fichier(s)",
                     win->ws_search_input, hits, win->ide.file_count);
        }
    } else if (win->focus == FOCUS_FIND) {
        if (key == GLFW_KEY_BACKSPACE) {
            size_t len = strlen(win->find_query);
            if (len > 0) win->find_query[len - 1] = '\0';
            edit_count_find_matches(win);
        } else if (key == GLFW_KEY_TAB && win->find_replace_mode) {
            win->focus = FOCUS_REPLACE;
        } else if (key == GLFW_KEY_ENTER) {
            edit_find_next(win, (mods & GLFW_MOD_SHIFT) ? 1 : 0);
        }
    } else if (win->focus == FOCUS_REPLACE) {
        if (key == GLFW_KEY_BACKSPACE) {
            size_t len = strlen(win->replace_query);
            if (len > 0) win->replace_query[len - 1] = '\0';
        } else if (key == GLFW_KEY_TAB) {
            win->focus = FOCUS_FIND;
        } else if (key == GLFW_KEY_ENTER) {
            edit_replace_current(win);
        }
    } else if (win->focus == FOCUS_EDITOR) {
        // Navigation popup Autocomplete LSP
        if (win->ac_open && win->ac_count > 0) {
            if (key == GLFW_KEY_DOWN) {
                win->ac_selected = (win->ac_selected + 1) % win->ac_count;
                return;
            } else if (key == GLFW_KEY_UP) {
                win->ac_selected = (win->ac_selected - 1 + win->ac_count) % win->ac_count;
                return;
            } else if (key == GLFW_KEY_TAB || key == GLFW_KEY_ENTER) {
                apply_lsp_autocomplete(win);
                return;
            }
        }
        clamp_cursor(win);
        if (key == GLFW_KEY_DOWN) {
            if (win->cursor_line < win->line_count - 1) win->cursor_line++;
            clamp_cursor(win);
            if (win->cursor_line >= win->scroll_y + 20) win->scroll_y++;
        } else if (key == GLFW_KEY_UP) {
            if (win->cursor_line > 0) win->cursor_line--;
            clamp_cursor(win);
            if (win->cursor_line < win->scroll_y) win->scroll_y = win->cursor_line;
        } else if (key == GLFW_KEY_LEFT) {
            if (win->cursor_col > 0) win->cursor_col--;
            else if (win->cursor_line > 0) {
                win->cursor_line--;
                win->cursor_col = win->lines[win->cursor_line] ? (int)strlen(win->lines[win->cursor_line]) : 0;
            }
        } else if (key == GLFW_KEY_RIGHT) {
            int len = win->lines[win->cursor_line] ? (int)strlen(win->lines[win->cursor_line]) : 0;
            if (win->cursor_col < len) win->cursor_col++;
            else if (win->cursor_line < win->line_count - 1) {
                win->cursor_line++;
                win->cursor_col = 0;
            }
        } else if (key == GLFW_KEY_HOME) {
            win->cursor_col = 0;
        } else if (key == GLFW_KEY_END) {
            win->cursor_col = win->lines[win->cursor_line] ? (int)strlen(win->lines[win->cursor_line]) : 0;
        } else if (key == GLFW_KEY_PAGE_UP) {
            win->cursor_line -= 15;
            if (win->cursor_line < 0) win->cursor_line = 0;
            win->scroll_y -= 15;
            if (win->scroll_y < 0) win->scroll_y = 0;
            clamp_cursor(win);
        } else if (key == GLFW_KEY_PAGE_DOWN) {
            win->cursor_line += 15;
            if (win->cursor_line >= win->line_count) win->cursor_line = win->line_count - 1;
            win->scroll_y += 15;
            clamp_cursor(win);
        } else if (key == GLFW_KEY_TAB) {
            if (!edit_emmet_expand(win, 1)) {
                insert_text_at_cursor(win, "    ");
            }
        } else if (key == GLFW_KEY_BACKSPACE && win->cursor_line >= 0 && win->cursor_line < win->line_count) {
            char* cur = win->lines[win->cursor_line];
            int len = cur ? (int)strlen(cur) : 0;
            if (win->cursor_col > 0 && cur) {
                push_undo_snapshot(win);
                memmove(cur + win->cursor_col - 1, cur + win->cursor_col, (size_t)(len - win->cursor_col + 1));
                win->cursor_col--;
                win->editor_dirty = 1;
            } else if (win->cursor_col == 0 && win->cursor_line > 0) {
                // Fusionner avec la ligne précédente
                push_undo_snapshot(win);
                char* prev = win->lines[win->cursor_line - 1] ? win->lines[win->cursor_line - 1] : "";
                int plen = (int)strlen(prev);
                int nlen = plen + len;
                if (nlen >= MAX_LINE_LEN) nlen = MAX_LINE_LEN - 1;
                char* merged = (char*)malloc((size_t)nlen + 1);
                if (merged) {
                    memcpy(merged, prev, (size_t)plen);
                    int take = nlen - plen;
                    if (take > 0 && cur) memcpy(merged + plen, cur, (size_t)take);
                    merged[nlen] = '\0';
                    free(win->lines[win->cursor_line - 1]);
                    free(win->lines[win->cursor_line]);
                    win->lines[win->cursor_line - 1] = merged;
                    for (int i = win->cursor_line; i < win->line_count - 1; i++) {
                        win->lines[i] = win->lines[i + 1];
                    }
                    win->lines[win->line_count - 1] = NULL;
                    win->line_count--;
                    win->cursor_line--;
                    win->cursor_col = plen;
                    win->editor_dirty = 1;
                }
            }
        } else if (key == GLFW_KEY_DELETE && win->cursor_line >= 0 && win->cursor_line < win->line_count) {
            char* cur = win->lines[win->cursor_line];
            int len = cur ? (int)strlen(cur) : 0;
            if (cur && win->cursor_col < len) {
                push_undo_snapshot(win);
                memmove(cur + win->cursor_col, cur + win->cursor_col + 1, (size_t)(len - win->cursor_col));
                win->editor_dirty = 1;
            }
        } else if (key == GLFW_KEY_ENTER && win->line_count < MAX_LINES - 1) {
            insert_text_at_cursor(win, "\n");
        }
    }
}

static void on_mouse_button(GLFWwindow* handle, int button, int action, int mods) {
    (void)mods;
    PhxNativeWindow* win = (PhxNativeWindow*)glfwGetWindowUserPointer(handle);
    if (!win) return;
    if (win->ui_mode == 1) {
        if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS) {
            double mx = 0.0, my = 0.0;
            glfwGetCursorPos(handle, &mx, &my);
            for (int i = 0; i < win->widget_count; i++) {
                PhxUiWidget* w = &win->widgets[i];
                if (w->kind == PHX_W_BUTTON && w->w > 0.0f &&
                    in_rect(mx, my, w->x, w->y, w->w, w->h)) {
                    snprintf(win->decl_status, sizeof(win->decl_status), "Action : %s", w->text);
                    printf("[UI] Click Button('%s')\n", w->text);
                    break;
                }
            }
        }
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE) {
        win->drag_scrollbar = 0;
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT || action != GLFW_PRESS) return;

    int win_w = 0, win_h = 0;
    glfwGetWindowSize(handle, &win_w, &win_h);
    double mx, my;
    glfwGetCursorPos(handle, &mx, &my);

    LeftSidebarLayout L;
    PhxScrollbar sb_exp, sb_ed, sb_ai;
    get_panel_scrollbars(win, win_w, win_h, &L, &sb_exp, &sb_ed, &sb_ai);

    float menu_h = 30.0f;
    float top_h = 38.0f;
    float left_w = 310.0f;
    float right_w = 340.0f;
    float status_h = 26.0f;
    float term_h = win->show_terminal ? 190.0f : 0.0f;
    float content_y = menu_h + top_h;
    float center_w = (float)win_w - left_w - right_w;
    if (center_w < 260.0f) center_w = 260.0f;
    float editor_h = (float)win_h - content_y - status_h - term_h;
    if (editor_h < 120.0f) editor_h = 120.0f;
    float right_x = left_w + center_w;

    // 0a. Palette de commandes (Ctrl+P) modale si ouverte
    if (win->palette_open) {
        float pw = 520.0f;
        float px = ((float)win_w - pw) * 0.5f;
        float py = 62.0f;
        PaletteItem items[MAX_PALETTE_ITEMS];
        int n = build_palette_items(win, items, MAX_PALETTE_ITEMS);
        float ph = 46.0f + (float)(n > 0 ? n : 1) * 24.0f + 8.0f;
        if (in_rect(mx, my, px, py, pw, ph)) {
            if (my >= py + 42.0f && n > 0) {
                int idx = (int)((my - (py + 42.0f)) / 24.0);
                if (idx >= 0 && idx < n) {
                    execute_palette_item(win, &items[idx]);
                }
            } else {
                win->focus = FOCUS_PALETTE;
            }
            return;
        }
        win->palette_open = 0;
        win->focus = FOCUS_EDITOR;
    }

    // 0b. Popup Autocomplete LSP si ouvert
    if (win->ac_open && win->ac_count > 0) {
        float gutter_w = 64.0f;
        int vis_row = win->cursor_line - win->scroll_y;
        if (vis_row < 0) vis_row = 0;
        float ac_x = left_w + gutter_w + 18.0f;
        float ac_y = content_y + 10.0f + (float)(vis_row + 1) * 20.0f;
        float ac_w = 320.0f;
        float ac_h = (float)win->ac_count * 22.0f + 8.0f;
        if (ac_y + ac_h > content_y + editor_h) ac_y = content_y + editor_h - ac_h - 4.0f;
        if (in_rect(mx, my, ac_x, ac_y, ac_w, ac_h)) {
            int idx = (int)((my - (ac_y + 4.0f)) / 22.0);
            if (idx >= 0 && idx < win->ac_count) {
                win->ac_selected = idx;
                apply_lsp_autocomplete(win);
            }
            return;
        }
        win->ac_open = 0;
    }

    // 1. Menu déroulant actif : menu File complet (22 entrées + 4 sous-menus) ou menus Edit/AI/View
    if (win->active_menu == 0) {
        float menu_x = 12.0f;
        float fm_w = 0.0f, fm_h = 0.0f, row_h = 24.0f, sep_h = 9.0f;
        compute_file_menu_geometry(win_h, menu_h, &fm_w, &fm_h, &row_h, &sep_h);

        // 1a. Sous-menu en cascade actif (New Window with Profile / Open Recent / Share / Preferences)
        if (win->active_submenu > 0) {
            char sub_labels[10][160];
            int sub_n = get_file_submenu_items(win, win->active_submenu, sub_labels, 10);
            float sub_w = 270.0f;
            float sub_row_h = 24.0f;
            float sub_h = (float)(sub_n > 0 ? sub_n : 1) * sub_row_h + 10.0f;
            float sub_x = menu_x + fm_w + 2.0f;
            float sub_y = win->active_submenu_y;
            if (sub_y + sub_h > (float)win_h - 8.0f) sub_y = (float)win_h - sub_h - 8.0f;
            if (sub_y < menu_h) sub_y = menu_h;
            if (in_rect(mx, my, sub_x, sub_y, sub_w, sub_h)) {
                int sidx = (int)((my - (sub_y + 5.0f)) / sub_row_h);
                if (sidx >= 0 && sidx < sub_n) {
                    int sid = win->active_submenu;
                    win->active_menu = -1;
                    win->active_submenu = 0;
                    execute_file_submenu_action(win, sid, sidx);
                }
                return;
            }
        }

        // 1b. Liste principale du menu File
        if (in_rect(mx, my, menu_x, menu_h, fm_w, fm_h)) {
            float cy = menu_h + 5.0f;
            for (int i = 0; i < FILE_MENU_ENTRY_COUNT; i++) {
                float eh = (FILE_MENU_ENTRIES[i].id < 0) ? sep_h : row_h;
                if (FILE_MENU_ENTRIES[i].id >= 0 && my >= cy && my < cy + eh) {
                    if (FILE_MENU_ENTRIES[i].submenu_id > 0) {
                        win->active_submenu = FILE_MENU_ENTRIES[i].submenu_id;
                        win->active_submenu_y = cy;
                        return;
                    }
                    int aid = FILE_MENU_ENTRIES[i].id;
                    win->active_menu = -1;
                    win->active_submenu = 0;
                    execute_file_menu_action(win, aid);
                    return;
                }
                cy += eh;
            }
            return;
        }
        win->active_menu = -1;
        win->active_submenu = 0;
    } else if (win->active_menu == 1) {
        float menu_x = 12.0f + 110.0f;
        float em_w = 0.0f, em_h = 0.0f, row_h = 26.0f, sep_h = 10.0f;
        compute_edit_menu_geometry(&em_w, &em_h, &row_h, &sep_h);
        if (in_rect(mx, my, menu_x, menu_h, em_w, em_h)) {
            float cy = menu_h + 5.0f;
            for (int i = 0; i < EDIT_MENU_ENTRY_COUNT; i++) {
                float eh = (EDIT_MENU_ENTRIES[i].id < 0) ? sep_h : row_h;
                if (EDIT_MENU_ENTRIES[i].id >= 0 && my >= cy && my < cy + eh) {
                    int aid = EDIT_MENU_ENTRIES[i].id;
                    win->active_menu = -1;
                    win->active_submenu = 0;
                    execute_edit_menu_action(win, aid);
                    return;
                }
                cy += eh;
            }
            return;
        }
        win->active_menu = -1;
        win->active_submenu = 0;
    } else if (win->active_menu > 1) {
        float menu_x = 12.0f + (float)win->active_menu * 110.0f;
        if (in_rect(mx, my, menu_x, menu_h, 238.0f, 120.0f)) {
            int item = (int)((my - (menu_h + 6.0f)) / 28.0);
            if (win->active_menu == 2 && item == 0) {
                win->focus = FOCUS_EDITOR;
                trigger_lsp_autocomplete(win);
            } else if (win->active_menu == 2 && item == 1) {
                trigger_fim_completion(win);
            } else if (win->active_menu == 2 && item == 2) {
                run_natural_engine_in_ide(win, NULL);
            } else if (win->active_menu == 2 && item == 3) {
                pthread_mutex_lock(&win->ai_mutex);
                phx_ai_abort_pid(win->ai_active_pid);
                win->ai_busy = 0;
                win->fim_busy = 0;
                pthread_mutex_unlock(&win->ai_mutex);
                strcpy(win->last_status_log, "[AI] Requete interrompue (SIGTERM).");
            } else if (win->active_menu == 3 && item == 0) {
                win->show_terminal = !win->show_terminal;
            } else if (win->active_menu == 3 && item == 1) {
                win->show_terminal = 1;
                win->bottom_tab = 1;
            } else if (win->active_menu == 3 && item == 2) {
                win->show_terminal = 1;
                win->bottom_tab = 2;
                win->focus = FOCUS_SEARCH_WS;
            } else if (win->active_menu == 3 && item == 3) {
                win->show_terminal = 1;
                win->bottom_tab = 3;
                ide_git_refresh(&win->ide);
            }
            win->active_menu = -1;
            win->active_submenu = 0;
            return;
        }
        win->active_menu = -1;
        win->active_submenu = 0;
    }

    // 1c. Barre Find & Replace inline (en haut à droite de l'éditeur)
    if (win->find_open) {
        float fw = 340.0f;
        float fh = win->find_replace_mode ? 66.0f : 36.0f;
        float fx = right_x - fw - 22.0f;
        float fy = content_y + 6.0f;
        if (in_rect(mx, my, fx, fy, fw, fh)) {
            if (in_rect(mx, my, fx + 8.0f, fy + 6.0f, 180.0f, 24.0f)) {
                win->focus = FOCUS_FIND;
                return;
            }
            if (in_rect(mx, my, fx + 194.0f, fy + 6.0f, 52.0f, 24.0f)) {
                edit_find_next(win, 0);
                return;
            }
            if (in_rect(mx, my, fx + 250.0f, fy + 6.0f, 52.0f, 24.0f)) {
                win->find_replace_mode = !win->find_replace_mode;
                return;
            }
            if (in_rect(mx, my, fx + 306.0f, fy + 6.0f, 26.0f, 24.0f)) {
                win->find_open = 0;
                win->focus = FOCUS_EDITOR;
                return;
            }
            if (win->find_replace_mode) {
                if (in_rect(mx, my, fx + 8.0f, fy + 36.0f, 180.0f, 24.0f)) {
                    win->focus = FOCUS_REPLACE;
                    return;
                }
                if (in_rect(mx, my, fx + 194.0f, fy + 36.0f, 66.0f, 24.0f)) {
                    edit_replace_current(win);
                    return;
                }
                if (in_rect(mx, my, fx + 264.0f, fy + 36.0f, 68.0f, 24.0f)) {
                    edit_replace_all(win);
                    return;
                }
            }
            return;
        }
    }

    // 2. Barre de menus supérieure
    if (my >= 0 && my <= menu_h) {
        for (int i = 0; i < 4; i++) {
            float mx0 = 12.0f + (float)i * 110.0f;
            if (in_rect(mx, my, mx0, 0, 105.0f, menu_h)) {
                win->active_menu = (win->active_menu == i) ? -1 : i;
                win->active_submenu = 0;
                return;
            }
        }
        return;
    }

    // 2b. Barre d'onglets multi-fichiers + bouton Ctrl+P Palette
    if (my >= menu_h && my < content_y && mx >= left_w && mx < right_x) {
        if (in_rect(mx, my, right_x - 94.0f, menu_h + 7.0f, 86.0f, 24.0f)) {
            win->palette_open = !win->palette_open;
            win->palette_query[0] = '\0';
            win->palette_selected = 0;
            win->focus = win->palette_open ? FOCUS_PALETTE : FOCUS_EDITOR;
            return;
        }
        float tx = left_w + 6.0f;
        float tab_w = 136.0f;
        for (int t = 0; t < win->open_tab_count; t++) {
            if (tx + tab_w > right_x - 100.0f) break;
            if (in_rect(mx, my, tx, menu_h + 4.0f, tab_w, top_h - 4.0f)) {
                int fidx = win->open_tabs[t];
                if (fidx >= 0 && fidx < win->file_count && fidx != win->selected_file) {
                    win->selected_file = fidx;
                    load_file_into_editor(win, win->files[fidx]);
                }
                win->focus = FOCUS_EDITOR;
                return;
            }
            tx += tab_w + 4.0f;
        }
        return;
    }

    // 3. LeftSidebar (Explorer / Conversations / Model Browser : Recherche HF+Ollama, Download, Charger, Supprimer)
    if (mx < left_w && my >= content_y && my < (float)win_h - status_h) {
        // 3a-0. Barre d'en-tête Explorer : chevron workspace + 4 boutons (New File, New Folder, Refresh, Collapse)
        if (my >= L.sec1_y && my < L.sec1_y + 23.0f) {
            float btn_y = L.sec1_y + 2.0f;
            if (in_rect(mx, my, left_w - 106.0f, btn_y, 22.0f, 18.0f)) {
                file_action_new_file_dialog(win);
                return;
            }
            if (in_rect(mx, my, left_w - 81.0f, btn_y, 22.0f, 18.0f)) {
                explorer_action_new_folder(win);
                return;
            }
            if (in_rect(mx, my, left_w - 56.0f, btn_y, 22.0f, 18.0f)) {
                scan_workspace_files(win);
                return;
            }
            if (in_rect(mx, my, left_w - 31.0f, btn_y, 22.0f, 18.0f)) {
                explorer_action_collapse_all(win);
                return;
            }
            if (mx < left_w - 110.0f) {
                win->explorer_collapsed = !win->explorer_collapsed;
                return;
            }
        }
        // 3a. Barre de défilement + boutons ▲/▼ de l'Explorateur
        if (handle_scrollbar_press(mx, my, &sb_exp, 1, &win->explorer_scroll,
                                   &win->drag_scrollbar, 1, &win->drag_thumb_offset)) {
            return;
        }
        // 3a. Explorer (clic sur fichier ou dossier)
        if (!win->explorer_collapsed && mx < left_w - 20.0f && my >= L.sec1_y + 24.0f && my < L.sec2_y) {
            win->focus = FOCUS_EDITOR;
            int row = (int)((my - (L.sec1_y + 24.0f)) / 20.0);
            int idx = win->explorer_scroll + row;
            if (row >= 0 && row < L.max_files_vis && idx >= 0 && idx < win->file_count) {
                if (win->file_is_dir[idx]) {
                    if (strcmp(win->expanded_dir, win->files[idx]) == 0) {
                        win->expanded_dir[0] = '\0';
                    } else {
                        snprintf(win->expanded_dir, sizeof(win->expanded_dir), "%.127s", win->files[idx]);
                    }
                    scan_workspace_files(win);
                    return;
                }
                win->selected_file = idx;
                load_file_into_editor(win, win->files[idx]);
                return;
            }
        }
        // 3b. Conversations
        if (in_rect(mx, my, 12.0f, L.sec2_y + 24.0f, left_w - 24.0f, 22.0f)) {
            create_new_chat(win);
            strcpy(win->last_status_log, "[STORE] Nouvelle conversation creee dans ./data/");
            return;
        }
        if (my >= L.sec2_y + 50.0f && my < L.sec3_y) {
            int cidx = (int)((my - (L.sec2_y + 50.0f)) / 20.0);
            if (cidx >= 0 && cidx < win->chat_count && cidx < L.max_chats_vis) {
                win->selected_chat = cidx;
                win->ai_chat_auto_bottom = 1;
                return;
            }
        }
        // 3c. Model Browser : Champ recherche / URL
        if (in_rect(mx, my, 12.0f, L.input_y, left_w - 24.0f, 22.0f)) {
            win->focus = FOCUS_MODEL_URL;
            return;
        }
        // Ligne boutons : [Format] [Chercher] [Download / Stop DL]
        if (in_rect(mx, my, 12.0f, L.btns_y, 94.0f, 24.0f)) {
            win->model_format_idx = (win->model_format_idx + 1) % 4;
            return;
        }
        if (in_rect(mx, my, 112.0f, L.btns_y, 92.0f, 24.0f)) {
            start_model_search_async(win);
            return;
        }
        if (in_rect(mx, my, 210.0f, L.btns_y, left_w - 222.0f, 24.0f)) {
            download_selected_or_url(win);
            return;
        }
        // Sélection d'un résultat de recherche Ollama / HuggingFace
        if (my >= L.res_y && my < L.res_y + L.res_h) {
            int ridx = (int)((my - L.res_y) / 20.0);
            pthread_mutex_lock(&win->ai_mutex);
            if (ridx >= 0 && ridx < win->search_result_count && ridx < L.max_res_vis) {
                win->selected_search_result = ridx;
                snprintf(win->last_status_log, sizeof(win->last_status_log),
                         "[SEARCH] Selectionne [%s] %s -> cliquez Download",
                         win->search_results[ridx].source, win->search_results[ridx].id);
            }
            pthread_mutex_unlock(&win->ai_mutex);
            return;
        }

        // Section Modèles Locaux + Bouton Refresh + Boutons [Charger] / [Supprimer]
        if (in_rect(mx, my, left_w - 76.0f, L.loc_y, 64.0f, 20.0f)) {
            refresh_real_models(win);
            snprintf(win->last_status_log, sizeof(win->last_status_log), "[MODEL] %d modele(s) local(aux).", win->model_count);
            return;
        }
        if (my >= L.list_y && my < L.list_y + L.list_h) {
            int midx = (int)((my - L.list_y) / 20.0);
            if (midx >= 0 && midx < win->model_count && midx < L.max_models_vis) {
                win->selected_model = midx;
                snprintf(win->last_status_log, sizeof(win->last_status_log),
                         "[MODEL] Selectionne : %s", win->models[midx]);
            }
            return;
        }
        // Bouton [Charger]
        if (in_rect(mx, my, 12.0f, L.act_y, (left_w - 30.0f) * 0.5f, 26.0f)) {
            load_selected_model(win);
            return;
        }
        // Bouton [Supprimer]
        if (in_rect(mx, my, 18.0f + (left_w - 30.0f) * 0.5f, L.act_y, (left_w - 30.0f) * 0.5f, 26.0f)) {
            delete_selected_model(win);
            return;
        }
        return;
    }

    // 4. RightSidebar : Barre de défilement AI + Barre Contexte/FIM + PromptBox & boutons réels
    if (mx >= right_x && my >= content_y && my < (float)win_h - status_h) {
        if (handle_scrollbar_press(mx, my, &sb_ai, 52, &win->ai_chat_scroll,
                                   &win->drag_scrollbar, 3, &win->drag_thumb_offset)) {
            return;
        }
        float prompt_y = (float)win_h - status_h - 92.0f;
        float ctx_bar_y = prompt_y - 28.0f;
        // Toggle Pipeline Contexte RRF+KV-Cache
        if (in_rect(mx, my, right_x + 12.0f, ctx_bar_y, 114.0f, 22.0f)) {
            win->ai_use_context = !win->ai_use_context;
            snprintf(win->last_status_log, sizeof(win->last_status_log),
                     "[AI] Pipeline Contexte (AST+RRF+KV-Cache) : %s", win->ai_use_context ? "ON" : "OFF");
            return;
        }
        // Bouton FIM (Fill-in-the-Middle)
        if (in_rect(mx, my, right_x + 132.0f, ctx_bar_y, 88.0f, 22.0f)) {
            trigger_fim_completion(win);
            return;
        }
        // Bouton Engine.Natural (Langage naturel -> Phoenix-Lang 64-bit)
        if (in_rect(mx, my, right_x + 226.0f, ctx_bar_y, right_w - 238.0f, 22.0f)) {
            run_natural_engine_in_ide(win, NULL);
            return;
        }
        if (in_rect(mx, my, right_x + 12.0f, prompt_y, right_w - 24.0f, 38.0f)) {
            win->focus = FOCUS_PROMPT;
            return;
        }
        float btn_y = prompt_y + 46.0f;
        if (in_rect(mx, my, right_x + 12.0f, btn_y, 58.0f, 28.0f)) {
            phx_capture_audio_real("./data/mic_capture.wav", 3, win->last_status_log, sizeof(win->last_status_log));
            return;
        }
        if (in_rect(mx, my, right_x + 78.0f, btn_y, 40.0f, 28.0f)) {
            char picked[256];
            if (phx_open_file_picker_real(picked, sizeof(picked)) == 0) {
                snprintf(win->last_status_log, sizeof(win->last_status_log), "[FILE] Attache : %.180s", picked);
                size_t plen = strlen(win->prompt_text);
                if (plen + 2 < sizeof(win->prompt_text)) {
                    snprintf(win->prompt_text + plen, sizeof(win->prompt_text) - plen, " %.*s",
                             (int)(sizeof(win->prompt_text) - plen - 2), picked);
                }
            }
            return;
        }
        if (in_rect(mx, my, right_x + 126.0f, btn_y, 108.0f, 28.0f)) {
            submit_ai_prompt_real(win);
            return;
        }
        if (in_rect(mx, my, right_x + 242.0f, btn_y, 86.0f, 28.0f)) {
            pthread_mutex_lock(&win->ai_mutex);
            phx_ai_abort_pid(win->ai_active_pid);
            win->ai_busy = 0;
            win->fim_busy = 0;
            pthread_mutex_unlock(&win->ai_mutex);
            strcpy(win->last_status_log, "[AI.interrupt] Processus d'inference arrete.");
            return;
        }
        return;
    }

    // 5. Éditeur central : barre de défilement + gouttière (Breakpoints DAP + Code Folding) + curseur colonne
    if (mx >= left_w && mx < right_x && my >= content_y && my < content_y + editor_h) {
        if (handle_scrollbar_press(mx, my, &sb_ed, 3, &win->scroll_y,
                                   &win->drag_scrollbar, 2, &win->drag_thumb_offset)) {
            return;
        }
        win->focus = FOCUS_EDITOR;
        int vis_map[MAX_LINES];
        int total_vis = build_visible_line_map(win, vis_map, MAX_LINES);
        int vis_row = win->scroll_y + (int)((my - (content_y + 10.0f)) / 20.0);
        if (vis_row >= 0 && vis_row < total_vis) {
            int ln = vis_map[vis_row];
            float gutter_w = 64.0f;
            const char* cur_file = (win->file_count > 0) ? win->files[win->selected_file] : "untitled.phx";
            if (mx < left_w + 22.0f) {
                int added = ide_dap_toggle_breakpoint(&win->ide.dap, cur_file, ln + 1);
                snprintf(win->last_status_log, sizeof(win->last_status_log),
                         "[DAP] Breakpoint %s : %s:%d", added ? "ajoute" : "retire", cur_file, ln + 1);
                return;
            }
            if (mx >= left_w + 48.0f && mx < left_w + gutter_w && line_can_fold(win->lines[ln])) {
                win->folded_lines[ln] = win->folded_lines[ln] ? 0 : 1;
                snprintf(win->last_status_log, sizeof(win->last_status_log),
                         "[FOLD] Bloc ligne %d %s", ln + 1, win->folded_lines[ln] ? "plie" : "deplie");
                return;
            }
            win->cursor_line = ln;
            // Calculer la colonne cliquée
            const char* line = win->lines[ln] ? win->lines[ln] : "";
            float rel_x = (float)mx - (left_w + gutter_w + 10.0f);
            int col = 0;
            if (rel_x > 0.0f) {
                float cw = measure_text_w(1, 14.5f, "M");
                if (cw > 1.0f) col = (int)(rel_x / cw + 0.5f);
            }
            int llen = (int)strlen(line);
            if (col < 0) col = 0;
            if (col > llen) col = llen;
            win->cursor_col = col;
        }
        return;
    }

    // 6. Panneau bas : TERMINAL / DAP / SEARCH / GIT
    if (win->show_terminal) {
        float term_y = content_y + editor_h;
        if (in_rect(mx, my, left_w + 8.0f, term_y + 4.0f, 88.0f, 24.0f)) {
            win->bottom_tab = 0;
            return;
        }
        if (in_rect(mx, my, left_w + 100.0f, term_y + 4.0f, 96.0f, 24.0f)) {
            win->bottom_tab = 1;
            return;
        }
        if (in_rect(mx, my, left_w + 200.0f, term_y + 4.0f, 78.0f, 24.0f)) {
            win->bottom_tab = 2;
            win->focus = FOCUS_SEARCH_WS;
            return;
        }
        if (in_rect(mx, my, left_w + 282.0f, term_y + 4.0f, 60.0f, 24.0f)) {
            win->bottom_tab = 3;
            ide_git_refresh(&win->ide);
            return;
        }

        const char* cur_file = (win->file_count > 0) ? win->files[win->selected_file] : "main.phx";
        if (win->bottom_tab == 0) {
            if (in_rect(mx, my, left_w + 354.0f, term_y + 4.0f, 108.0f, 24.0f)) {
                run_build_task(win);
                return;
            }
            // Champ commande shell interactif ($ ...)
            if (in_rect(mx, my, left_w + 10.0f, term_y + term_h - 30.0f, center_w - 20.0f, 24.0f)) {
                win->focus = FOCUS_TERM_CMD;
                return;
            }
        } else if (win->bottom_tab == 1) {
            float bx = left_w + 352.0f;
            if (in_rect(mx, my, bx, term_y + 4.0f, 60.0f, 24.0f)) {
                ide_dap_launch(&win->ide, cur_file, win->lines, win->line_count);
                snprintf(win->last_status_log, sizeof(win->last_status_log), "%s", win->ide.dap.last_event);
                return;
            }
            if (in_rect(mx, my, bx + 64.0f, term_y + 4.0f, 48.0f, 24.0f)) {
                ide_dap_step(&win->ide, win->lines, win->line_count, 0);
                snprintf(win->last_status_log, sizeof(win->last_status_log), "%s", win->ide.dap.last_event);
                return;
            }
            if (in_rect(mx, my, bx + 116.0f, term_y + 4.0f, 54.0f, 24.0f)) {
                ide_dap_step(&win->ide, win->lines, win->line_count, 1);
                snprintf(win->last_status_log, sizeof(win->last_status_log), "%s", win->ide.dap.last_event);
                return;
            }
            if (in_rect(mx, my, bx + 174.0f, term_y + 4.0f, 48.0f, 24.0f)) {
                ide_dap_continue(&win->ide, win->lines, win->line_count);
                snprintf(win->last_status_log, sizeof(win->last_status_log), "%s", win->ide.dap.last_event);
                return;
            }
            if (in_rect(mx, my, bx + 226.0f, term_y + 4.0f, 46.0f, 24.0f)) {
                ide_dap_stop(&win->ide.dap);
                snprintf(win->last_status_log, sizeof(win->last_status_log), "%s", win->ide.dap.last_event);
                return;
            }
            if (in_rect(mx, my, bx + 276.0f, term_y + 4.0f, 70.0f, 24.0f)) {
                run_autofix_on_current_file(win);
                return;
            }
        } else if (win->bottom_tab == 2) {
            if (in_rect(mx, my, left_w + 354.0f, term_y + 4.0f, 82.0f, 24.0f)) {
                int upd = ide_index_workspace_incremental(&win->ide, ".");
                snprintf(win->last_status_log, sizeof(win->last_status_log),
                         "[INDEX] %d fichiers, %d symboles (%d MAJ)", win->ide.file_count, win->ide.symbol_count, upd);
                return;
            }
            // Champ saisie recherche + bouton Go
            if (in_rect(mx, my, left_w + 10.0f, term_y + 34.0f, center_w - 84.0f, 24.0f)) {
                win->focus = FOCUS_SEARCH_WS;
                return;
            }
            if (in_rect(mx, my, left_w + center_w - 68.0f, term_y + 34.0f, 56.0f, 24.0f)) {
                int hits = ide_search_workspace(&win->ide, win->ws_search_input);
                snprintf(win->last_status_log, sizeof(win->last_status_log),
                         "[SEARCH] '%s' : %d resultat(s)", win->ws_search_input, hits);
                return;
            }
            // Clic sur un résultat file:line -> sauter dans l'éditeur
            if (my >= term_y + 64.0f && my < term_y + term_h - 4.0f) {
                int ridx = (int)((my - (term_y + 64.0f)) / 22.0);
                if (ridx >= 0 && ridx < win->ide.search_hit_count && ridx < 5) {
                    open_file_and_jump(win, win->ide.search_hits[ridx].file, win->ide.search_hits[ridx].line);
                    snprintf(win->last_status_log, sizeof(win->last_status_log),
                             "[SEARCH] Saut -> %s:%d", win->ide.search_hits[ridx].file, win->ide.search_hits[ridx].line);
                    return;
                }
            }
        } else if (win->bottom_tab == 3) {
            float gx = left_w + 354.0f;
            if (in_rect(mx, my, gx, term_y + 4.0f, 66.0f, 24.0f)) {
                ide_git_refresh(&win->ide);
                snprintf(win->last_status_log, sizeof(win->last_status_log), "[GIT] %s", win->ide.git.summary);
                return;
            }
            if (in_rect(mx, my, gx + 70.0f, term_y + 4.0f, 76.0f, 24.0f)) {
                ide_git_stage_file(&win->ide, cur_file, win->last_status_log, sizeof(win->last_status_log));
                return;
            }
            if (in_rect(mx, my, gx + 150.0f, term_y + 4.0f, 84.0f, 24.0f)) {
                win->git_show_diff = !win->git_show_diff;
                return;
            }
        }
    }
}

static void draw_ide_frame(PhxNativeWindow* win) {
    // Récupérer toute réponse asynchrone du thread IA réel + statuts Recherche / Téléchargement
    int need_model_refresh = 0;
    char saved_model_copy[128] = "";
    pthread_mutex_lock(&win->ai_mutex);
    if (win->search_status_dirty) {
        strncpy(win->last_status_log, win->search_status, sizeof(win->last_status_log) - 1);
        win->last_status_log[sizeof(win->last_status_log) - 1] = '\0';
        win->search_status_dirty = 0;
    }
    if (win->dl_status_dirty) {
        strncpy(win->last_status_log, win->dl_status, sizeof(win->last_status_log) - 1);
        win->last_status_log[sizeof(win->last_status_log) - 1] = '\0';
        win->dl_status_dirty = 0;
    }
    if (win->dl_done_refresh) {
        need_model_refresh = 1;
        snprintf(saved_model_copy, sizeof(saved_model_copy), "%s", win->dl_saved_name);
        win->dl_done_refresh = 0;
    }
    if (win->load_done) {
        strncpy(win->last_status_log, win->load_status, sizeof(win->last_status_log) - 1);
        win->last_status_log[sizeof(win->last_status_log) - 1] = '\0';
        if (win->load_ok) {
            strncpy(win->active_model, win->load_target_model, sizeof(win->active_model) - 1);
            win->active_model[sizeof(win->active_model) - 1] = '\0';
        }
        win->load_done = 0;
    }
    if (win->ai_has_reply) {
        char reply_copy[MAX_CHAT_TEXT];
        snprintf(reply_copy, sizeof(reply_copy), "%s", win->ai_pending_reply);
        win->ai_has_reply = 0;
        pthread_mutex_unlock(&win->ai_mutex);
        push_chat_msg(win, 0, reply_copy);
        // Orchestration d'outils agentiques déterministes (MCP-like : [TOOL:...])
        char tool_out[768] = "";
        if (ide_try_execute_agent_tool(&win->ide, reply_copy, tool_out, sizeof(tool_out))) {
            push_chat_msg(win, 0, tool_out);
            snprintf(win->last_status_log, sizeof(win->last_status_log), "[AGENT TOOL] Outil IDE execute avec succes.");
        }
    } else if (win->fim_has_result) {
        char fim_copy[512];
        snprintf(fim_copy, sizeof(fim_copy), "%s", win->fim_pending);
        win->fim_has_result = 0;
        pthread_mutex_unlock(&win->ai_mutex);
        insert_text_at_cursor(win, fim_copy);
        snprintf(win->last_status_log, sizeof(win->last_status_log),
                 "[FIM] Completion inseree au curseur (%zu octets) — Ctrl+Z pour annuler", strlen(fim_copy));
    } else {
        pthread_mutex_unlock(&win->ai_mutex);
    }
    if (need_model_refresh) {
        refresh_real_models(win);
        if (saved_model_copy[0] != '\0') {
            for (int i = 0; i < win->model_count; i++) {
                if (strcmp(win->models[i], saved_model_copy) == 0) {
                    win->selected_model = i;
                    break;
                }
            }
        }
    }

    // Rafraîchir la télémétrie matérielle réelle toutes les 3 secondes + Auto Save (toutes les 2s)
    time_t now = time(NULL);
    if (now - win->last_hw_poll >= 3) {
        phx_query_hw_stats(&win->hw);
        win->last_hw_poll = now;
    }
    if (win->auto_save && win->editor_dirty && win->file_count > 0 && (now - win->last_autosave_ts) >= 2) {
        save_current_file(win);
        win->last_autosave_ts = now;
    }

    int fb_w = 0, fb_h = 0;
    glfwGetFramebufferSize(win->handle, &fb_w, &fb_h);
    if (fb_w <= 0 || fb_h <= 0) return;

    int win_w = 0, win_h = 0;
    glfwGetWindowSize(win->handle, &win_w, &win_h);
    if (win_w <= 0 || win_h <= 0) { win_w = fb_w; win_h = fb_h; }

    glViewport(0, 0, fb_w, fb_h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, (double)win_w, (double)win_h, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    float bg_r = win->theme_antigravity ? 0.06f : 0.08f;
    float bg_g = win->theme_antigravity ? 0.07f : 0.08f;
    float bg_b = win->theme_antigravity ? 0.11f : 0.10f;
    float acc_r = win->theme_antigravity ? 0.96f : 0.92f;
    float acc_g = win->theme_antigravity ? 0.44f : 0.35f;
    float acc_b = win->theme_antigravity ? 0.16f : 0.14f;

    glClearColor(bg_r, bg_g, bg_b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    float menu_h = 30.0f;
    float top_h = 38.0f;
    float left_w = 310.0f;
    float right_w = 340.0f;
    float status_h = 26.0f;
    float term_h = win->show_terminal ? 190.0f : 0.0f;
    float content_y = menu_h + top_h;
    float center_w = (float)win_w - left_w - right_w;
    if (center_w < 260.0f) center_w = 260.0f;
    float editor_h = (float)win_h - content_y - status_h - term_h;
    if (editor_h < 120.0f) editor_h = 120.0f;
    float right_x = left_w + center_w;

    // 1. Barre de menus + télémétrie matérielle RÉELLE
    draw_rect(0, 0, (float)win_w, menu_h, 0.09f, 0.10f, 0.15f, 1.0f);
    draw_rect(0, menu_h - 1, (float)win_w, 1, 0.19f, 0.22f, 0.31f, 1.0f);
    for (int i = 0; i < 4; i++) {
        float mx0 = 12.0f + (float)i * 110.0f;
        if (win->active_menu == i) {
            draw_rect(mx0 - 4, 2, 104, menu_h - 4, 0.18f, 0.21f, 0.30f, 1.0f);
        }
        draw_text_ex(win, 0, mx0 + 4, 7.0f, 14.0f, 96.0f, 0.88f, 0.91f, 0.97f, MENU_TITLES[i]);
    }

    char hw_badge[256];
    if (win->hw.nvidia_available) {
        snprintf(hw_badge, sizeof(hw_badge), "%s  |  %d°C  |  VRAM %d/%d MB  |  RAM %d/%d GB",
                 win->hw.gpu_name, win->hw.gpu_temp_c,
                 win->hw.vram_used_mb, win->hw.vram_total_mb,
                 win->hw.ram_used_mb / 1024, win->hw.ram_total_mb / 1024);
    } else {
        snprintf(hw_badge, sizeof(hw_badge), "PROD  |  Temp %d°C  |  RAM %d/%d MB",
                 win->hw.gpu_temp_c, win->hw.ram_used_mb, win->hw.ram_total_mb);
    }
    float badge_w = measure_text_w(0, 13.0f, hw_badge);
    float badge_x = (float)win_w - badge_w - 16.0f;
    if (badge_x > 460.0f) {
        float tr = (win->hw.gpu_temp_c > 85) ? 0.98f : 0.42f;
        float tg = (win->hw.gpu_temp_c > 85) ? 0.32f : 0.86f;
        float tb = (win->hw.gpu_temp_c > 85) ? 0.32f : 0.66f;
        draw_text_ex(win, 0, badge_x, 8.0f, 13.0f, 0.0f, tr, tg, tb, hw_badge);
    }

    // 2. En-tête + multi-onglets ouverts + bouton Palette (Ctrl+P)
    draw_rect(0, menu_h, (float)win_w, top_h, 0.11f, 0.13f, 0.18f, 1.0f);
    draw_rect(0, content_y - 1, (float)win_w, 1, 0.21f, 0.24f, 0.33f, 1.0f);
    draw_rect(12, menu_h + 7, 24, 24, acc_r, acc_g, acc_b, 1.0f);
    draw_text_centered(win, 0, 12, menu_h + 7, 24, 24, 17.5f, 1.0f, 1.0f, 1.0f, "P");
    draw_text_ex(win, 0, 44, menu_h + 10.0f, 15.5f, left_w - 52.0f, 0.96f, 0.97f, 1.0f, win->title);

    const char* cur_file = (win->file_count > 0) ? win->files[win->selected_file] : "untitled.phx";
    float tx = left_w + 6.0f;
    float tab_w = 136.0f;
    for (int t = 0; t < win->open_tab_count; t++) {
        if (tx + tab_w > right_x - 100.0f) break;
        int fidx = win->open_tabs[t];
        if (fidx < 0 || fidx >= win->file_count) continue;
        int is_cur = (fidx == win->selected_file);
        char tab_label[160];
        snprintf(tab_label, sizeof(tab_label), "%.150s%s", path_basename(win->files[fidx]), (is_cur && win->editor_dirty) ? " *" : "");
        if (is_cur) {
            draw_rect(tx, menu_h + 4, tab_w, top_h - 4, bg_r, bg_g, bg_b, 1.0f);
            draw_rect(tx, menu_h + 4, tab_w, 3, acc_r, acc_g, acc_b, 1.0f);
            draw_text_ex(win, 0, tx + 10, menu_h + 12.0f, 13.5f, tab_w - 18.0f, 0.96f, 0.97f, 1.0f, tab_label);
        } else {
            draw_rect(tx, menu_h + 6, tab_w, top_h - 6, 0.08f, 0.10f, 0.15f, 1.0f);
            draw_rect_border(tx, menu_h + 6, tab_w, top_h - 6, 0.16f, 0.19f, 0.27f, 1.0f);
            draw_text_ex(win, 0, tx + 10, menu_h + 13.0f, 13.0f, tab_w - 18.0f, 0.68f, 0.73f, 0.82f, tab_label);
        }
        tx += tab_w + 4.0f;
    }
    draw_rect(right_x - 94.0f, menu_h + 7.0f, 86.0f, 24.0f, 0.15f, 0.18f, 0.26f, 1.0f);
    draw_rect_border(right_x - 94.0f, menu_h + 7.0f, 86.0f, 24.0f, 0.26f, 0.31f, 0.44f, 1.0f);
    draw_text_centered(win, 0, right_x - 94.0f, menu_h + 7.0f, 86.0f, 24.0f, 12.0f, 0.88f, 0.92f, 0.99f, "Ctrl+P");

    char ai_hdr[160];
    if (win->ai_busy) {
        strcpy(ai_hdr, "AI Agent — Génération...");
    } else if (win->active_model[0] != '\0') {
        snprintf(ai_hdr, sizeof(ai_hdr), "AI  |  %.28s", win->active_model);
    } else {
        strcpy(ai_hdr, "AI Agent (Production)");
    }
    draw_text_ex(win, 0, right_x + 14, menu_h + 11.0f, 14.5f, right_w - 24.0f, acc_r, acc_g, acc_b, ai_hdr);

    // 3. COLONNE 1 : LeftSidebar
    float side_h = (float)win_h - content_y - status_h;
    draw_rect(0, content_y, left_w, side_h, 0.08f, 0.10f, 0.14f, 1.0f);
    draw_rect(left_w - 1, content_y, 1, side_h, 0.20f, 0.23f, 0.31f, 1.0f);

    LeftSidebarLayout L;
    PhxScrollbar sb_exp, sb_ed, sb_ai;
    get_panel_scrollbars(win, win_w, win_h, &L, &sb_exp, &sb_ed, &sb_ai);

    // 3a. EXPLORER : En-tête workspace (chevron + nom) + 4 boutons icônes + arborescence + scrollbar
    draw_rect(0, L.sec1_y, left_w - 1, 22.0f, 0.10f, 0.12f, 0.17f, 1.0f);
    draw_rect(0, L.sec1_y + 21.0f, left_w - 1, 1.0f, 0.17f, 0.20f, 0.28f, 1.0f);
    // Chevron v / >
    if (win->explorer_collapsed) {
        draw_line_seg(10.0f, L.sec1_y + 7.0f, 15.0f, L.sec1_y + 11.0f, 0.78f, 0.82f, 0.90f, 1.0f);
        draw_line_seg(15.0f, L.sec1_y + 11.0f, 10.0f, L.sec1_y + 15.0f, 0.78f, 0.82f, 0.90f, 1.0f);
    } else {
        draw_line_seg(8.0f, L.sec1_y + 8.5f, 12.5f, L.sec1_y + 13.5f, 0.78f, 0.82f, 0.90f, 1.0f);
        draw_line_seg(12.5f, L.sec1_y + 13.5f, 17.0f, L.sec1_y + 8.5f, 0.78f, 0.82f, 0.90f, 1.0f);
    }
    const char* ws_lbl = win->workspace_name[0] ? win->workspace_name : "phoenix-code-ide";
    draw_text_ex(win, 0, 24.0f, L.sec1_y + 4.5f, 12.5f, left_w - 136.0f, 0.88f, 0.91f, 0.97f, ws_lbl);

    // 4 boutons d'action Explorer : New File | New Folder | Refresh | Collapse Folders
    float ebtn_x[4] = { left_w - 106.0f, left_w - 81.0f, left_w - 56.0f, left_w - 31.0f };
    float ebtn_y = L.sec1_y + 2.0f;
    for (int b = 0; b < 4; b++) {
        int hov = in_rect(win->mouse_x, win->mouse_y, ebtn_x[b], ebtn_y, 22.0f, 18.0f);
        if (hov) {
            draw_rect(ebtn_x[b], ebtn_y, 22.0f, 18.0f, 0.21f, 0.25f, 0.36f, 1.0f);
        }
        float ir = hov ? 1.0f : 0.76f;
        float ig = hov ? 1.0f : 0.80f;
        float ib = hov ? 1.0f : 0.88f;
        if (b == 0) draw_icon_new_file(ebtn_x[b], ebtn_y, ir, ig, ib);
        else if (b == 1) draw_icon_new_folder(ebtn_x[b], ebtn_y, ir, ig, ib);
        else if (b == 2) draw_icon_refresh(ebtn_x[b], ebtn_y, ir, ig, ib);
        else draw_icon_collapse_all(ebtn_x[b], ebtn_y, ir, ig, ib);
    }

    if (!win->explorer_collapsed) {
        for (int row = 0; row < L.max_files_vis && (win->explorer_scroll + row) < win->file_count; row++) {
            int i = win->explorer_scroll + row;
            float fy = L.sec1_y + 24.0f + (float)row * 20.0f;
            if (win->file_is_dir[i]) {
                int is_open = (win->expanded_dir[0] != '\0' && strcmp(win->expanded_dir, win->files[i]) == 0);
                char ddisp[140];
                snprintf(ddisp, sizeof(ddisp), "%s %.120s/", is_open ? "v" : ">", win->files[i]);
                draw_text_ex(win, 0, 12, fy, 13.0f, left_w - 38.0f, 0.94f, 0.80f, 0.48f, ddisp);
            } else {
                int is_child = (strchr(win->files[i], '/') != NULL);
                float tx_f = is_child ? 26.0f : 16.0f;
                if (i == win->selected_file) {
                    draw_rect(6, fy - 2, left_w - 28, 18, 0.17f, 0.21f, 0.31f, 1.0f);
                    draw_rect(6, fy - 2, 3, 18, acc_r, acc_g, acc_b, 1.0f);
                    draw_text_ex(win, 0, tx_f, fy, 13.0f, left_w - tx_f - 24.0f, 1.0f, 0.98f, 0.95f, path_basename(win->files[i]));
                } else {
                    draw_text_ex(win, 0, tx_f, fy, 13.0f, left_w - tx_f - 24.0f, 0.74f, 0.79f, 0.88f, path_basename(win->files[i]));
                }
            }
        }
    }
    draw_scrollbar(&sb_exp, win->drag_scrollbar == 1, acc_r, acc_g, acc_b);

    // 3b. CONVERSATIONS
    draw_rect(0, L.sec2_y, left_w - 1, 1, 0.19f, 0.22f, 0.30f, 1.0f);
    draw_text_ex(win, 0, 12, L.sec2_y + 5.0f, 12.0f, left_w - 24.0f, 0.58f, 0.65f, 0.78f, "CONVERSATIONS (./data)");
    draw_rect(12, L.sec2_y + 24, left_w - 24, 22, acc_r, acc_g, acc_b, 0.92f);
    draw_text_centered(win, 0, 12, L.sec2_y + 24, left_w - 24, 22, 13.0f, 1.0f, 1.0f, 1.0f, "+ New Chat");
    for (int i = 0; i < win->chat_count && i < L.max_chats_vis; i++) {
        float cy = L.sec2_y + 50.0f + (float)i * 20.0f;
        if (i == win->selected_chat) {
            draw_rect(8, cy - 2, left_w - 18, 18, 0.16f, 0.20f, 0.29f, 1.0f);
            draw_text_ex(win, 0, 16, cy, 13.0f, left_w - 30.0f, 1.0f, 0.96f, 0.92f, win->chats[i].title);
        } else {
            draw_text_ex(win, 0, 16, cy, 13.0f, left_w - 30.0f, 0.72f, 0.77f, 0.86f, win->chats[i].title);
        }
    }

    // 3c. MODEL BROWSER : Recherche Ollama & HuggingFace -> Download -> Charger / Supprimer
    draw_rect(0, L.sec3_y, left_w - 1, 1, 0.19f, 0.22f, 0.30f, 1.0f);
    draw_text_ex(win, 0, 12, L.sec3_y + 5.0f, 12.0f, left_w - 24.0f, 0.58f, 0.65f, 0.78f, "MODEL BROWSER (OLLAMA / HF)");

    // Champ saisie recherche / URL
    draw_rect(12, L.input_y, left_w - 24, 22, 0.05f, 0.06f, 0.09f, 1.0f);
    draw_rect_border(12, L.input_y, left_w - 24, 22, 0.22f, 0.26f, 0.36f, 1.0f);
    if (win->focus == FOCUS_MODEL_URL) {
        draw_rect(12, L.input_y, left_w - 24, 2, acc_r, acc_g, acc_b, 1.0f);
    }
    if (win->model_url_input[0] != '\0') {
        char mdisp[210];
        snprintf(mdisp, sizeof(mdisp), "%s%s", win->model_url_input, win->focus == FOCUS_MODEL_URL ? "|" : "");
        draw_text_ex(win, 1, 18, L.input_y + 4.0f, 12.5f, left_w - 36.0f, 0.95f, 0.97f, 1.0f, mdisp);
    } else {
        draw_text_ex(win, 0, 18, L.input_y + 4.0f, 12.5f, left_w - 36.0f, 0.50f, 0.55f, 0.65f, "Rechercher Ollama/HF ou URL...");
    }

    // Snapshot état téléchargement sous mutex
    pthread_mutex_lock(&win->ai_mutex);
    int dl_busy = win->dl_busy;
    int dl_pct = win->dl_percent;
    char dl_st[256];
    snprintf(dl_st, sizeof(dl_st), "%s", win->dl_status);
    pthread_mutex_unlock(&win->ai_mutex);

    // Boutons [Format] [Chercher] [Download / Stop DL]
    draw_rect(12, L.btns_y, 94, 24, 0.14f, 0.17f, 0.24f, 1.0f);
    draw_rect_border(12, L.btns_y, 94, 24, 0.24f, 0.29f, 0.40f, 1.0f);
    char fmt_lbl[32];
    snprintf(fmt_lbl, sizeof(fmt_lbl), "[%s]", MODEL_FORMATS[win->model_format_idx]);
    draw_text_centered(win, 1, 12, L.btns_y, 94, 24, 12.0f, 0.88f, 0.92f, 0.99f, fmt_lbl);

    draw_rect(112, L.btns_y, 92, 24, 0.18f, 0.38f, 0.68f, 1.0f);
    draw_text_centered(win, 0, 112, L.btns_y, 92, 24, 12.5f, 1.0f, 1.0f, 1.0f, "Chercher");

    if (dl_busy) {
        draw_rect(210, L.btns_y, left_w - 222, 24, 0.72f, 0.22f, 0.22f, 1.0f);
        draw_text_centered(win, 0, 210, L.btns_y, left_w - 222, 24, 12.5f, 1.0f, 1.0f, 1.0f, "Stop DL");
    } else {
        draw_rect(210, L.btns_y, left_w - 222, 24, 0.18f, 0.54f, 0.38f, 1.0f);
        draw_text_centered(win, 0, 210, L.btns_y, left_w - 222, 24, 12.5f, 1.0f, 1.0f, 1.0f, "Download");
    }

    // Barre de progression / statut téléchargement en direct
    draw_rect(12, L.prog_y, left_w - 24, 16, 0.05f, 0.06f, 0.09f, 1.0f);
    if (dl_busy || dl_pct > 0) {
        float fill_w = ((left_w - 24.0f) * (float)dl_pct) / 100.0f;
        if (dl_busy && fill_w < 8.0f) fill_w = 8.0f;
        draw_rect(12, L.prog_y, fill_w, 16, 0.18f, 0.58f, 0.38f, 0.90f);
    }
    if (dl_st[0] != '\0') {
        draw_text_ex(win, 0, 16, L.prog_y + 2.0f, 11.5f, left_w - 32.0f,
                     dl_busy ? 1.0f : 0.76f, dl_busy ? 0.96f : 0.88f, dl_busy ? 0.78f : 0.94f, dl_st);
    } else {
        draw_text_ex(win, 0, 16, L.prog_y + 2.0f, 11.5f, left_w - 32.0f, 0.52f, 0.58f, 0.68f,
                     "Prêt : cliquez Chercher ou collez URL");
    }

    // Liste résultats recherche Ollama + HuggingFace
    draw_rect(10, L.res_y - 2, left_w - 22, L.res_h, 0.055f, 0.065f, 0.095f, 1.0f);
    draw_rect_border(10, L.res_y - 2, left_w - 22, L.res_h, 0.16f, 0.19f, 0.27f, 1.0f);
    pthread_mutex_lock(&win->ai_mutex);
    if (win->search_busy) {
        draw_text_ex(win, 0, 16, L.res_y + 6.0f, 12.5f, left_w - 34.0f, 0.95f, 0.80f, 0.40f, "Recherche Ollama & HF...");
    } else if (win->search_result_count == 0) {
        draw_text_ex(win, 0, 16, L.res_y + 6.0f, 12.0f, left_w - 34.0f, 0.52f, 0.58f, 0.68f, "Tapez un nom puis 'Chercher'");
        if (win->search_status[0] != '\0') {
            draw_text_ex(win, 0, 16, L.res_y + 26.0f, 11.5f, left_w - 34.0f, 0.65f, 0.70f, 0.80f, win->search_status);
        }
    } else {
        for (int i = 0; i < win->search_result_count && i < L.max_res_vis; i++) {
            float ry = L.res_y + (float)i * 20.0f;
            if (i == win->selected_search_result) {
                draw_rect(12, ry, left_w - 26, 18, 0.19f, 0.24f, 0.36f, 1.0f);
                draw_rect(12, ry, 3, 18, acc_r, acc_g, acc_b, 1.0f);
            }
            char line_lbl[200];
            snprintf(line_lbl, sizeof(line_lbl), "[%s] %s", win->search_results[i].source, win->search_results[i].id);
            float rcr = (strcmp(win->search_results[i].source, "HF") == 0) ? 0.98f : 0.48f;
            float rcg = (strcmp(win->search_results[i].source, "HF") == 0) ? 0.82f : 0.88f;
            float rcb = (strcmp(win->search_results[i].source, "HF") == 0) ? 0.42f : 0.96f;
            draw_text_ex(win, 1, 18, ry + 2.0f, 12.0f, left_w - 36.0f, rcr, rcg, rcb, line_lbl);
        }
    }
    pthread_mutex_unlock(&win->ai_mutex);

    // Section Modèles Locaux + Boutons [Charger] et [Supprimer]
    char loc_hdr[64];
    snprintf(loc_hdr, sizeof(loc_hdr), "MODÈLES LOCAUX (%d)", win->model_count);
    draw_text_ex(win, 0, 12, L.loc_y + 2.0f, 12.0f, left_w - 92.0f, 0.58f, 0.65f, 0.78f, loc_hdr);
    draw_rect(left_w - 76, L.loc_y, 64, 18, 0.14f, 0.17f, 0.24f, 1.0f);
    draw_rect_border(left_w - 76, L.loc_y, 64, 18, 0.24f, 0.29f, 0.40f, 1.0f);
    draw_text_centered(win, 0, left_w - 76, L.loc_y, 64, 18, 11.5f, 0.86f, 0.91f, 0.98f, "Refresh");

    draw_rect(10, L.list_y - 2, left_w - 22, L.list_h, 0.055f, 0.065f, 0.095f, 1.0f);
    draw_rect_border(10, L.list_y - 2, left_w - 22, L.list_h, 0.16f, 0.19f, 0.27f, 1.0f);
    if (win->model_count == 0) {
        draw_text_ex(win, 0, 16, L.list_y + 6.0f, 12.0f, left_w - 34.0f, 0.52f, 0.56f, 0.66f, "(aucun modèle local)");
    } else {
        for (int i = 0; i < win->model_count && i < L.max_models_vis; i++) {
            float my = L.list_y + (float)i * 20.0f;
            int is_active = (win->active_model[0] != '\0' && strcmp(win->active_model, win->models[i]) == 0);
            if (i == win->selected_model) {
                draw_rect(12, my, left_w - 26, 18, 0.18f, 0.22f, 0.34f, 1.0f);
                draw_rect(12, my, 3, 18, is_active ? 0.32f : acc_r, is_active ? 0.86f : acc_g, is_active ? 0.52f : acc_b, 1.0f);
            }
            char mdisp[160];
            snprintf(mdisp, sizeof(mdisp), "%s%s", is_active ? "• " : "  ", win->models[i]);
            draw_text_ex(win, 1, 16, my + 2.0f, 12.0f, left_w - 36.0f,
                         is_active ? 0.40f : 0.80f,
                         is_active ? 0.92f : 0.85f,
                         is_active ? 0.58f : 0.93f, mdisp);
        }
    }

    // Boutons bien visibles : [Charger] et [Supprimer]
    float half_w = (left_w - 30.0f) * 0.5f;
    if (win->load_busy) {
        draw_rect(12, L.act_y, half_w, 26, 0.72f, 0.52f, 0.16f, 1.0f);
        draw_text_centered(win, 0, 12, L.act_y, half_w, 26, 12.5f, 1.0f, 1.0f, 1.0f, "Chargement...");
    } else {
        draw_rect(12, L.act_y, half_w, 26, 0.16f, 0.48f, 0.72f, 1.0f);
        draw_text_centered(win, 0, 12, L.act_y, half_w, 26, 13.0f, 1.0f, 1.0f, 1.0f, "Charger");
    }

    draw_rect(18 + half_w, L.act_y, half_w, 26, 0.68f, 0.20f, 0.22f, 1.0f);
    draw_text_centered(win, 0, 18 + half_w, L.act_y, half_w, 26, 13.0f, 1.0f, 1.0f, 1.0f, "Supprimer");

    if (win->active_model[0] != '\0' && L.act_y + 30.0f < (float)win_h - status_h) {
        char act_lbl[160];
        snprintf(act_lbl, sizeof(act_lbl), "Actif : %s", win->active_model);
        draw_text_ex(win, 0, 12, L.act_y + 29.0f, 12.0f, left_w - 24.0f, 0.40f, 0.90f, 0.56f, act_lbl);
    }

    // 4. COLONNE 2 : Éditeur central (Gouttière Breakpoints DAP + Folding + Coloration syntaxique + Curseur colonne)
    float gutter_w = 64.0f;
    draw_rect(left_w, content_y, gutter_w, editor_h, 0.05f, 0.06f, 0.09f, 1.0f);
    draw_rect(left_w + gutter_w - 1, content_y, 1, editor_h, 0.14f, 0.17f, 0.24f, 1.0f);
    float line_h = 20.0f;
    int max_vis = (int)((editor_h - 14.0f) / line_h);
    int vis_map[MAX_LINES];
    int total_vis = build_visible_line_map(win, vis_map, MAX_LINES);
    int cursor_screen_row = -1;

    for (int i = 0; i < max_vis && (win->scroll_y + i) < total_vis; i++) {
        int ln = vis_map[win->scroll_y + i];
        float ly = content_y + 10.0f + (float)i * line_h;
        int is_dap_line = (win->ide.dap.running && win->ide.dap.current_line == (ln + 1) &&
                           strcmp(win->ide.dap.current_file, cur_file) == 0);
        if (is_dap_line) {
            draw_rect(left_w + gutter_w, ly - 2, center_w - gutter_w - 18.0f, line_h, 0.28f, 0.24f, 0.08f, 0.90f);
        } else if (win->focus == FOCUS_EDITOR && ln == win->cursor_line) {
            draw_rect(left_w + gutter_w, ly - 2, center_w - gutter_w - 18.0f, line_h, 0.12f, 0.14f, 0.21f, 1.0f);
        }
        if (ln == win->cursor_line) cursor_screen_row = i;

        // Breakpoint DAP (point rouge) + flèche d'exécution DAP (>)
        if (ide_dap_has_breakpoint(&win->ide.dap, cur_file, ln + 1)) {
            draw_rect(left_w + 6.0f, ly + 4.0f, 9.0f, 9.0f, 0.92f, 0.24f, 0.28f, 1.0f);
        }
        if (is_dap_line) {
            draw_text_ex(win, 1, left_w + 5.0f, ly, 13.0f, 14.0f, 0.98f, 0.84f, 0.22f, ">");
        }

        char lnum[16];
        snprintf(lnum, sizeof(lnum), "%3d", ln + 1);
        draw_text_ex(win, 1, left_w + 18.0f, ly, 13.0f, 30.0f,
                     ln == win->cursor_line ? 0.84f : 0.42f,
                     ln == win->cursor_line ? 0.88f : 0.48f,
                     ln == win->cursor_line ? 0.96f : 0.60f, lnum);

        // Indicateur de pliage de code (v / >)
        if (line_can_fold(win->lines[ln])) {
            draw_text_ex(win, 1, left_w + 50.0f, ly, 12.5f, 14.0f,
                         win->folded_lines[ln] ? acc_r : 0.50f,
                         win->folded_lines[ln] ? acc_g : 0.56f,
                         win->folded_lines[ln] ? acc_b : 0.68f,
                         win->folded_lines[ln] ? ">" : "v");
        }

        const char* line = win->lines[ln] ? win->lines[ln] : "";
        float code_x = left_w + gutter_w + 10.0f;
        float code_max_w = center_w - gutter_w - 34.0f;
        draw_code_line_highlighted(win, code_x, ly, 14.5f, code_max_w, line);

        // Badge "... (N lignes)" sur bloc plié
        if (win->folded_lines[ln] && line_can_fold(line)) {
            int end_l = find_fold_end(win, ln);
            if (end_l > ln) {
                float lw = measure_text_w(1, 14.5f, line);
                char flbl[48];
                snprintf(flbl, sizeof(flbl), " ... [%d L] }", end_l - ln);
                draw_text_ex(win, 1, code_x + lw + 6.0f, ly, 12.5f, code_max_w - lw - 8.0f,
                             acc_r, acc_g, acc_b, flbl);
            }
        }

        // Curseur vertical colonne (caret)
        if (win->focus == FOCUS_EDITOR && ln == win->cursor_line) {
            int llen = (int)strlen(line);
            int ccol = win->cursor_col <= llen ? win->cursor_col : llen;
            char prefix[MAX_LINE_LEN];
            if (ccol >= (int)sizeof(prefix)) ccol = (int)sizeof(prefix) - 1;
            memcpy(prefix, line, (size_t)ccol);
            prefix[ccol] = '\0';
            float cx = code_x + measure_text_w(1, 14.5f, prefix);
            if (cx < left_w + center_w - 22.0f) {
                draw_rect(cx, ly - 1.0f, 2.0f, 17.0f, acc_r, acc_g, acc_b, 0.95f);
            }
        }
    }
    // Barre de défilement + boutons ▲/▼ de l'Éditeur
    draw_scrollbar(&sb_ed, win->drag_scrollbar == 2, acc_r, acc_g, acc_b);

    // Panneau bas : 4 onglets (TERMINAL / DAP / SEARCH / GIT)
    if (win->show_terminal) {
        float term_y = content_y + editor_h;
        draw_rect(left_w, term_y, center_w, term_h, 0.045f, 0.055f, 0.085f, 1.0f);
        draw_rect(left_w, term_y, center_w, 1, 0.22f, 0.25f, 0.34f, 1.0f);

        static const char* BTABS[4] = { "TERMINAL", "DAP/DEBUG", "SEARCH", "GIT" };
        float bx_pos[4] = { 8.0f, 100.0f, 200.0f, 282.0f };
        float bx_w[4]   = { 88.0f, 96.0f, 78.0f, 60.0f };
        for (int b = 0; b < 4; b++) {
            int act = (win->bottom_tab == b);
            draw_rect(left_w + bx_pos[b], term_y + 4, bx_w[b], 24,
                      act ? 0.16f : 0.08f, act ? 0.19f : 0.10f, act ? 0.27f : 0.14f, 1.0f);
            if (act) {
                draw_rect(left_w + bx_pos[b], term_y + 4, bx_w[b], 2, acc_r, acc_g, acc_b, 1.0f);
            }
            draw_text_centered(win, 0, left_w + bx_pos[b], term_y + 4, bx_w[b], 24, 12.0f,
                               act ? acc_r : 0.65f, act ? acc_g : 0.70f, act ? acc_b : 0.78f, BTABS[b]);
        }

        if (win->bottom_tab == 0) {
            // Bouton Build (Ctrl+B)
            draw_rect(left_w + 354, term_y + 4, 108, 24, 0.18f, 0.44f, 0.72f, 1.0f);
            draw_text_centered(win, 0, left_w + 354, term_y + 4, 108, 24, 12.0f, 1.0f, 1.0f, 1.0f, "Build (Ctrl+B)");

            char hw_line[320];
            snprintf(hw_line, sizeof(hw_line), "[HW] %.64s (%d°C) | RAM %d/%d MB | %.80s | Idx: %df/%ds",
                     win->hw.gpu_name, win->hw.gpu_temp_c, win->hw.ram_used_mb, win->hw.ram_total_mb,
                     win->gl_renderer[0] ? win->gl_renderer : "OpenGL",
                     win->ide.file_count, win->ide.symbol_count);
            draw_text_ex(win, 1, left_w + 12, term_y + 34.0f, 12.0f, center_w - 24.0f, 0.52f, 0.84f, 0.66f, hw_line);
            draw_text_ex(win, 1, left_w + 12, term_y + 52.0f, 12.0f, center_w - 24.0f, 0.94f, 0.84f, 0.56f, win->last_status_log);

            int tstart = win->ide.term_line_count > 5 ? win->ide.term_line_count - 5 : 0;
            for (int i = tstart; i < win->ide.term_line_count; i++) {
                float ty = term_y + 72.0f + (float)(i - tstart) * 17.0f;
                draw_text_ex(win, 1, left_w + 12, ty, 12.0f, center_w - 24.0f,
                             win->ide.term_lines[i][0] == '$' ? 0.56f : 0.82f,
                             win->ide.term_lines[i][0] == '$' ? 0.84f : 0.86f,
                             win->ide.term_lines[i][0] == '$' ? 1.00f : 0.92f,
                             win->ide.term_lines[i]);
            }

            // Champ saisie shell interactif ($ commande)
            float in_y = term_y + term_h - 30.0f;
            draw_rect(left_w + 10, in_y, center_w - 20, 24, 0.03f, 0.04f, 0.065f, 1.0f);
            draw_rect_border(left_w + 10, in_y, center_w - 20, 24,
                             win->focus == FOCUS_TERM_CMD ? acc_r : 0.20f,
                             win->focus == FOCUS_TERM_CMD ? acc_g : 0.24f,
                             win->focus == FOCUS_TERM_CMD ? acc_b : 0.34f, 1.0f);
            char tprompt[220];
            if (win->term_cmd_input[0] != '\0') {
                snprintf(tprompt, sizeof(tprompt), "$ %s%s", win->term_cmd_input, win->focus == FOCUS_TERM_CMD ? "|" : "");
                draw_text_ex(win, 1, left_w + 16, in_y + 5.0f, 12.5f, center_w - 34.0f, 0.95f, 0.97f, 1.0f, tprompt);
            } else {
                draw_text_ex(win, 1, left_w + 16, in_y + 5.0f, 12.0f, center_w - 34.0f, 0.48f, 0.54f, 0.65f,
                             "$ Tapez une commande shell (ls, git status, phxc --check ...) + Entrée");
            }
        } else if (win->bottom_tab == 1) {
            // Boutons contrôle DAP + Auto-Fix
            float bx = left_w + 352.0f;
            draw_rect(bx, term_y + 4, 60, 24, 0.18f, 0.56f, 0.36f, 1.0f);
            draw_text_centered(win, 0, bx, term_y + 4, 60, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Launch");
            draw_rect(bx + 64, term_y + 4, 48, 24, 0.18f, 0.38f, 0.68f, 1.0f);
            draw_text_centered(win, 0, bx + 64, term_y + 4, 48, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Next");
            draw_rect(bx + 116, term_y + 4, 54, 24, 0.22f, 0.36f, 0.62f, 1.0f);
            draw_text_centered(win, 0, bx + 116, term_y + 4, 54, 24, 11.5f, 1.0f, 1.0f, 1.0f, "StepIn");
            draw_rect(bx + 174, term_y + 4, 48, 24, 0.22f, 0.48f, 0.54f, 1.0f);
            draw_text_centered(win, 0, bx + 174, term_y + 4, 48, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Cont");
            draw_rect(bx + 226, term_y + 4, 46, 24, 0.64f, 0.20f, 0.22f, 1.0f);
            draw_text_centered(win, 0, bx + 226, term_y + 4, 46, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Stop");
            if (bx + 346.0f < right_x) {
                draw_rect(bx + 276, term_y + 4, 70, 24, 0.58f, 0.40f, 0.16f, 1.0f);
                draw_text_centered(win, 0, bx + 276, term_y + 4, 70, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Auto-Fix");
            }

            // Ligne d'état DAP + capacités
            char dap_hdr[320];
            snprintf(dap_hdr, sizeof(dap_hdr), "DAP: %.160s | BP=%d | Caps: condBP=%d hover=%d setVar=%d stepBack=%d",
                     win->ide.dap.last_event, win->ide.dap.bp_count,
                     win->ide.dap.cap_conditional_bp, win->ide.dap.cap_evaluate_hover,
                     win->ide.dap.cap_set_variable, win->ide.dap.cap_step_back);
            draw_text_ex(win, 1, left_w + 12, term_y + 34.0f, 12.0f, center_w - 24.0f, 0.96f, 0.84f, 0.44f, dap_hdr);

            // Colonne gauche : Call Stack + Variables locales DAP
            float half_c = center_w * 0.50f;
            draw_text_ex(win, 0, left_w + 12, term_y + 54.0f, 11.5f, half_c - 18.0f, 0.58f, 0.66f, 0.80f, "CALL STACK & VARIABLES");
            float dy = term_y + 72.0f;
            for (int f = 0; f < win->ide.dap.frame_count && f < 2; f++) {
                char fl[180];
                snprintf(fl, sizeof(fl), "#%d %s() @ %s:%d", f, win->ide.dap.frames[f].func_name,
                         win->ide.dap.frames[f].file, win->ide.dap.frames[f].line);
                draw_text_ex(win, 1, left_w + 12, dy, 12.0f, half_c - 18.0f, 0.52f, 0.84f, 0.98f, fl);
                dy += 18.0f;
            }
            for (int v = 0; v < win->ide.dap.var_count && v < 4 && dy < term_y + term_h - 14.0f; v++) {
                char vl[180];
                snprintf(vl, sizeof(vl), "  %s = %s", win->ide.dap.vars[v].name, win->ide.dap.vars[v].value);
                draw_text_ex(win, 1, left_w + 12, dy, 12.0f, half_c - 18.0f, 0.64f, 0.90f, 0.62f, vl);
                dy += 17.0f;
            }
            if (win->ide.dap.frame_count == 0) {
                draw_text_ex(win, 0, left_w + 12, term_y + 74.0f, 12.0f, half_c - 18.0f, 0.52f, 0.58f, 0.68f,
                             "Cliquez dans la marge gauche pour poser un breakpoint, puis Launch.");
            }

            // Colonne droite : Diagnostics AST en temps réel
            draw_rect(left_w + half_c, term_y + 54.0f, 1.0f, term_h - 60.0f, 0.16f, 0.19f, 0.27f, 1.0f);
            draw_text_ex(win, 0, left_w + half_c + 10.0f, term_y + 54.0f, 11.5f, half_c - 20.0f, 0.58f, 0.66f, 0.80f, "DIAGNOSTICS AST / LSP");
            int start = win->debug_log_count > 5 ? win->debug_log_count - 5 : 0;
            for (int i = start; i < win->debug_log_count; i++) {
                float dly = term_y + 72.0f + (float)(i - start) * 20.0f;
                char entry[256];
                if (win->debug_logs[i].is_fixed) {
                    snprintf(entry, sizeof(entry), "[OK] %s", win->debug_logs[i].message);
                    draw_text_ex(win, 1, left_w + half_c + 10.0f, dly, 12.0f, half_c - 20.0f, 0.36f, 0.88f, 0.52f, entry);
                } else {
                    snprintf(entry, sizeof(entry), "[ERR] %s", win->debug_logs[i].message);
                    draw_text_ex(win, 1, left_w + half_c + 10.0f, dly, 12.0f, half_c - 20.0f, 0.96f, 0.38f, 0.38f, entry);
                }
            }
        } else if (win->bottom_tab == 2) {
            // Bouton Re-index
            draw_rect(left_w + 354, term_y + 4, 82, 24, 0.16f, 0.42f, 0.66f, 1.0f);
            draw_text_centered(win, 0, left_w + 354, term_y + 4, 82, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Re-index");

            // Champ recherche workspace + bouton Go
            draw_rect(left_w + 10, term_y + 34, center_w - 84, 24, 0.03f, 0.04f, 0.065f, 1.0f);
            draw_rect_border(left_w + 10, term_y + 34, center_w - 84, 24,
                             win->focus == FOCUS_SEARCH_WS ? acc_r : 0.22f,
                             win->focus == FOCUS_SEARCH_WS ? acc_g : 0.26f,
                             win->focus == FOCUS_SEARCH_WS ? acc_b : 0.36f, 1.0f);
            if (win->ws_search_input[0] != '\0') {
                char sdisp[144];
                snprintf(sdisp, sizeof(sdisp), "%s%s", win->ws_search_input, win->focus == FOCUS_SEARCH_WS ? "|" : "");
                draw_text_ex(win, 1, left_w + 16, term_y + 39.0f, 12.5f, center_w - 98.0f, 0.96f, 0.97f, 1.0f, sdisp);
            } else {
                draw_text_ex(win, 0, left_w + 16, term_y + 39.0f, 12.0f, center_w - 98.0f, 0.48f, 0.54f, 0.65f,
                             "Rechercher un symbole ou motif dans tout le projet (Entrée)...");
            }
            draw_rect(left_w + center_w - 68, term_y + 34, 56, 24, acc_r, acc_g, acc_b, 1.0f);
            draw_text_centered(win, 0, left_w + center_w - 68, term_y + 34, 56, 24, 12.0f, 1.0f, 1.0f, 1.0f, "Go");

            if (win->ide.search_hit_count == 0) {
                draw_text_ex(win, 0, left_w + 14, term_y + 72.0f, 12.5f, center_w - 28.0f, 0.56f, 0.62f, 0.72f,
                             "Index actif : cliquez sur un résultat pour ouvrir le fichier à la ligne exacte.");
            } else {
                for (int i = 0; i < win->ide.search_hit_count && i < 5; i++) {
                    float hy = term_y + 64.0f + (float)i * 22.0f;
                    draw_rect(left_w + 10, hy, center_w - 20, 20, 0.08f, 0.10f, 0.15f, 0.85f);
                    char hline[256];
                    snprintf(hline, sizeof(hline), "%s:%d   %.120s",
                             win->ide.search_hits[i].file, win->ide.search_hits[i].line, win->ide.search_hits[i].text);
                    draw_text_ex(win, 1, left_w + 16, hy + 3.0f, 12.0f, center_w - 32.0f, 0.56f, 0.86f, 0.98f, hline);
                }
            }
        } else {
            // Onglet GIT VCS
            float gx = left_w + 354.0f;
            draw_rect(gx, term_y + 4, 66, 24, 0.16f, 0.42f, 0.66f, 1.0f);
            draw_text_centered(win, 0, gx, term_y + 4, 66, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Refresh");
            draw_rect(gx + 70, term_y + 4, 76, 24, 0.18f, 0.54f, 0.38f, 1.0f);
            draw_text_centered(win, 0, gx + 70, term_y + 4, 76, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Stage File");
            draw_rect(gx + 150, term_y + 4, 84, 24, 0.22f, 0.25f, 0.36f, 1.0f);
            draw_text_centered(win, 0, gx + 150, term_y + 4, 84, 24, 11.5f, 0.92f, 0.95f, 1.0f,
                               win->git_show_diff ? "Voir Status" : "Voir Diff");

            draw_text_ex(win, 1, left_w + 12, term_y + 34.0f, 12.5f, center_w - 24.0f, 0.94f, 0.84f, 0.48f, win->ide.git.summary);
            if (!win->git_show_diff) {
                for (int i = 0; i < win->ide.git.status_count && i < 6; i++) {
                    float gy = term_y + 56.0f + (float)i * 20.0f;
                    draw_text_ex(win, 1, left_w + 14, gy, 12.0f, center_w - 28.0f, 0.78f, 0.88f, 0.96f, win->ide.git.status_lines[i]);
                }
            } else {
                for (int i = 0; i < win->ide.git.diff_count && i < 6; i++) {
                    float gy = term_y + 56.0f + (float)i * 20.0f;
                    const char* dl = win->ide.git.diff_lines[i];
                    float dr = 0.80f, dg = 0.84f, db = 0.90f;
                    if (dl[0] == '+') { dr = 0.40f; dg = 0.90f; db = 0.54f; }
                    else if (dl[0] == '-') { dr = 0.96f; dg = 0.40f; db = 0.42f; }
                    else if (strncmp(dl, "@@", 2) == 0) { dr = 0.48f; dg = 0.82f; db = 0.98f; }
                    draw_text_ex(win, 1, left_w + 14, gy, 12.0f, center_w - 28.0f, dr, dg, db, dl);
                }
            }
        }
    }

    // 5. COLONNE 3 : RightSidebar (AI Agent + Barre Contexte RRF/KV-Cache & FIM + Scrollbar ▲/▼)
    draw_rect(right_x, content_y, right_w, side_h, 0.08f, 0.10f, 0.14f, 1.0f);
    draw_rect(right_x, content_y, 1, side_h, 0.20f, 0.23f, 0.31f, 1.0f);

    float chat_y = content_y + 10.0f;
    float prompt_y = (float)win_h - status_h - 92.0f;
    float ctx_bar_y = prompt_y - 28.0f;
    float chat_view_h = ctx_bar_y - chat_y - 6.0f;
    if (chat_view_h < 40.0f) chat_view_h = 40.0f;

    if (win->chat_count > 0) {
        Conversation* c = &win->chats[win->selected_chat];
        float chat_px = 13.0f;
        float bubble_w = right_w - 46.0f;
        float chat_max_w = right_w - 66.0f;
        float chat_lh = 17.0f;

        int msg_lines[MAX_CHAT_MSGS];
        float msg_heights[MAX_CHAT_MSGS];
        compute_chat_metrics(c, chat_px, chat_max_w, chat_lh, msg_lines, msg_heights);

        // Découpage propre de la zone de chat (glScissor en coordonnées framebuffer)
        float sx_scale = (float)fb_w / (float)win_w;
        float sy_scale = (float)fb_h / (float)win_h;
        int sc_x = (int)(right_x * sx_scale);
        int sc_y = (int)(((float)win_h - (chat_y + chat_view_h)) * sy_scale);
        int sc_w = (int)((right_w - 18.0f) * sx_scale);
        int sc_h = (int)(chat_view_h * sy_scale);
        if (sc_w > 0 && sc_h > 0) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(sc_x, sc_y, sc_w, sc_h);
        }

        float cur_y = chat_y - (float)win->ai_chat_scroll;
        for (int i = 0; i < c->msg_count; i++) {
            float bh = msg_heights[i];
            if (cur_y + bh < chat_y) {
                cur_y += bh + 8.0f;
                continue;
            }
            if (cur_y > chat_y + chat_view_h) break;

            float bx = c->msgs[i].is_user ? (right_x + 18.0f) : (right_x + 10.0f);
            float tx_c = c->msgs[i].is_user ? (right_x + 28.0f) : (right_x + 20.0f);
            if (c->msgs[i].is_user) {
                draw_rect(bx, cur_y, bubble_w, bh, 0.16f, 0.21f, 0.32f, 1.0f);
                draw_text_ex(win, 0, tx_c, cur_y + 6.0f, 11.5f, chat_max_w, 0.62f, 0.80f, 1.0f, "VOUS");
            } else {
                draw_rect(bx, cur_y, bubble_w, bh, 0.11f, 0.13f, 0.19f, 1.0f);
                draw_rect(bx, cur_y, 3.0f, bh, acc_r, acc_g, acc_b, 1.0f);
                draw_text_ex(win, 0, tx_c, cur_y + 6.0f, 11.5f, chat_max_w, acc_r, acc_g, acc_b, "AI ENGINE");
            }

            const char* p = c->msgs[i].text;
            for (int ln = 0; ln < msg_lines[i] && *p; ln++) {
                int col = 0;
                int last_sp = -1;
                char probe[128];
                while (p[col] && p[col] != '\n' && col < 120) {
                    if (p[col] == ' ') last_sp = col;
                    probe[col] = p[col];
                    probe[col + 1] = '\0';
                    if (measure_text_w(0, chat_px, probe) > chat_max_w) break;
                    col++;
                }
                int take = col;
                int advance = col;
                if (p[col] == '\n') {
                    advance = col + 1;
                } else if (p[col] != '\0') {
                    if (last_sp > 0) {
                        take = last_sp;
                        advance = last_sp;
                        while (p[advance] == ' ') advance++;
                    } else if (take == 0) {
                        take = 1;
                        advance = 1;
                    }
                }
                char seg[128];
                if (take >= (int)sizeof(seg)) take = (int)sizeof(seg) - 1;
                memcpy(seg, p, (size_t)take);
                seg[take] = '\0';
                draw_text_ex(win, 0, tx_c, cur_y + 23.0f + (float)ln * chat_lh, chat_px, chat_max_w + 4.0f,
                             c->msgs[i].is_user ? 0.96f : 0.88f,
                             c->msgs[i].is_user ? 0.97f : 0.91f,
                             c->msgs[i].is_user ? 1.00f : 0.96f, seg);
                p += advance;
            }
            cur_y += bh + 8.0f;
        }
        glDisable(GL_SCISSOR_TEST);
    }
    // Barre de défilement + boutons ▲/▼ de la partie AI
    draw_scrollbar(&sb_ai, win->drag_scrollbar == 3, acc_r, acc_g, acc_b);

    // Barre Contexte IA (AST+RRF+KV-Cache) + FIM + Engine.Natural (Nat->PHX)
    draw_rect(right_x + 12, ctx_bar_y, 114, 22,
              win->ai_use_context ? 0.11f : 0.10f,
              win->ai_use_context ? 0.22f : 0.12f,
              win->ai_use_context ? 0.17f : 0.17f, 1.0f);
    draw_rect_border(right_x + 12, ctx_bar_y, 114, 22,
                     win->ai_use_context ? 0.30f : 0.22f,
                     win->ai_use_context ? 0.72f : 0.25f,
                     win->ai_use_context ? 0.46f : 0.34f, 1.0f);
    char ctx_lbl[64];
    snprintf(ctx_lbl, sizeof(ctx_lbl), "Ctx:%s (%df)",
             win->ai_use_context ? "ON" : "OFF", win->ide.file_count);
    draw_text_centered(win, 0, right_x + 12, ctx_bar_y, 114, 22, 11.5f,
                       win->ai_use_context ? 0.46f : 0.62f,
                       win->ai_use_context ? 0.94f : 0.66f,
                       win->ai_use_context ? 0.64f : 0.74f, ctx_lbl);

    draw_rect(right_x + 132, ctx_bar_y, 88, 22,
              win->fim_busy ? 0.64f : 0.18f, win->fim_busy ? 0.46f : 0.32f, win->fim_busy ? 0.16f : 0.58f, 1.0f);
    draw_text_centered(win, 0, right_x + 132, ctx_bar_y, 88, 22, 11.5f, 1.0f, 1.0f, 1.0f,
                       win->fim_busy ? "FIM..." : "FIM");

    draw_rect(right_x + 226, ctx_bar_y, right_w - 238, 22, 0.12f, 0.46f, 0.40f, 1.0f);
    draw_rect_border(right_x + 226, ctx_bar_y, right_w - 238, 22, 0.26f, 0.78f, 0.68f, 1.0f);
    draw_text_centered(win, 0, right_x + 226, ctx_bar_y, right_w - 238, 22, 11.5f, 0.96f, 1.0f, 0.98f,
                       "Nat->PHX");

    draw_rect(right_x + 12, prompt_y, right_w - 24, 38, 0.05f, 0.06f, 0.09f, 1.0f);
    draw_rect_border(right_x + 12, prompt_y, right_w - 24, 38, 0.22f, 0.26f, 0.36f, 1.0f);
    if (win->focus == FOCUS_PROMPT) {
        draw_rect(right_x + 12, prompt_y, right_w - 24, 2, acc_r, acc_g, acc_b, 1.0f);
    }
    if (win->prompt_text[0] != '\0') {
        char pdisp[210];
        snprintf(pdisp, sizeof(pdisp), "%s%s", win->prompt_text, win->focus == FOCUS_PROMPT ? "|" : "");
        draw_text_ex(win, 0, right_x + 20, prompt_y + 11.0f, 14.0f, right_w - 40.0f, 0.96f, 0.97f, 1.0f, pdisp);
    } else {
        draw_text_ex(win, 0, right_x + 20, prompt_y + 11.0f, 13.0f, right_w - 40.0f, 0.48f, 0.53f, 0.63f,
                     "Prompt IA (/natural ..., @fichier)...");
    }

    float btn_y = prompt_y + 46.0f;
    draw_rect(right_x + 12, btn_y, 58, 28, 0.16f, 0.19f, 0.27f, 1.0f);
    draw_text_centered(win, 0, right_x + 12, btn_y, 58, 28, 13.0f, 0.90f, 0.92f, 0.98f, "Mic");

    draw_rect(right_x + 78, btn_y, 40, 28, 0.16f, 0.19f, 0.27f, 1.0f);
    draw_text_centered(win, 0, right_x + 78, btn_y, 40, 28, 16.0f, 0.90f, 0.92f, 0.98f, "+");

    draw_rect(right_x + 126, btn_y, 108, 28, acc_r, acc_g, acc_b, 1.0f);
    draw_text_centered(win, 0, right_x + 126, btn_y, 108, 28, 13.5f, 1.0f, 1.0f, 1.0f, "Submit");

    draw_rect(right_x + 242, btn_y, 86, 28, 0.58f, 0.20f, 0.22f, 1.0f);
    draw_text_centered(win, 0, right_x + 242, btn_y, 86, 28, 13.5f, 1.0f, 1.0f, 1.0f, "Stop");

    // 6. Barre de statut (Fichier, Ligne/Colonne, Git, Index AST/Merkle, Raccourcis)
    float st_y = (float)win_h - status_h;
    draw_rect(0, st_y, (float)win_w, status_h, acc_r * 0.9f, acc_g * 0.9f, acc_b * 0.9f, 1.0f);
    char status_left[280];
    snprintf(status_left, sizeof(status_left),
             "PROD  |  %s  |  L%d:C%d  |  Git:%s  |  LSP:%dsym  |  Ctrl+P Palette  |  F12 Def",
             cur_file, win->cursor_line + 1, win->cursor_col + 1,
             win->ide.git.is_repo ? win->ide.git.branch : "-", win->ide.symbol_count);
    draw_text_ex(win, 0, 12.0f, st_y + 6.0f, 12.5f, (float)win_w - 220.0f, 1.0f, 1.0f, 1.0f, status_left);

    char status_right[128];
    snprintf(status_right, sizeof(status_right), "%dx%d  |  Ctrl+S Save", win_w, win_h);
    float sr_w = measure_text_w(0, 12.5f, status_right);
    float sr_x = (float)win_w - sr_w - 12.0f;
    if (sr_x > 460.0f) {
        draw_text_ex(win, 0, sr_x, st_y + 6.0f, 12.5f, 0.0f, 1.0f, 1.0f, 1.0f, status_right);
    }

    // 7a. Overlay Autocomplétion LSP (Ctrl+Space)
    if (win->ac_open && win->ac_count > 0) {
        int vis_r = (cursor_screen_row >= 0) ? cursor_screen_row : 0;
        float ac_x = left_w + gutter_w + 18.0f;
        float ac_y = content_y + 10.0f + (float)(vis_r + 1) * 20.0f;
        float ac_w = 320.0f;
        float ac_h = (float)win->ac_count * 22.0f + 8.0f;
        if (ac_y + ac_h > content_y + editor_h) ac_y = content_y + editor_h - ac_h - 4.0f;
        draw_rect(ac_x, ac_y, ac_w, ac_h, 0.10f, 0.12f, 0.18f, 0.98f);
        draw_rect_border(ac_x, ac_y, ac_w, ac_h, acc_r, acc_g, acc_b, 0.90f);
        for (int i = 0; i < win->ac_count; i++) {
            float ry = ac_y + 4.0f + (float)i * 22.0f;
            if (i == win->ac_selected) {
                draw_rect(ac_x + 2, ry, ac_w - 4, 20, 0.20f, 0.25f, 0.38f, 1.0f);
            }
            draw_text_ex(win, 1, ac_x + 10, ry + 3.0f, 12.5f, 145.0f, 0.96f, 0.97f, 1.0f, win->ac_items[i]);
            draw_text_ex(win, 0, ac_x + 160, ry + 3.0f, 11.5f, 152.0f, 0.56f, 0.72f, 0.90f, win->ac_details[i]);
        }
    }

    // 7b. Overlay Palette de commandes (Ctrl+P)
    if (win->palette_open) {
        PaletteItem items[MAX_PALETTE_ITEMS];
        int n = build_palette_items(win, items, MAX_PALETTE_ITEMS);
        float pw = 520.0f;
        float px = ((float)win_w - pw) * 0.5f;
        float py = 62.0f;
        float ph = 46.0f + (float)(n > 0 ? n : 1) * 24.0f + 8.0f;
        draw_rect(px, py, pw, ph, 0.09f, 0.11f, 0.16f, 0.99f);
        draw_rect_border(px, py, pw, ph, acc_r, acc_g, acc_b, 1.0f);
        draw_rect(px + 10, py + 10, pw - 20, 26, 0.045f, 0.055f, 0.085f, 1.0f);
        draw_rect_border(px + 10, py + 10, pw - 20, 26, 0.26f, 0.32f, 0.44f, 1.0f);
        if (win->palette_query[0] != '\0') {
            char qd[144];
            snprintf(qd, sizeof(qd), "> %s|", win->palette_query);
            draw_text_ex(win, 1, px + 18, py + 16.0f, 13.0f, pw - 36.0f, 0.96f, 0.98f, 1.0f, qd);
        } else {
            draw_text_ex(win, 0, px + 18, py + 16.0f, 12.5f, pw - 36.0f, 0.52f, 0.58f, 0.68f,
                         "> Palette de commandes, fichiers et symboles (Entrée pour exécuter)...");
        }
        if (n == 0) {
            draw_text_ex(win, 0, px + 18, py + 46.0f, 12.5f, pw - 36.0f, 0.56f, 0.60f, 0.70f, "(aucun resultat)");
        } else {
            for (int i = 0; i < n; i++) {
                float ry = py + 42.0f + (float)i * 24.0f;
                if (i == win->palette_selected) {
                    draw_rect(px + 8, ry, pw - 16, 22, 0.19f, 0.24f, 0.36f, 1.0f);
                    draw_rect(px + 8, ry, 3, 22, acc_r, acc_g, acc_b, 1.0f);
                }
                draw_text_ex(win, 0, px + 18, ry + 4.0f, 13.0f, pw - 150.0f, 0.94f, 0.96f, 1.0f, items[i].label);
                draw_text_ex(win, 1, px + pw - 134.0f, ry + 4.0f, 11.5f, 122.0f, 0.54f, 0.78f, 0.94f, items[i].detail);
            }
        }
    }

    // 7b-bis. Overlay Find & Replace inline (Ctrl+F / Ctrl+H)
    if (win->find_open) {
        float fw = 340.0f;
        float fh = win->find_replace_mode ? 66.0f : 36.0f;
        float fx = right_x - fw - 22.0f;
        float fy = content_y + 6.0f;
        draw_rect(fx, fy, fw, fh, 0.10f, 0.12f, 0.17f, 0.98f);
        draw_rect_border(fx, fy, fw, fh, 0.28f, 0.33f, 0.45f, 1.0f);
        draw_rect(fx, fy, fw, 2.0f, acc_r, acc_g, acc_b, 1.0f);

        // Champ Find
        draw_rect(fx + 8, fy + 6, 180, 24, 0.045f, 0.055f, 0.085f, 1.0f);
        draw_rect_border(fx + 8, fy + 6, 180, 24,
                         win->focus == FOCUS_FIND ? acc_r : 0.22f,
                         win->focus == FOCUS_FIND ? acc_g : 0.26f,
                         win->focus == FOCUS_FIND ? acc_b : 0.36f, 1.0f);
        if (win->find_query[0] != '\0') {
            char fd[144];
            snprintf(fd, sizeof(fd), "%s%s (%d)", win->find_query,
                     win->focus == FOCUS_FIND ? "|" : "", win->find_match_count);
            draw_text_ex(win, 1, fx + 14, fy + 11.0f, 12.0f, 168.0f, 0.96f, 0.97f, 1.0f, fd);
        } else {
            draw_text_ex(win, 0, fx + 14, fy + 11.0f, 12.0f, 168.0f, 0.50f, 0.55f, 0.65f, "Find...");
        }
        draw_rect(fx + 194, fy + 6, 52, 24, 0.16f, 0.40f, 0.68f, 1.0f);
        draw_text_centered(win, 0, fx + 194, fy + 6, 52, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Next");
        draw_rect(fx + 250, fy + 6, 52, 24, 0.16f, 0.20f, 0.30f, 1.0f);
        draw_text_centered(win, 0, fx + 250, fy + 6, 52, 24, 11.5f, 0.88f, 0.92f, 0.98f,
                           win->find_replace_mode ? "-Rep" : "+Rep");
        draw_rect(fx + 306, fy + 6, 26, 24, 0.54f, 0.20f, 0.22f, 1.0f);
        draw_text_centered(win, 0, fx + 306, fy + 6, 26, 24, 12.0f, 1.0f, 1.0f, 1.0f, "X");

        if (win->find_replace_mode) {
            draw_rect(fx + 8, fy + 36, 180, 24, 0.045f, 0.055f, 0.085f, 1.0f);
            draw_rect_border(fx + 8, fy + 36, 180, 24,
                             win->focus == FOCUS_REPLACE ? acc_r : 0.22f,
                             win->focus == FOCUS_REPLACE ? acc_g : 0.26f,
                             win->focus == FOCUS_REPLACE ? acc_b : 0.36f, 1.0f);
            if (win->replace_query[0] != '\0') {
                char rd[144];
                snprintf(rd, sizeof(rd), "%s%s", win->replace_query, win->focus == FOCUS_REPLACE ? "|" : "");
                draw_text_ex(win, 1, fx + 14, fy + 41.0f, 12.0f, 168.0f, 0.96f, 0.97f, 1.0f, rd);
            } else {
                draw_text_ex(win, 0, fx + 14, fy + 41.0f, 12.0f, 168.0f, 0.50f, 0.55f, 0.65f, "Replace...");
            }
            draw_rect(fx + 194, fy + 36, 66, 24, 0.18f, 0.54f, 0.38f, 1.0f);
            draw_text_centered(win, 0, fx + 194, fy + 36, 66, 24, 11.5f, 1.0f, 1.0f, 1.0f, "Replace");
            draw_rect(fx + 264, fy + 36, 68, 24, acc_r, acc_g, acc_b, 1.0f);
            draw_text_centered(win, 0, fx + 264, fy + 36, 68, 24, 11.5f, 1.0f, 1.0f, 1.0f, "All");
        }
    }

    // 7c. Overlay menu déroulant actif : menu File complet, menu Edit complet, ou AI/View
    if (win->active_menu == 0) {
        float menu_x = 12.0f;
        float fm_w = 0.0f, fm_h = 0.0f, row_h = 24.0f, sep_h = 9.0f;
        compute_file_menu_geometry(win_h, menu_h, &fm_w, &fm_h, &row_h, &sep_h);
        float px_sz = (row_h >= 22.0f) ? 13.0f : 11.5f;

        draw_rect(menu_x, menu_h, fm_w, fm_h, 0.11f, 0.12f, 0.16f, 0.99f);
        draw_rect_border(menu_x, menu_h, fm_w, fm_h, 0.24f, 0.27f, 0.36f, 1.0f);
        draw_rect(menu_x, menu_h, fm_w, 2, acc_r, acc_g, acc_b, 1.0f);

        float cy = menu_h + 5.0f;
        for (int i = 0; i < FILE_MENU_ENTRY_COUNT; i++) {
            const FileMenuEntry* e = &FILE_MENU_ENTRIES[i];
            if (e->id < 0) {
                draw_rect(menu_x + 10.0f, cy + sep_h * 0.5f, fm_w - 20.0f, 1.0f, 0.22f, 0.25f, 0.33f, 1.0f);
                cy += sep_h;
                continue;
            }
            int hovered = in_rect(win->mouse_x, win->mouse_y, menu_x + 4.0f, cy, fm_w - 8.0f, row_h);
            int sub_active = (e->submenu_id > 0 && win->active_submenu == e->submenu_id);
            if (hovered || sub_active) {
                draw_rect(menu_x + 4.0f, cy, fm_w - 8.0f, row_h, 0.19f, 0.24f, 0.35f, 1.0f);
            }

            int is_dimmed = (e->id == 13 && !win->editor_dirty);
            float lr = is_dimmed ? 0.45f : 0.92f;
            float lg = is_dimmed ? 0.48f : 0.94f;
            float lb = is_dimmed ? 0.55f : 0.98f;
            float ty = cy + (row_h - px_sz * 0.85f) * 0.5f;

            // Coche active pour Auto Save
            if (e->id == 15 && win->auto_save) {
                draw_text_ex(win, 0, menu_x + 10.0f, ty, px_sz, 16.0f, 0.40f, 0.92f, 0.58f, "*");
            }
            draw_text_ex(win, 0, menu_x + 26.0f, ty, px_sz, 178.0f, lr, lg, lb, e->label);

            if (e->shortcut && e->shortcut[0] != '\0') {
                float sw = measure_text_w(0, px_sz - 1.0f, e->shortcut);
                float sx = menu_x + fm_w - sw - 14.0f;
                draw_text_ex(win, 0, sx, ty + 0.5f, px_sz - 1.0f, 130.0f,
                             e->submenu_id > 0 ? 0.72f : 0.54f,
                             e->submenu_id > 0 ? 0.76f : 0.58f,
                             e->submenu_id > 0 ? 0.86f : 0.68f, e->shortcut);
            }
            cy += row_h;
        }

        // Sous-menu en cascade (New Window with Profile / Open Recent / Share / Preferences)
        if (win->active_submenu > 0) {
            char sub_labels[10][160];
            int sub_n = get_file_submenu_items(win, win->active_submenu, sub_labels, 10);
            float sub_w = 270.0f;
            float sub_row_h = 24.0f;
            float sub_h = (float)(sub_n > 0 ? sub_n : 1) * sub_row_h + 10.0f;
            float sub_x = menu_x + fm_w + 2.0f;
            float sub_y = win->active_submenu_y;
            if (sub_y + sub_h > (float)win_h - 8.0f) sub_y = (float)win_h - sub_h - 8.0f;
            if (sub_y < menu_h) sub_y = menu_h;

            draw_rect(sub_x, sub_y, sub_w, sub_h, 0.11f, 0.12f, 0.16f, 0.99f);
            draw_rect_border(sub_x, sub_y, sub_w, sub_h, 0.26f, 0.30f, 0.40f, 1.0f);
            draw_rect(sub_x, sub_y, sub_w, 2, acc_r, acc_g, acc_b, 1.0f);

            for (int s = 0; s < sub_n; s++) {
                float sy = sub_y + 5.0f + (float)s * sub_row_h;
                if (in_rect(win->mouse_x, win->mouse_y, sub_x + 4.0f, sy, sub_w - 8.0f, sub_row_h)) {
                    draw_rect(sub_x + 4.0f, sy, sub_w - 8.0f, sub_row_h, 0.19f, 0.24f, 0.35f, 1.0f);
                }
                draw_text_ex(win, 0, sub_x + 14.0f, sy + 5.0f, 12.5f, sub_w - 24.0f, 0.92f, 0.94f, 0.98f, sub_labels[s]);
            }
        }
    } else if (win->active_menu == 1) {
        float menu_x = 12.0f + 110.0f;
        float em_w = 0.0f, em_h = 0.0f, row_h = 26.0f, sep_h = 10.0f;
        compute_edit_menu_geometry(&em_w, &em_h, &row_h, &sep_h);
        float px_sz = 13.0f;

        draw_rect(menu_x, menu_h, em_w, em_h, 0.11f, 0.12f, 0.16f, 0.99f);
        draw_rect_border(menu_x, menu_h, em_w, em_h, 0.24f, 0.27f, 0.36f, 1.0f);
        draw_rect(menu_x, menu_h, em_w, 2, acc_r, acc_g, acc_b, 1.0f);

        float cy = menu_h + 5.0f;
        for (int i = 0; i < EDIT_MENU_ENTRY_COUNT; i++) {
            const FileMenuEntry* e = &EDIT_MENU_ENTRIES[i];
            if (e->id < 0) {
                draw_rect(menu_x + 10.0f, cy + sep_h * 0.5f, em_w - 20.0f, 1.0f, 0.22f, 0.25f, 0.33f, 1.0f);
                cy += sep_h;
                continue;
            }
            if (in_rect(win->mouse_x, win->mouse_y, menu_x + 4.0f, cy, em_w - 8.0f, row_h)) {
                draw_rect(menu_x + 4.0f, cy, em_w - 8.0f, row_h, 0.19f, 0.24f, 0.35f, 1.0f);
            }
            int is_dimmed = (e->id == 0 && win->undo_pos <= 0) ||
                            (e->id == 1 && (win->undo_pos + 1 >= win->undo_count));
            float lr = is_dimmed ? 0.48f : 0.92f;
            float lg = is_dimmed ? 0.51f : 0.94f;
            float lb = is_dimmed ? 0.58f : 0.98f;
            float ty = cy + (row_h - px_sz * 0.85f) * 0.5f;

            draw_text_ex(win, 0, menu_x + 22.0f, ty, px_sz, 200.0f, lr, lg, lb, e->label);
            if (e->shortcut && e->shortcut[0] != '\0') {
                float sw = measure_text_w(0, px_sz - 1.0f, e->shortcut);
                float sx = menu_x + em_w - sw - 14.0f;
                draw_text_ex(win, 0, sx, ty + 0.5f, px_sz - 1.0f, 110.0f, 0.54f, 0.58f, 0.68f, e->shortcut);
            }
            cy += row_h;
        }
    } else if (win->active_menu > 1 && win->active_menu < 4) {
        float menu_x = 12.0f + (float)win->active_menu * 110.0f;
        draw_rect(menu_x, menu_h, 238, 120, 0.13f, 0.15f, 0.22f, 0.98f);
        draw_rect_border(menu_x, menu_h, 238, 120, 0.24f, 0.28f, 0.38f, 1.0f);
        draw_rect(menu_x, menu_h, 238, 2, acc_r, acc_g, acc_b, 1.0f);
        for (int k = 0; k < 4; k++) {
            float iy = menu_h + 6.0f + (float)k * 28.0f;
            if (in_rect(win->mouse_x, win->mouse_y, menu_x + 4.0f, iy, 230.0f, 26.0f)) {
                draw_rect(menu_x + 4.0f, iy, 230.0f, 26.0f, 0.19f, 0.24f, 0.35f, 1.0f);
            }
            draw_text_ex(win, 0, menu_x + 14.0f, iy + 4.0f, 13.0f, 210.0f, 0.93f, 0.95f, 1.0f, MENU_ITEMS[win->active_menu][k]);
        }
    }
}

PhxNativeWindow* ui_window_create(const char* title, int width, int height) {
    PhxNativeWindow* win = (PhxNativeWindow*)calloc(1, sizeof(PhxNativeWindow));
    if (!win) return NULL;
    strncpy(win->title, title ? title : "Phoenix Window", sizeof(win->title) - 1);
    win->width = width > 0 ? width : 1280;
    win->height = height > 0 ? height : 720;
    win->vsync = 1;
    win->layout_id = 1;
    init_production_ui_state(win);

    if (!glfw_initialized) {
        if (!glfwInit()) {
            fprintf(stderr, "[WINDOW] Impossible d'initialiser GLFW (serveur graphique indisponible).\n");
            return win;
        }
        glfw_initialized = 1;
    }

    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);

    win->handle = glfwCreateWindow(win->width, win->height, win->title, NULL, NULL);
    if (!win->handle) {
        fprintf(stderr, "[WINDOW] Impossible de créer la fenêtre GLFW (%dx%d).\n", win->width, win->height);
        return win;
    }

    glfwMakeContextCurrent(win->handle);
    glfwSwapInterval(win->vsync);
    glfwSetWindowUserPointer(win->handle, win);
    glfwSetScrollCallback(win->handle, on_scroll);
    glfwSetKeyCallback(win->handle, on_key);
    glfwSetCharCallback(win->handle, on_char);
    glfwSetMouseButtonCallback(win->handle, on_mouse_button);
    glfwSetCursorPosCallback(win->handle, on_cursor_pos);

    const unsigned char* renderer = glGetString(GL_RENDERER);
    if (renderer) {
        strncpy(win->gl_renderer, (const char*)renderer, sizeof(win->gl_renderer) - 1);
    }
    init_font_texture(win);
    scan_workspace_files(win);

    printf("[WINDOW] Fenêtre graphique Production GLFW/OpenGL : '%s' (%dx%d) [%s]\n",
           win->title, win->width, win->height,
           win->gl_renderer[0] ? win->gl_renderer : "OpenGL");
    return win;
}

void ui_window_set_gpu_info(PhxNativeWindow* win, const char* device, const char* memory) {
    if (!win) return;
    if (device && *device) {
        strncpy(win->gpu_device, device, sizeof(win->gpu_device) - 1);
        win->gpu_device[sizeof(win->gpu_device) - 1] = '\0';
    }
    if (memory && *memory) {
        strncpy(win->gpu_memory, memory, sizeof(win->gpu_memory) - 1);
        win->gpu_memory[sizeof(win->gpu_memory) - 1] = '\0';
    }
}

void ui_window_set_vsync(PhxNativeWindow* win, int enabled) {
    if (!win) return;
    win->vsync = enabled ? 1 : 0;
    if (win->handle) {
        glfwMakeContextCurrent(win->handle);
        glfwSwapInterval(win->vsync);
    }
}

static void draw_declarative_frame(PhxNativeWindow* win) {
    if (!win || !win->handle) return;

    int fb_w = 0, fb_h = 0;
    glfwGetFramebufferSize(win->handle, &fb_w, &fb_h);
    if (fb_w <= 0 || fb_h <= 0) return;

    int win_w = 0, win_h = 0;
    glfwGetWindowSize(win->handle, &win_w, &win_h);
    if (win_w <= 0 || win_h <= 0) { win_w = fb_w; win_h = fb_h; }

    glViewport(0, 0, fb_w, fb_h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, (double)win_w, (double)win_h, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Palette Obsidian sobre dédiée aux applications déclaratives Phoenix-Lang
    glClearColor(0.055f, 0.063f, 0.086f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    const float header_h = 56.0f;
    const float footer_h = 30.0f;
    const float acc_r = 0.48f, acc_g = 0.38f, acc_b = 0.94f; // Accent Obsidian violet-indigo

    // Titre racine : premier Panel si présent, sinon win->title
    const char* header_title = win->title;
    int first_panel_idx = -1;
    for (int i = 0; i < win->widget_count; i++) {
        if (win->widgets[i].kind == PHX_W_PANEL && win->widgets[i].text[0]) {
            header_title = win->widgets[i].text;
            first_panel_idx = i;
            break;
        }
    }

    // 1. Barre d'en-tête
    draw_rect(0.0f, 0.0f, (float)win_w, header_h, 0.082f, 0.094f, 0.130f, 1.0f);
    draw_rect(0.0f, header_h - 2.0f, (float)win_w, 2.0f, acc_r, acc_g, acc_b, 0.85f);

    char badge_ch[2] = { (win->title[0] ? (char)toupper((unsigned char)win->title[0]) : 'P'), '\0' };
    draw_rect(18.0f, 12.0f, 32.0f, 32.0f, acc_r, acc_g, acc_b, 1.0f);
    draw_text_centered(win, 0, 18.0f, 12.0f, 32.0f, 32.0f, 18.0f, 1.0f, 1.0f, 1.0f, badge_ch);
    draw_text_ex(win, 0, 62.0f, 17.0f, 18.0f, (float)win_w - 360.0f, 0.95f, 0.96f, 0.99f, header_title);

    char meta[384];
    snprintf(meta, sizeof(meta), "%dx%d  |  VSync: %s  |  %.240s",
             win_w, win_h, win->vsync ? "ON" : "OFF",
             win->gl_renderer[0] ? win->gl_renderer : "OpenGL");
    float meta_w = measure_text_w(0, 12.5f, meta);
    if (meta_w > 340.0f) meta_w = 340.0f;
    draw_text_ex(win, 0, (float)win_w - meta_w - 18.0f, 21.0f, 12.5f, 340.0f, 0.62f, 0.67f, 0.78f, meta);

    // 2. Zone de contenu déclaratif centrée
    float content_w = (float)win_w - 72.0f;
    if (content_w > 1080.0f) content_w = 1080.0f;
    if (content_w < 320.0f) content_w = (float)win_w - 24.0f;
    float content_x = ((float)win_w - content_w) * 0.5f;
    float y = header_h + 26.0f - (float)win->decl_scroll_y;
    float max_y = (float)win_h - footer_h - 10.0f;

    for (int i = 0; i < win->widget_count; i++) {
        PhxUiWidget* w = &win->widgets[i];
        w->x = 0.0f; w->y = 0.0f; w->w = 0.0f; w->h = 0.0f;
        if (i == first_panel_idx) continue;

        if (w->kind == PHX_W_PANEL) {
            float h = 42.0f;
            if (y + h > header_h && y < max_y) {
                draw_rect(content_x, y, content_w, h, 0.105f, 0.118f, 0.165f, 1.0f);
                draw_rect(content_x, y, 4.0f, h, acc_r, acc_g, acc_b, 1.0f);
                draw_rect_border(content_x, y, content_w, h, 0.20f, 0.23f, 0.34f, 1.0f);
                draw_text_ex(win, 0, content_x + 18.0f, y + 12.0f, 16.0f, content_w - 36.0f, 0.96f, 0.97f, 1.0f, w->text);
            }
            y += h + 12.0f;
        } else if (w->kind == PHX_W_SECTION) {
            float h = 30.0f;
            if (y + h > header_h && y < max_y) {
                draw_text_ex(win, 0, content_x + 4.0f, y + 6.0f, 13.5f, content_w - 8.0f, 0.72f, 0.66f, 0.98f, w->text);
                draw_rect(content_x, y + h - 1.0f, content_w, 1.0f, 0.20f, 0.23f, 0.34f, 1.0f);
            }
            y += h + 10.0f;
        } else if (w->kind == PHX_W_LABEL) {
            float h = 50.0f;
            if (y + h > header_h && y < max_y) {
                draw_rect(content_x, y, content_w, h, 0.090f, 0.102f, 0.142f, 1.0f);
                draw_rect_border(content_x, y, content_w, h, 0.17f, 0.20f, 0.29f, 1.0f);

                // Détection propre du séparateur " — " (em-dash UTF-8) ou " - " pour afficher un badge d'état
                const char* sep = strstr(w->text, " \xE2\x80\x94 ");
                size_t sep_len = 5;
                if (!sep) { sep = strstr(w->text, " - "); sep_len = 3; }

                if (sep) {
                    char left_txt[256];
                    size_t llen = (size_t)(sep - w->text);
                    if (llen >= sizeof(left_txt)) llen = sizeof(left_txt) - 1;
                    memcpy(left_txt, w->text, llen);
                    left_txt[llen] = '\0';
                    const char* right_txt = sep + sep_len;

                    int is_warn = (strstr(right_txt, "not connected") != NULL ||
                                   strstr(right_txt, "unavailable") != NULL ||
                                   strstr(right_txt, "unknown") != NULL ||
                                   strstr(right_txt, "no model") != NULL ||
                                   strstr(right_txt, "non ") != NULL);
                    float dot_r = is_warn ? 0.92f : 0.32f;
                    float dot_g = is_warn ? 0.64f : 0.84f;
                    float dot_b = is_warn ? 0.26f : 0.56f;

                    draw_rect(content_x + 16.0f, y + 20.0f, 8.0f, 8.0f, dot_r, dot_g, dot_b, 1.0f);
                    draw_text_ex(win, 0, content_x + 34.0f, y + 16.0f, 14.5f, content_w * 0.58f, 0.93f, 0.95f, 0.99f, left_txt);

                    float rw = measure_text_w(0, 13.0f, right_txt) + 22.0f;
                    if (rw < 110.0f) rw = 110.0f;
                    if (rw > content_w * 0.38f) rw = content_w * 0.38f;
                    float rx = content_x + content_w - rw - 16.0f;
                    draw_rect(rx, y + 11.0f, rw, 28.0f,
                              is_warn ? 0.16f : 0.10f,
                              is_warn ? 0.13f : 0.18f,
                              is_warn ? 0.10f : 0.15f, 1.0f);
                    draw_rect_border(rx, y + 11.0f, rw, 28.0f, dot_r, dot_g, dot_b, 0.55f);
                    draw_text_centered(win, 0, rx, y + 11.0f, rw, 28.0f, 12.5f, dot_r, dot_g, dot_b, right_txt);
                } else {
                    draw_text_ex(win, 0, content_x + 18.0f, y + 16.0f, 14.5f, content_w - 36.0f, 0.90f, 0.92f, 0.97f, w->text);
                }
            }
            y += h + 10.0f;
        } else if (w->kind == PHX_W_BUTTON) {
            float bw = measure_text_w(0, 14.0f, w->text) + 42.0f;
            if (bw < 150.0f) bw = 150.0f;
            if (bw > content_w) bw = content_w;
            float bh = 36.0f;
            if (y + bh > header_h && y < max_y) {
                int hov = in_rect(win->mouse_x, win->mouse_y, content_x, y, bw, bh);
                draw_rect(content_x, y, bw, bh,
                          hov ? 0.56f : acc_r,
                          hov ? 0.46f : acc_g,
                          hov ? 0.98f : acc_b, 1.0f);
                draw_text_centered(win, 0, content_x, y, bw, bh, 14.0f, 1.0f, 1.0f, 1.0f, w->text);
                w->x = content_x; w->y = y; w->w = bw; w->h = bh;
            }
            y += bh + 10.0f;
        } else {
            float h = 44.0f;
            if (y + h > header_h && y < max_y) {
                const char* tag = (w->kind == PHX_W_INPUT) ? "INPUT" :
                                  (w->kind == PHX_W_LIST) ? "LIST" :
                                  (w->kind == PHX_W_DROPDOWN) ? "SELECT" : "CHAT";
                draw_rect(content_x, y, content_w, h, 0.075f, 0.085f, 0.120f, 1.0f);
                draw_rect_border(content_x, y, content_w, h, 0.22f, 0.26f, 0.36f, 1.0f);
                draw_text_ex(win, 0, content_x + 14.0f, y + 14.0f, 12.0f, 70.0f, 0.64f, 0.68f, 0.82f, tag);
                draw_text_ex(win, 0, content_x + 88.0f, y + 13.0f, 13.5f, content_w - 104.0f, 0.86f, 0.90f, 0.96f, w->text);
            }
            y += h + 10.0f;
        }
    }

    // 3. Barre de statut inférieure
    float fy = (float)win_h - footer_h;
    draw_rect(0.0f, fy, (float)win_w, footer_h, 0.075f, 0.086f, 0.120f, 1.0f);
    draw_rect(0.0f, fy, (float)win_w, 1.0f, 0.19f, 0.22f, 0.32f, 1.0f);
    char foot_l[512];
    if (win->decl_status[0]) {
        snprintf(foot_l, sizeof(foot_l), "%.127s  |  %d widgets  |  %.255s", win->title, win->widget_count, win->decl_status);
    } else {
        snprintf(foot_l, sizeof(foot_l), "%.127s  |  Phoenix Declarative UI (%d widgets)", win->title, win->widget_count);
    }
    draw_text_ex(win, 0, 16.0f, fy + 8.0f, 12.5f, (float)win_w - 200.0f, 0.72f, 0.76f, 0.86f, foot_l);
    draw_text_ex(win, 0, (float)win_w - 135.0f, fy + 8.0f, 12.0f, 125.0f, 0.56f, 0.60f, 0.72f, "Esc : Fermer");
}

void ui_window_clear_widgets(PhxNativeWindow* win) {
    if (!win) return;
    win->widget_count = 0;
    win->decl_scroll_y = 0;
    win->decl_status[0] = '\0';
}

void ui_window_add_widget(PhxNativeWindow* win, PhxWidgetKind kind, const char* text) {
    if (!win || win->widget_count >= 128) return;
    PhxUiWidget* w = &win->widgets[win->widget_count++];
    memset(w, 0, sizeof(*w));
    w->kind = kind;
    snprintf(w->text, sizeof(w->text), "%s", text ? text : "");
}

void ui_window_set_declarative_mode(PhxNativeWindow* win, int enabled) {
    if (!win) return;
    win->ui_mode = enabled ? 1 : 0;
}

int ui_window_is_declarative_mode(const PhxNativeWindow* win) {
    return win ? win->ui_mode : 0;
}

int ui_window_get_widget_count(const PhxNativeWindow* win) {
    return win ? win->widget_count : 0;
}

void ui_window_render_layout(PhxNativeWindow* win, int layout_id) {
    if (!win) return;
    win->layout_id = layout_id;
    if (win->handle) {
        glfwMakeContextCurrent(win->handle);
        if (win->ui_mode == 1) draw_declarative_frame(win);
        else draw_ide_frame(win);
        glfwSwapBuffers(win->handle);
    }
}

int ui_window_loop(PhxNativeWindow* win) {
    if (!win || !win->handle) {
        return 0;
    }
    glfwMakeContextCurrent(win->handle);
    while (!glfwWindowShouldClose(win->handle)) {
        if (win->ui_mode == 1) draw_declarative_frame(win);
        else draw_ide_frame(win);
        glfwSwapBuffers(win->handle);
        glfwWaitEventsTimeout(0.05);
    }
    ui_window_destroy(win);
    return 0;
}

void ui_window_destroy(PhxNativeWindow* win) {
    if (!win) return;
    pthread_mutex_lock(&win->ai_mutex);
    phx_ai_abort_pid(win->ai_active_pid);
    phx_ai_abort_pid(win->dl_active_pid);
    pthread_mutex_unlock(&win->ai_mutex);
    pthread_mutex_destroy(&win->ai_mutex);
    clear_loaded_lines(win);
    if (win->handle) {
        if (win->font_ready) {
            glDeleteTextures(1, &win->font_ui_tex);
            glDeleteTextures(1, &win->font_code_tex);
            win->font_ready = 0;
        }
        glfwDestroyWindow(win->handle);
        win->handle = NULL;
    }
}

// ============================================================================
// API 2D directe GLFW/OpenGL pour applications Phoenix-Lang (Phoenix Image Studio)
// ============================================================================
static PhxNativeWindow g_studio_win;
static GLuint g_studio_blit_tex = 0;
static GLuint g_studio_bg_tex = 0;
static unsigned char* g_studio_bg_rgba = NULL;
static int g_studio_bg_w = 0;
static int g_studio_bg_h = 0;
static int g_studio_bg_tex_dirty = 0;
static char g_studio_bg_path[512] = "";
static int g_studio_clicked = 0;
static int g_studio_last_clicked = 0;
static int g_studio_scroll_y = 0;
static int g_studio_last_scroll_y = 0;
typedef struct { int x, y, w, h; } PhxClipRect;
static PhxClipRect g_studio_clip_stack[16];
static int g_studio_clip_sp = 0;
static GLFWcursor* g_studio_cursors[5] = { NULL, NULL, NULL, NULL, NULL };
static int g_studio_mx = 0;
static int g_studio_my = 0;
static char g_studio_clipboard[4096] = "";
static int g_studio_width = 1440;
static int g_studio_height = 900;
static int g_studio_key_q[256];
static int g_studio_key_head = 0;
static int g_studio_key_tail = 0;

static void studio_scroll_cb(GLFWwindow* win, double xoff, double yoff) {
    (void)win; (void)xoff;
    g_studio_scroll_y += (int)(yoff * 40.0);
}

static void studio_push_key(int code) {
    int next = (g_studio_key_tail + 1) % 256;
    if (next != g_studio_key_head) {
        g_studio_key_q[g_studio_key_tail] = code;
        g_studio_key_tail = next;
    }
}

int phx_studio_disp_pop_key(void) {
    if (g_studio_key_head == g_studio_key_tail) return 0;
    int code = g_studio_key_q[g_studio_key_head];
    g_studio_key_head = (g_studio_key_head + 1) % 256;
    return code;
}

static void studio_mouse_cb(GLFWwindow* w, int button, int action, int mods) {
    (void)w;
    (void)mods;
    if (action == GLFW_PRESS) {
        if (button == GLFW_MOUSE_BUTTON_LEFT)  g_studio_clicked |= 1;
        if (button == GLFW_MOUSE_BUTTON_RIGHT) g_studio_clicked |= 2;
    }
}

static void studio_char_cb(GLFWwindow* w, unsigned int codepoint) {
    (void)w;
    if (codepoint >= 32 && codepoint <= 126) {
        studio_push_key((int)codepoint);
    }
}

static void studio_key_cb(GLFWwindow* w, int key, int scancode, int action, int mods) {
    (void)scancode;
    if (action != GLFW_PRESS && action != GLFW_REPEAT) return;
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
        glfwSetWindowShouldClose(w, 1);
    } else if (key == GLFW_KEY_BACKSPACE) {
        studio_push_key(8);
    } else if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
        if (action == GLFW_PRESS) studio_push_key(10);
    } else if (key == GLFW_KEY_V && (mods & GLFW_MOD_CONTROL)) {
        const char* clip = glfwGetClipboardString(w);
        if (clip) {
            for (const char* p = clip; *p; p++) {
                if ((unsigned char)*p >= 32 && (unsigned char)*p <= 126) {
                    studio_push_key((unsigned char)*p);
                }
            }
        }
    }
}

void phx_studio_disp_size(int* width, int* height) {
    *width = *height = 0;
    if (g_studio_win.handle)
        glfwGetWindowSize(g_studio_win.handle, width, height);
}

// Le viewport utilise les pixels physiques, le dessin les coordonnées logiques.
static void studio_update_projection(void) {
    int fbw = g_studio_width, fbh = g_studio_height;
    int ww = g_studio_width, wh = g_studio_height;
    glfwGetFramebufferSize(g_studio_win.handle, &fbw, &fbh);
    phx_studio_disp_size(&ww, &wh);
    if (ww > 0 && wh > 0) {
        g_studio_width = ww;
        g_studio_height = wh;
    }
    glViewport(0, 0, fbw > 0 ? fbw : 1, fbh > 0 ? fbh : 1);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, (double)g_studio_width, (double)g_studio_height, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

static void studio_fb_size_cb(GLFWwindow* w, int fbw, int fbh) {
    (void)w;
    (void)fbw;
    (void)fbh;
    if (g_studio_win.handle) {
        glfwMakeContextCurrent(g_studio_win.handle);
        studio_update_projection();
    }
}

int phx_studio_disp_open(const char* title, int width, int height) {
    if (g_studio_win.handle) {
        return 0;
    }
    if (!glfwInit()) {
        return -8;
    }
    if (width <= 0) width = 1440;
    if (height <= 0) height = 900;
    g_studio_width = width;
    g_studio_height = height;

    memset(&g_studio_win, 0, sizeof(g_studio_win));
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    g_studio_win.handle = glfwCreateWindow(width, height,
                                           (title && *title) ? title : "Phoenix Native Studio",
                                           NULL, NULL);
    if (!g_studio_win.handle) {
        return -8;
    }
    glfwMakeContextCurrent(g_studio_win.handle);
    glfwSwapInterval(1);
    studio_update_projection();
    glfwSetFramebufferSizeCallback(g_studio_win.handle, studio_fb_size_cb);
    glfwSetMouseButtonCallback(g_studio_win.handle, studio_mouse_cb);
    glfwSetScrollCallback(g_studio_win.handle, studio_scroll_cb);
    glfwSetKeyCallback(g_studio_win.handle, studio_key_cb);
    glfwSetCharCallback(g_studio_win.handle, studio_char_cb);
    g_studio_key_head = 0;
    g_studio_key_tail = 0;
    init_font_texture(&g_studio_win);
    glGenTextures(1, &g_studio_blit_tex);
    g_studio_clicked = 0;
    g_studio_last_clicked = 0;
    // Effacer immédiatement le tampon vidéo pour éviter toute strie avant la 1re frame
    glClearColor(0.059f, 0.067f, 0.090f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glfwSwapBuffers(g_studio_win.handle);
    return 0;
}

void phx_studio_disp_clear(unsigned int argb) {
    if (!g_studio_win.handle) return;
    glfwMakeContextCurrent(g_studio_win.handle);
    studio_update_projection();
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    float r = ((argb >> 16) & 0xFF) / 255.0f;
    float g = ((argb >> 8) & 0xFF) / 255.0f;
    float b = (argb & 0xFF) / 255.0f;
    glClearColor(r, g, b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
}

void phx_studio_disp_rect(int x, int y, int w, int h, unsigned int argb) {
    if (!g_studio_win.handle) return;
    float a = ((argb >> 24) & 0xFF) / 255.0f;
    if (a <= 0.001f) a = 1.0f;
    float r = ((argb >> 16) & 0xFF) / 255.0f;
    float g = ((argb >> 8) & 0xFF) / 255.0f;
    float b = (argb & 0xFF) / 255.0f;
    draw_rect((float)x, (float)y, (float)w, (float)h, r, g, b, a);
}

static void studio_unpack_argb(unsigned int argb, float* r, float* g, float* b, float* a) {
    float alpha = ((argb >> 24) & 0xFF) / 255.0f;
    if (alpha <= 0.001f) alpha = 1.0f;
    *a = alpha;
    *r = ((argb >> 16) & 0xFF) / 255.0f;
    *g = ((argb >> 8) & 0xFF) / 255.0f;
    *b = (argb & 0xFF) / 255.0f;
}

void phx_studio_disp_rounded_rect(int x, int y, int w, int h, int radius, unsigned int argb) {
    if (!g_studio_win.handle || w <= 0 || h <= 0) return;
    if (radius <= 0) {
        phx_studio_disp_rect(x, y, w, h, argb);
        return;
    }
    int max_r = (w < h ? w : h) / 2;
    if (radius > max_r) radius = max_r;
    float r, g, b, a;
    studio_unpack_argb(argb, &r, &g, &b, &a);
    glColor4f(r, g, b, a);

    const int segs = 6;
    const float pi_half = 1.57079632679f;
    float cx[4] = {
        (float)(x + w - radius), (float)(x + radius),
        (float)(x + radius),     (float)(x + w - radius)
    };
    float cy[4] = {
        (float)(y + radius),     (float)(y + radius),
        (float)(y + h - radius), (float)(y + h - radius)
    };
    float start_ang[4] = { -pi_half, -2.0f * pi_half, pi_half, 0.0f };

    glBegin(GL_POLYGON);
    for (int c = 0; c < 4; c++) {
        for (int i = 0; i <= segs; i++) {
            float ang = start_ang[c] + (pi_half * (float)i) / (float)segs;
            glVertex2f(cx[c] + cosf(ang) * (float)radius, cy[c] + sinf(ang) * (float)radius);
        }
    }
    glEnd();
}

void phx_studio_disp_gradient_rect(int x, int y, int w, int h, unsigned int c1, unsigned int c2, int vertical) {
    if (!g_studio_win.handle || w <= 0 || h <= 0) return;
    float r1, g1, b1, a1, r2, g2, b2, a2;
    studio_unpack_argb(c1, &r1, &g1, &b1, &a1);
    studio_unpack_argb(c2, &r2, &g2, &b2, &a2);
    glBegin(GL_QUADS);
    if (vertical) {
        glColor4f(r1, g1, b1, a1); glVertex2f((float)x, (float)y);
        glColor4f(r1, g1, b1, a1); glVertex2f((float)(x + w), (float)y);
        glColor4f(r2, g2, b2, a2); glVertex2f((float)(x + w), (float)(y + h));
        glColor4f(r2, g2, b2, a2); glVertex2f((float)x, (float)(y + h));
    } else {
        glColor4f(r1, g1, b1, a1); glVertex2f((float)x, (float)y);
        glColor4f(r2, g2, b2, a2); glVertex2f((float)(x + w), (float)y);
        glColor4f(r2, g2, b2, a2); glVertex2f((float)(x + w), (float)(y + h));
        glColor4f(r1, g1, b1, a1); glVertex2f((float)x, (float)(y + h));
    }
    glEnd();
}

void phx_studio_disp_shadow_rect(int x, int y, int w, int h, int radius, int blur_px, unsigned int argb) {
    if (!g_studio_win.handle || w <= 0 || h <= 0 || blur_px <= 0) return;
    int steps = (blur_px > 12) ? 6 : 4;
    float base_a = ((argb >> 24) & 0xFF) / 255.0f;
    if (base_a <= 0.001f) base_a = 0.35f;
    unsigned int rgb = argb & 0x00FFFFFFu;
    for (int i = steps; i >= 1; i--) {
        int pad = (blur_px * i) / steps;
        float layer_a = base_a * (1.0f - ((float)(i - 1) / (float)steps)) / (float)steps;
        unsigned int ia = (unsigned int)(layer_a * 255.0f);
        if (ia < 2) ia = 2;
        if (ia > 255) ia = 255;
        phx_studio_disp_rounded_rect(x - pad, y - pad + 2, w + pad * 2, h + pad * 2, radius + pad / 2, (ia << 24) | rgb);
    }
}

void phx_studio_disp_circle(int cx, int cy, int radius, unsigned int argb) {
    if (!g_studio_win.handle || radius <= 0) return;
    float r, g, b, a;
    studio_unpack_argb(argb, &r, &g, &b, &a);
    glColor4f(r, g, b, a);
    const int segs = 24;
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f((float)cx, (float)cy);
    for (int i = 0; i <= segs; i++) {
        float ang = (6.28318530718f * (float)i) / (float)segs;
        glVertex2f((float)cx + cosf(ang) * (float)radius, (float)cy + sinf(ang) * (float)radius);
    }
    glEnd();
}

void phx_studio_disp_line(int x1, int y1, int x2, int y2, int thickness, unsigned int argb) {
    if (!g_studio_win.handle) return;
    float r, g, b, a;
    studio_unpack_argb(argb, &r, &g, &b, &a);
    float lw = (thickness > 0) ? (float)thickness : 1.0f;
    glColor4f(r, g, b, a);
    glLineWidth(lw);
    glBegin(GL_LINES);
    glVertex2f((float)x1, (float)y1);
    glVertex2f((float)x2, (float)y2);
    glEnd();
    glLineWidth(1.0f);
}

void phx_studio_disp_ring(int cx, int cy, int radius, int thickness, unsigned int argb) {
    if (!g_studio_win.handle || radius <= 0) return;
    float r, g, b, a;
    studio_unpack_argb(argb, &r, &g, &b, &a);
    float lw = (thickness > 0) ? (float)thickness : 2.0f;
    glColor4f(r, g, b, a);
    glLineWidth(lw);
    const int segs = 32;
    glBegin(GL_LINE_LOOP);
    for (int i = 0; i < segs; i++) {
        float ang = (6.28318530718f * (float)i) / (float)segs;
        glVertex2f((float)cx + cosf(ang) * (float)radius, (float)cy + sinf(ang) * (float)radius);
    }
    glEnd();
    glLineWidth(1.0f);
}

int phx_studio_disp_time_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int)((ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL) & 0x7FFFFFFFLL);
}

void phx_studio_disp_set_cursor(int cursor_kind) {
    if (!g_studio_win.handle) return;
    if (cursor_kind <= 0 || cursor_kind > 4) {
        glfwSetCursor(g_studio_win.handle, NULL);
        return;
    }
    if (!g_studio_cursors[cursor_kind]) {
        int shape = GLFW_ARROW_CURSOR;
        if (cursor_kind == 1) shape = GLFW_IBEAM_CURSOR;
        else if (cursor_kind == 2) shape = GLFW_HAND_CURSOR;
        else if (cursor_kind == 3) shape = GLFW_HRESIZE_CURSOR;
        else if (cursor_kind == 4) shape = GLFW_VRESIZE_CURSOR;
        g_studio_cursors[cursor_kind] = glfwCreateStandardCursor(shape);
    }
    if (g_studio_cursors[cursor_kind]) {
        glfwSetCursor(g_studio_win.handle, g_studio_cursors[cursor_kind]);
    }
}

int phx_studio_disp_text_width(const char* text, int scale) {
    if (!text || !*text) return 0;
    float px = (scale <= 1) ? 14.0f : (scale == 2 ? 19.0f : (float)scale * 9.0f);
    return (int)measure_text_w(0, px, text);
}

static void studio_apply_top_clip(void) {
    if (!g_studio_win.handle || g_studio_clip_sp <= 0) {
        glDisable(GL_SCISSOR_TEST);
        return;
    }
    PhxClipRect cr = g_studio_clip_stack[g_studio_clip_sp - 1];
    int fbw = 0, fbh = 0;
    glfwGetFramebufferSize(g_studio_win.handle, &fbw, &fbh);
    float sx = (g_studio_width > 0) ? ((float)fbw / (float)g_studio_width) : 1.0f;
    float sy = (g_studio_height > 0) ? ((float)fbh / (float)g_studio_height) : 1.0f;
    int gx = (int)(cr.x * sx);
    int gy = fbh - (int)((cr.y + cr.h) * sy);
    int gw = (int)(cr.w * sx);
    int gh = (int)(cr.h * sy);
    if (gw < 0) gw = 0;
    if (gh < 0) gh = 0;
    glEnable(GL_SCISSOR_TEST);
    glScissor(gx, gy, gw, gh);
}

void phx_studio_disp_clip_push(int x, int y, int w, int h) {
    if (g_studio_clip_sp >= 16) return;
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    PhxClipRect nr = { x, y, w, h };
    if (g_studio_clip_sp > 0) {
        PhxClipRect prev = g_studio_clip_stack[g_studio_clip_sp - 1];
        int x1 = (nr.x > prev.x) ? nr.x : prev.x;
        int y1 = (nr.y > prev.y) ? nr.y : prev.y;
        int x2 = ((nr.x + nr.w) < (prev.x + prev.w)) ? (nr.x + nr.w) : (prev.x + prev.w);
        int y2 = ((nr.y + nr.h) < (prev.y + prev.h)) ? (nr.y + nr.h) : (prev.y + prev.h);
        nr.x = x1; nr.y = y1;
        nr.w = (x2 > x1) ? (x2 - x1) : 0;
        nr.h = (y2 > y1) ? (y2 - y1) : 0;
    }
    g_studio_clip_stack[g_studio_clip_sp++] = nr;
    if (g_studio_win.handle) studio_apply_top_clip();
}

void phx_studio_disp_clip_pop(void) {
    if (g_studio_clip_sp > 0) g_studio_clip_sp--;
    if (g_studio_win.handle) studio_apply_top_clip();
}

int phx_studio_disp_scroll_y(void) {
    return g_studio_last_scroll_y;
}

void phx_studio_disp_text(int x, int y, const char* text, unsigned int argb, int scale) {
    if (!g_studio_win.handle || !text) return;
    float r = ((argb >> 16) & 0xFF) / 255.0f;
    float g = ((argb >> 8) & 0xFF) / 255.0f;
    float b = (argb & 0xFF) / 255.0f;
    float px = (scale <= 1) ? 14.0f : (scale == 2 ? 19.0f : (float)scale * 9.0f);
    draw_text_ex(&g_studio_win, 0, (float)x, (float)y, px, (float)g_studio_width, r, g, b, text);
}

void phx_studio_disp_text_wrap(int x, int y, int max_w, const char* text, unsigned int argb, int scale) {
    if (!g_studio_win.handle || !text) return;
    float r = ((argb >> 16) & 0xFF) / 255.0f;
    float g = ((argb >> 8) & 0xFF) / 255.0f;
    float b = (argb & 0xFF) / 255.0f;
    float px = (scale <= 1) ? 14.0f : (scale == 2 ? 19.0f : (float)scale * 9.0f);
    int char_px = (scale <= 1) ? 8 : 11;
    int max_chars = (max_w > char_px) ? (max_w / char_px) : 16;
    if (max_chars > 120) max_chars = 120;
    const char* p = text;
    int line_y = y;
    int lines = 0;
    while (*p && lines < 4) {
        char line[128];
        int len = 0;
        while (p[len] && p[len] != '\n' && len < max_chars) len++;
        if (p[len] && p[len] != '\n' && len == max_chars) {
            int brk = len;
            while (brk > 8 && p[brk - 1] != ' ' && p[brk - 1] != ',') brk--;
            if (brk > 8) len = brk;
        }
        memcpy(line, p, (size_t)len);
        line[len] = '\0';
        draw_text_ex(&g_studio_win, 0, (float)x, (float)line_y, px, (float)(max_w + 16), r, g, b, line);
        p += len;
        if (*p == '\n') p++;
        while (*p == ' ' && lines < 3) p++;
        line_y += (int)(px + 5.0f);
        lines++;
    }
}

void phx_studio_disp_blit_rgba(int x, int y, int dst_w, int dst_h, const unsigned char* rgba, int src_w, int src_h) {
    if (!g_studio_win.handle || !rgba || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) return;
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_studio_blit_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, src_w, src_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f); glVertex2f((float)x, (float)y);
    glTexCoord2f(1.0f, 0.0f); glVertex2f((float)(x + dst_w), (float)y);
    glTexCoord2f(1.0f, 1.0f); glVertex2f((float)(x + dst_w), (float)(y + dst_h));
    glTexCoord2f(0.0f, 1.0f); glVertex2f((float)x, (float)(y + dst_h));
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

void phx_studio_disp_swap(void) {
    if (!g_studio_win.handle) return;
    glfwSwapBuffers(g_studio_win.handle);
}

int phx_studio_disp_poll(int* running, int* mx, int* my, int* clicked) {
    if (!g_studio_win.handle) {
        if (running) *running = 0;
        return 0;
    }
    glfwWaitEventsTimeout(0.016);
    double cx = 0.0, cy = 0.0;
    glfwGetCursorPos(g_studio_win.handle, &cx, &cy);
    g_studio_mx = (int)cx;
    g_studio_my = (int)cy;
    if (mx) *mx = g_studio_mx;
    if (my) *my = g_studio_my;
    g_studio_last_clicked = g_studio_clicked;
    if (clicked) *clicked = g_studio_clicked;
    g_studio_clicked = 0;
    g_studio_last_scroll_y = g_studio_scroll_y;
    g_studio_scroll_y = 0;
    int alive = !glfwWindowShouldClose(g_studio_win.handle);
    if (running) *running = alive;
    return alive;
}

int phx_studio_disp_clicked(void) {
    return g_studio_last_clicked;
}

int phx_studio_disp_rclick(void) {
    return (g_studio_last_clicked & 2) ? 1 : 0;
}

int phx_studio_disp_mouse_down(void) {
    if (!g_studio_win.handle) return 0;
    int mask = 0;
    if (glfwGetMouseButton(g_studio_win.handle, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) mask |= 1;
    if (glfwGetMouseButton(g_studio_win.handle, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) mask |= 2;
    return mask;
}

int phx_studio_disp_mx(void) {
    if (g_studio_win.handle) {
        double cx = 0.0, cy = 0.0;
        glfwGetCursorPos(g_studio_win.handle, &cx, &cy);
        g_studio_mx = (int)cx;
        g_studio_my = (int)cy;
    }
    return g_studio_mx;
}

int phx_studio_disp_my(void) {
    if (g_studio_win.handle) {
        double cx = 0.0, cy = 0.0;
        glfwGetCursorPos(g_studio_win.handle, &cx, &cy);
        g_studio_mx = (int)cx;
        g_studio_my = (int)cy;
    }
    return g_studio_my;
}

int phx_studio_disp_clipboard_set(const char* text) {
    if (!text) return 0;
    snprintf(g_studio_clipboard, sizeof(g_studio_clipboard), "%s", text);
    if (g_studio_win.handle) {
        glfwSetClipboardString(g_studio_win.handle, g_studio_clipboard);
    }
    phx_copy_to_clipboard_real(g_studio_clipboard);
    return 1;
}

const char* phx_studio_disp_clipboard_get(void) {
    if (g_studio_win.handle) {
        const char* clip = glfwGetClipboardString(g_studio_win.handle);
        if (clip && *clip) {
            snprintf(g_studio_clipboard, sizeof(g_studio_clipboard), "%s", clip);
        }
    }
    return g_studio_clipboard;
}

static void studio_shell_quote(const char* in, char* out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    size_t j = 0;
    if (j + 1 < out_sz) out[j++] = '\'';
    if (in) {
        for (size_t i = 0; in[i] != '\0' && j + 5 < out_sz; i++) {
            if (in[i] == '\'') {
                out[j++] = '\'';
                out[j++] = '\\';
                out[j++] = '\'';
                out[j++] = '\'';
            } else {
                out[j++] = in[i];
            }
        }
    }
    if (j + 1 < out_sz) out[j++] = '\'';
    out[j] = '\0';
}

static int studio_ppm_next_token(FILE* fp, char* buf, size_t buf_sz) {
    int c;
    while ((c = fgetc(fp)) != EOF) {
        if (c == '#') {
            while ((c = fgetc(fp)) != EOF && c != '\n') {}
            continue;
        }
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
    }
    if (c == EOF) return 0;
    size_t n = 0;
    buf[n++] = (char)c;
    while ((c = fgetc(fp)) != EOF) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '#') {
            if (c == '#') ungetc(c, fp);
            break;
        }
        if (n + 1 < buf_sz) buf[n++] = (char)c;
    }
    buf[n] = '\0';
    return 1;
}

static int studio_load_ppm_p6(const char* ppm_path, unsigned char** out_rgba, int* out_w, int* out_h) {
    FILE* fp = fopen(ppm_path, "rb");
    if (!fp) return 0;
    char tok[64];
    if (!studio_ppm_next_token(fp, tok, sizeof(tok)) || strcmp(tok, "P6") != 0) {
        fclose(fp);
        return 0;
    }
    if (!studio_ppm_next_token(fp, tok, sizeof(tok))) { fclose(fp); return 0; }
    int w = atoi(tok);
    if (!studio_ppm_next_token(fp, tok, sizeof(tok))) { fclose(fp); return 0; }
    int h = atoi(tok);
    if (!studio_ppm_next_token(fp, tok, sizeof(tok))) { fclose(fp); return 0; }
    int maxv = atoi(tok);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || maxv <= 0 || maxv > 255) {
        fclose(fp);
        return 0;
    }
    size_t rgb_sz = (size_t)w * (size_t)h * 3u;
    size_t rgba_sz = (size_t)w * (size_t)h * 4u;
    unsigned char* rgb = (unsigned char*)malloc(rgb_sz);
    unsigned char* rgba = (unsigned char*)malloc(rgba_sz);
    if (!rgb || !rgba) {
        free(rgb);
        free(rgba);
        fclose(fp);
        return 0;
    }
    if (fread(rgb, 1, rgb_sz, fp) != rgb_sz) {
        free(rgb);
        free(rgba);
        fclose(fp);
        return 0;
    }
    fclose(fp);
    size_t px_count = (size_t)w * (size_t)h;
    for (size_t i = 0; i < px_count; i++) {
        rgba[i * 4 + 0] = (maxv == 255) ? rgb[i * 3 + 0] : (unsigned char)((rgb[i * 3 + 0] * 255) / maxv);
        rgba[i * 4 + 1] = (maxv == 255) ? rgb[i * 3 + 1] : (unsigned char)((rgb[i * 3 + 1] * 255) / maxv);
        rgba[i * 4 + 2] = (maxv == 255) ? rgb[i * 3 + 2] : (unsigned char)((rgb[i * 3 + 2] * 255) / maxv);
        rgba[i * 4 + 3] = 255;
    }
    free(rgb);
    *out_rgba = rgba;
    *out_w = w;
    *out_h = h;
    return 1;
}

static int studio_run_cmd_pumping(const char* cmd, int timeout_ms) {
    if (!cmd || !*cmd) return -1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        execl("/bin/sh", "sh", "-c", cmd, (char*)NULL);
        _exit(127);
    }
    int elapsed = 0;
    int status = 0;
    struct timespec ts = { 0, 10000000L }; /* 10ms */
    while (1) {
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid) {
            return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        }
        if (r < 0) return -1;
        if (g_studio_win.handle) {
            glfwPollEvents();
            if (glfwWindowShouldClose(g_studio_win.handle)) {
                kill(pid, SIGTERM);
                waitpid(pid, NULL, 0);
                return -1;
            }
        }
        if (timeout_ms > 0 && elapsed >= timeout_ms) {
            kill(pid, SIGKILL);
            waitpid(pid, NULL, 0);
            return -1;
        }
        nanosleep(&ts, NULL);
        elapsed += 10;
    }
}

int phx_studio_disp_pick_image(char* out_path, size_t out_sz) {
    if (!out_path || out_sz == 0) return -1;
    out_path[0] = '\0';
    const char* cmd = NULL;
    if (system("command -v zenity >/dev/null 2>&1") == 0) {
        cmd = "zenity --file-selection --title='Choisir une image de fond d ecran' --file-filter='Images | *.png *.jpg *.jpeg *.webp *.bmp *.ppm' 2>/dev/null";
    } else if (system("command -v kdialog >/dev/null 2>&1") == 0) {
        cmd = "kdialog --getopenfilename . '*.png *.jpg *.jpeg *.webp *.bmp *.ppm|Images' 2>/dev/null";
    }
    if (!cmd) return -1;

    int pfd[2];
    if (pipe(pfd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return -1;
    }
    if (pid == 0) {
        close(pfd[0]);
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        execl("/bin/sh", "sh", "-c", cmd, (char*)NULL);
        _exit(127);
    }
    close(pfd[1]);
    int flags = fcntl(pfd[0], F_GETFL, 0);
    if (flags >= 0) fcntl(pfd[0], F_SETFL, flags | O_NONBLOCK);

    size_t total = 0;
    int status = 0;
    struct timespec ts = { 0, 16000000L }; /* 16ms */
    while (1) {
        char buf[256];
        ssize_t n = read(pfd[0], buf, sizeof(buf));
        while (n > 0) {
            size_t avail = (out_sz - 1 > total) ? (out_sz - 1 - total) : 0;
            size_t cp = ((size_t)n < avail) ? (size_t)n : avail;
            if (cp > 0) {
                memcpy(out_path + total, buf, cp);
                total += cp;
            }
            n = read(pfd[0], buf, sizeof(buf));
        }
        out_path[total] = '\0';

        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid || r < 0) break;

        if (g_studio_win.handle) {
            glfwPollEvents();
            if (glfwWindowShouldClose(g_studio_win.handle)) {
                kill(pid, SIGTERM);
                waitpid(pid, NULL, 0);
                out_path[0] = '\0';
                break;
            }
        }
        nanosleep(&ts, NULL);
    }
    /* Drain any remaining bytes after child exit */
    while (1) {
        char buf[256];
        ssize_t n = read(pfd[0], buf, sizeof(buf));
        if (n <= 0) break;
        size_t avail = (out_sz - 1 > total) ? (out_sz - 1 - total) : 0;
        size_t cp = ((size_t)n < avail) ? (size_t)n : avail;
        if (cp > 0) {
            memcpy(out_path + total, buf, cp);
            total += cp;
        }
    }
    out_path[total] = '\0';
    close(pfd[0]);

    size_t len = strlen(out_path);
    while (len > 0 && (out_path[len - 1] == '\n' || out_path[len - 1] == '\r')) {
        out_path[--len] = '\0';
    }
    g_studio_clicked = 0;
    g_studio_last_clicked = 0;
    return out_path[0] != '\0' ? 0 : -1;
}

static void studio_downscale_rgba(unsigned char** io_rgba, int* io_w, int* io_h, int max_w, int max_h) {
    if (!io_rgba || !*io_rgba || !io_w || !io_h) return;
    int sw = *io_w, sh = *io_h;
    if (sw <= 0 || sh <= 0 || (sw <= max_w && sh <= max_h)) return;
    double sx = (double)max_w / (double)sw;
    double sy = (double)max_h / (double)sh;
    double scale = (sx < sy) ? sx : sy;
    int dw = (int)(sw * scale);
    int dh = (int)(sh * scale);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    unsigned char* dst = (unsigned char*)malloc((size_t)dw * (size_t)dh * 4u);
    if (!dst) return;
    for (int y = 0; y < dh; y++) {
        int src_y = (int)(((long long)y * (long long)sh) / (long long)dh);
        if (src_y >= sh) src_y = sh - 1;
        for (int x = 0; x < dw; x++) {
            int src_x = (int)(((long long)x * (long long)sw) / (long long)dw);
            if (src_x >= sw) src_x = sw - 1;
            size_t di = ((size_t)y * (size_t)dw + (size_t)x) * 4u;
            size_t si = ((size_t)src_y * (size_t)sw + (size_t)src_x) * 4u;
            dst[di + 0] = (*io_rgba)[si + 0];
            dst[di + 1] = (*io_rgba)[si + 1];
            dst[di + 2] = (*io_rgba)[si + 2];
            dst[di + 3] = (*io_rgba)[si + 3];
        }
    }
    free(*io_rgba);
    *io_rgba = dst;
    *io_w = dw;
    *io_h = dh;
}

int phx_studio_disp_load_wallpaper_max(const char* path, int max_w, int max_h) {
    if (!path || !*path || access(path, R_OK) != 0) return 0;
    if (max_w <= 0) max_w = 2560;
    if (max_h <= 0) max_h = 1440;
    unsigned char* rgba = NULL;
    int w = 0, h = 0;

    if (!studio_load_ppm_p6(path, &rgba, &w, &h)) {
        char tmp_ppm[256];
        snprintf(tmp_ppm, sizeof(tmp_ppm), "/tmp/phx_wallpaper_%d.ppm", (int)getpid());
        char q_src[1100];
        char q_dst[320];
        studio_shell_quote(path, q_src, sizeof(q_src));
        studio_shell_quote(tmp_ppm, q_dst, sizeof(q_dst));

        char cmd[1800];
        int ok = 0;
        if (system("command -v ffmpeg >/dev/null 2>&1") == 0) {
            snprintf(cmd, sizeof(cmd),
                     "ffmpeg -nostdin -y -v error -i %s -vf \"scale='min(%d,iw)':'min(%d,ih)':force_original_aspect_ratio=decrease\" -frames:v 1 -f image2 -vcodec ppm %s 2>/dev/null",
                     q_src, max_w, max_h, q_dst);
            if (studio_run_cmd_pumping(cmd, 15000) == 0) ok = studio_load_ppm_p6(tmp_ppm, &rgba, &w, &h);
        }
        if (!ok && system("command -v convert >/dev/null 2>&1") == 0) {
            snprintf(cmd, sizeof(cmd), "convert %s'[0]' -resize %dx%d'>' ppm:%s 2>/dev/null",
                     q_src, max_w, max_h, q_dst);
            if (studio_run_cmd_pumping(cmd, 15000) == 0) ok = studio_load_ppm_p6(tmp_ppm, &rgba, &w, &h);
        }
        unlink(tmp_ppm);
        if (!ok) return 0;
    } else {
        studio_downscale_rgba(&rgba, &w, &h, max_w, max_h);
    }

    free(g_studio_bg_rgba);
    g_studio_bg_rgba = rgba;
    g_studio_bg_w = w;
    g_studio_bg_h = h;
    g_studio_bg_tex_dirty = 1;
    snprintf(g_studio_bg_path, sizeof(g_studio_bg_path), "%s", path);
    return 1;
}

int phx_studio_disp_load_wallpaper(const char* path) {
    return phx_studio_disp_load_wallpaper_max(path, 2560, 1440);
}

int phx_studio_disp_wallpaper_width(void) {
    return g_studio_bg_w;
}

int phx_studio_disp_wallpaper_height(void) {
    return g_studio_bg_h;
}

int phx_studio_disp_draw_wallpaper(int x, int y, int w, int h) {
    if (!g_studio_bg_rgba || g_studio_bg_w <= 0 || g_studio_bg_h <= 0) return 0;
    if (!g_studio_win.handle) return 1;
    int dst_w = (w > 0) ? w : g_studio_width;
    int dst_h = (h > 0) ? h : g_studio_height;
    if (dst_w <= 0 || dst_h <= 0) return 0;

    if (g_studio_bg_tex == 0) {
        glGenTextures(1, &g_studio_bg_tex);
        g_studio_bg_tex_dirty = 1;
    }
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_studio_bg_tex);
    if (g_studio_bg_tex_dirty) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, g_studio_bg_w, g_studio_bg_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, g_studio_bg_rgba);
        g_studio_bg_tex_dirty = 0;
    }
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f); glVertex2f((float)x, (float)y);
    glTexCoord2f(1.0f, 0.0f); glVertex2f((float)(x + dst_w), (float)y);
    glTexCoord2f(1.0f, 1.0f); glVertex2f((float)(x + dst_w), (float)(y + dst_h));
    glTexCoord2f(0.0f, 1.0f); glVertex2f((float)x, (float)(y + dst_h));
    glEnd();
    glDisable(GL_TEXTURE_2D);
    return 1;
}

const char* phx_studio_disp_wallpaper_path(void) {
    return g_studio_bg_path;
}

int phx_studio_disp_clear_wallpaper(void) {
    free(g_studio_bg_rgba);
    g_studio_bg_rgba = NULL;
    g_studio_bg_w = 0;
    g_studio_bg_h = 0;
    g_studio_bg_tex_dirty = 0;
    g_studio_bg_path[0] = '\0';
    if (g_studio_bg_tex && g_studio_win.handle) {
        glDeleteTextures(1, &g_studio_bg_tex);
        g_studio_bg_tex = 0;
    }
    return 1;
}

void phx_studio_disp_close(void) {
    if (g_studio_blit_tex) {
        glDeleteTextures(1, &g_studio_blit_tex);
        g_studio_blit_tex = 0;
    }
    phx_studio_disp_clear_wallpaper();
    if (g_studio_win.handle) {
        if (g_studio_win.font_ready) {
            glDeleteTextures(1, &g_studio_win.font_ui_tex);
            glDeleteTextures(1, &g_studio_win.font_code_tex);
            g_studio_win.font_ready = 0;
        }
        glfwDestroyWindow(g_studio_win.handle);
        g_studio_win.handle = NULL;
    }
}
