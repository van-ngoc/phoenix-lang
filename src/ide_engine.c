// src/ide_engine.c — Implémentation du socle déterministe IDE moderne (Indexation AST/Merkle, LSP, RRF, Git, Terminal, DAP)
#define _POSIX_C_SOURCE 200809L
#include "ide_engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include "parser.h"
#include "semantic.h"
#include "symbols.h"

static uint64_t fnv1a_hash(const unsigned char* data, size_t len) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)data[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static void str_lower(const char* src, char* dst, size_t dst_sz) {
    size_t i = 0;
    for (; src && src[i] && i + 1 < dst_sz; i++) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = '\0';
}

static int is_indexable_source(const char* name) {
    if (!name || name[0] == '.') return 0;
    size_t n = strlen(name);
    return (n > 4 && strcmp(name + n - 4, ".phx") == 0) ||
           (n > 2 && strcmp(name + n - 2, ".c") == 0) ||
           (n > 2 && strcmp(name + n - 2, ".h") == 0) ||
           (n > 3 && strcmp(name + n - 3, ".sh") == 0) ||
           (n > 3 && strcmp(name + n - 3, ".md") == 0);
}

static int is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '.';
}

static void extract_first_ident(const char* s, char* out, size_t out_sz) {
    while (*s && (*s == ' ' || *s == '\t')) s++;
    size_t j = 0;
    while (*s && is_ident_char(*s) && j + 1 < out_sz) {
        out[j++] = *s++;
    }
    out[j] = '\0';
}

static int match_decl_keyword(const char* trimmed, const char** kind_out, const char** rest_out) {
    static const struct { const char* kw; size_t len; const char* kind; } decls[] = {
        { "function ",  9, "function" },
        { "fn ",        3, "fn" },
        { "process ",   8, "process" },
        { "module ",    7, "module" },
        { "class ",     6, "class" },
        { "view ",      5, "view" },
        { "component ",10, "component" },
        { "config ",    7, "config" },
        { "type ",      5, "type" },
        { "struct ",    7, "struct" },
    };
    for (size_t i = 0; i < sizeof(decls) / sizeof(decls[0]); i++) {
        if (strncmp(trimmed, decls[i].kw, decls[i].len) == 0) {
            *kind_out = decls[i].kind;
            *rest_out = trimmed + decls[i].len;
            return 1;
        }
    }
    return 0;
}

static void remove_file_entries(PhxIdeEngine* eng, const char* path) {
    int w = 0;
    for (int i = 0; i < eng->symbol_count; i++) {
        if (strcmp(eng->symbols[i].file, path) != 0) {
            if (w != i) eng->symbols[w] = eng->symbols[i];
            w++;
        }
    }
    eng->symbol_count = w;

    w = 0;
    for (int i = 0; i < eng->chunk_count; i++) {
        if (strcmp(eng->chunks[i].file, path) != 0) {
            if (w != i) eng->chunks[w] = eng->chunks[i];
            w++;
        }
    }
    eng->chunk_count = w;
}

static int index_single_file(PhxIdeEngine* eng, const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) return 0;

    char* lines[1024];
    int nlines = 0;
    char buf[512];
    char imports_acc[160] = "";

    while (fgets(buf, sizeof(buf), f) && nlines < 1024) {
        size_t l = strlen(buf);
        while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = '\0';
        lines[nlines] = strdup(buf);
        if (!lines[nlines]) break;

        const char* tr = lines[nlines];
        while (*tr == ' ' || *tr == '\t') tr++;
        if (strncmp(tr, "import ", 7) == 0 || strncmp(tr, "#include ", 9) == 0) {
            size_t il = strlen(imports_acc);
            if (il + strlen(tr) + 3 < sizeof(imports_acc)) {
                if (il > 0) strcat(imports_acc, "; ");
                strcat(imports_acc, tr);
            }
        }
        nlines++;
    }
    fclose(f);

    remove_file_entries(eng, path);

    int chunks_added = 0;
    for (int i = 0; i < nlines; i++) {
        const char* tr = lines[i];
        while (*tr == ' ' || *tr == '\t') tr++;
        const char* kind = NULL;
        const char* rest = NULL;
        if (!match_decl_keyword(tr, &kind, &rest)) continue;

        char sym_name[96] = "";
        extract_first_ident(rest, sym_name, sizeof(sym_name));
        if (sym_name[0] == '\0') continue;

        // Calculer la fin du bloc logique (brace-matching AST simplifié)
        int end_i = i;
        int depth = 0;
        int saw_brace = 0;
        for (int k = i; k < nlines && k < i + 60; k++) {
            for (const char* p = lines[k]; *p; p++) {
                if (*p == '{') { depth++; saw_brace = 1; }
                else if (*p == '}') { if (depth > 0) depth--; }
            }
            end_i = k;
            if (saw_brace && depth == 0) break;
            if (!saw_brace && k > i + 2) break;
        }

        if (eng->symbol_count < IDE_MAX_SYMBOLS) {
            IdeSymbol* sym = &eng->symbols[eng->symbol_count++];
            snprintf(sym->name, sizeof(sym->name), "%s", sym_name);
            snprintf(sym->kind, sizeof(sym->kind), "%s", kind);
            snprintf(sym->file, sizeof(sym->file), "%s", path);
            sym->line = i + 1;
            sym->end_line = end_i + 1;
            snprintf(sym->signature, sizeof(sym->signature), "%.155s", tr);
        }

        if (eng->chunk_count < IDE_MAX_CHUNKS) {
            IdeAstChunk* ch = &eng->chunks[eng->chunk_count++];
            snprintf(ch->file, sizeof(ch->file), "%s", path);
            snprintf(ch->symbol, sizeof(ch->symbol), "%s", sym_name);
            ch->start_line = i + 1;
            ch->end_line = end_i + 1;
            snprintf(ch->imports, sizeof(ch->imports), "%s", imports_acc);
            ch->snippet[0] = '\0';
            for (int k = i; k <= end_i; k++) {
                size_t cur_l = strlen(ch->snippet);
                if (cur_l + strlen(lines[k]) + 2 >= sizeof(ch->snippet)) break;
                strcat(ch->snippet, lines[k]);
                strcat(ch->snippet, "\n");
            }
            chunks_added++;
        }
    }

    // Si aucun bloc nommé (ex: fichier config ou script plat), créer un chunk global du fichier
    if (chunks_added == 0 && nlines > 0 && eng->chunk_count < IDE_MAX_CHUNKS) {
        IdeAstChunk* ch = &eng->chunks[eng->chunk_count++];
        snprintf(ch->file, sizeof(ch->file), "%s", path);
        snprintf(ch->symbol, sizeof(ch->symbol), "%s", path);
        ch->start_line = 1;
        ch->end_line = nlines;
        snprintf(ch->imports, sizeof(ch->imports), "%s", imports_acc);
        ch->snippet[0] = '\0';
        for (int k = 0; k < nlines; k++) {
            size_t cur_l = strlen(ch->snippet);
            if (cur_l + strlen(lines[k]) + 2 >= sizeof(ch->snippet)) break;
            strcat(ch->snippet, lines[k]);
            strcat(ch->snippet, "\n");
        }
    }

    for (int i = 0; i < nlines; i++) free(lines[i]);
    return nlines;
}

static uint64_t compute_file_merkle(const char* path, long* sz_out, time_t* mt_out) {
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    if (sz_out) *sz_out = (long)st.st_size;
    if (mt_out) *mt_out = st.st_mtime;

    FILE* f = fopen(path, "rb");
    if (!f) return (uint64_t)st.st_mtime ^ (uint64_t)st.st_size;
    unsigned char buf[4096];
    uint64_t h = 1469598103934665603ULL;
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        h ^= fnv1a_hash(buf, n);
        h *= 1099511628211ULL;
    }
    fclose(f);
    return h;
}

void ide_engine_init(PhxIdeEngine* eng) {
    if (!eng) return;
    memset(eng, 0, sizeof(PhxIdeEngine));
    ide_dap_initialize(&eng->dap);
    ide_term_push_line(eng, "[IDE] Moteur moderne initialise (AST/Merkle, LSP, RRF, Git, DAP, Shell).");
}

int ide_index_workspace_incremental(PhxIdeEngine* eng, const char* root_dir) {
    if (!eng) return 0;
    const char* dir_path = (root_dir && *root_dir) ? root_dir : ".";
    DIR* d = opendir(dir_path);
    if (!d) return 0;

    int updated = 0;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (!is_indexable_source(ent->d_name)) continue;

        long sz = 0;
        time_t mt = 0;
        uint64_t mh = compute_file_merkle(ent->d_name, &sz, &mt);
        if (mh == 0) continue;

        int existing = -1;
        for (int i = 0; i < eng->file_count; i++) {
            if (strcmp(eng->files[i].path, ent->d_name) == 0) {
                existing = i;
                break;
            }
        }
        if (existing >= 0 && eng->files[existing].merkle_hash == mh) {
            continue; // Inchangé selon l'arbre de Merkle -> skip incrémental
        }

        int nlines = index_single_file(eng, ent->d_name);
        if (existing < 0 && eng->file_count < IDE_MAX_INDEXED_FILES) {
            existing = eng->file_count++;
            snprintf(eng->files[existing].path, sizeof(eng->files[existing].path), "%.127s", ent->d_name);
        }
        if (existing >= 0) {
            eng->files[existing].merkle_hash = mh;
            eng->files[existing].file_size = sz;
            eng->files[existing].mtime = mt;
            eng->files[existing].line_count = nlines;
            updated++;
        }
    }
    closedir(d);

    // Recalculer le hash racine de l'arbre de Merkle du workspace
    uint64_t root_h = 1469598103934665603ULL;
    for (int i = 0; i < eng->file_count; i++) {
        root_h ^= eng->files[i].merkle_hash;
        root_h *= 1099511628211ULL;
    }
    eng->root_merkle_hash = root_h;
    return updated;
}

// ============================================================
// LSP DÉTERMINISTE : GO TO DEFINITION, AUTOCOMPLÉTION, RECHERCHE
// ============================================================

int ide_lsp_goto_definition(const PhxIdeEngine* eng, const char* symbol_name,
                            char* file_out, size_t file_sz, int* line_out) {
    if (!eng || !symbol_name || !*symbol_name) return 0;
    // 1. Correspondance exacte
    for (int i = 0; i < eng->symbol_count; i++) {
        if (strcmp(eng->symbols[i].name, symbol_name) == 0) {
            snprintf(file_out, file_sz, "%s", eng->symbols[i].file);
            if (line_out) *line_out = eng->symbols[i].line;
            return 1;
        }
    }
    // 2. Suffixe qualifié (ex: "Workspace.build_view" -> "build_view")
    const char* dot = strrchr(symbol_name, '.');
    if (dot && *(dot + 1)) {
        for (int i = 0; i < eng->symbol_count; i++) {
            if (strcmp(eng->symbols[i].name, dot + 1) == 0) {
                snprintf(file_out, file_sz, "%s", eng->symbols[i].file);
                if (line_out) *line_out = eng->symbols[i].line;
                return 1;
            }
        }
    }
    return 0;
}

int ide_lsp_complete(const PhxIdeEngine* eng, const char* prefix,
                     char results[][96], char details[][96], int max_results) {
    if (!eng || max_results <= 0) return 0;
    char low_pref[96];
    str_lower(prefix ? prefix : "", low_pref, sizeof(low_pref));
    size_t plen = strlen(low_pref);

    int count = 0;
    // 1. Symboles indexés du workspace (prioritaires)
    for (int i = 0; i < eng->symbol_count && count < max_results; i++) {
        char low_name[96];
        str_lower(eng->symbols[i].name, low_name, sizeof(low_name));
        if (plen == 0 || strncmp(low_name, low_pref, plen) == 0 || strstr(low_name, low_pref) != NULL) {
            int dup = 0;
            for (int k = 0; k < count; k++) {
                if (strcmp(results[k], eng->symbols[i].name) == 0) { dup = 1; break; }
            }
            if (dup) continue;
            snprintf(results[count], 96, "%s", eng->symbols[i].name);
            snprintf(details[count], 96, "%s (%s:%d)", eng->symbols[i].kind, eng->symbols[i].file, eng->symbols[i].line);
            count++;
        }
    }

    // 2. Primitives Phoenix & Stdlib
    static const struct { const char* name; const char* detail; } builtins[] = {
        { "Window.create",           "fn(title, w, h) -> Window" },
        { "GPU.set_device",          "fn(device)" },
        { "GPU.alloc_memory",        "fn(size)" },
        { "GPU.get_usage",           "fn() -> percent" },
        { "Hardware.get_gpu_temp",   "fn() -> Celsius" },
        { "Model.search",            "fn(query, format) -> String" },
        { "Model.load",              "fn(name) -> bool" },
        { "Model.delete",            "fn(name) -> bool" },
        { "Model.get_local",         "fn() -> List" },
        { "AI.Download",             "fn(source, format) -> bool" },
        { "Inference.run",           "fn(prompt) -> String" },
        { "Backup.create_snapshot",  "fn() -> String" },
        { "System.execute",          "fn(cmd, async)" },
        { "File.write_executable",   "fn(path, binary)" },
        { "function ",               "keyword: declaration" },
        { "module ",                 "keyword: module" },
        { "process ",                "keyword: process" },
        { "component ",              "keyword: UI component" },
        { "import ",                 "keyword: import" },
    };
    for (size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]) && count < max_results; i++) {
        char low_b[96];
        str_lower(builtins[i].name, low_b, sizeof(low_b));
        if (plen == 0 || strncmp(low_b, low_pref, plen) == 0 || strstr(low_b, low_pref) != NULL) {
            snprintf(results[count], 96, "%s", builtins[i].name);
            snprintf(details[count], 96, "%s", builtins[i].detail);
            count++;
        }
    }
    return count;
}

int ide_search_workspace(PhxIdeEngine* eng, const char* query) {
    if (!eng || !query || !*query) {
        if (eng) eng->search_hit_count = 0;
        return 0;
    }
    char low_q[128];
    str_lower(query, low_q, sizeof(low_q));
    eng->search_hit_count = 0;

    for (int fidx = 0; fidx < eng->file_count && eng->search_hit_count < IDE_MAX_SEARCH_HITS; fidx++) {
        FILE* f = fopen(eng->files[fidx].path, "r");
        if (!f) continue;
        char line[512];
        int lnum = 0;
        while (fgets(line, sizeof(line), f) && eng->search_hit_count < IDE_MAX_SEARCH_HITS) {
            lnum++;
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
            char low_l[512];
            str_lower(line, low_l, sizeof(low_l));
            if (strstr(low_l, low_q) != NULL) {
                IdeSearchHit* h = &eng->search_hits[eng->search_hit_count++];
                snprintf(h->file, sizeof(h->file), "%s", eng->files[fidx].path);
                h->line = lnum;
                const char* tr = line;
                while (*tr == ' ' || *tr == '\t') tr++;
                snprintf(h->text, sizeof(h->text), "%.175s", tr);
                h->score = 1.0f;
            }
        }
        fclose(f);
    }
    return eng->search_hit_count;
}

// ============================================================
// PIPELINE CONTEXTE IA : BM25 + TRIGRAMMES + RRF + BUDGET TOKENS
// ============================================================

static float score_bm25_chunk(const char* query_low, const char* text_low) {
    float score = 0.0f;
    const char* p = query_low;
    while (*p) {
        while (*p && !isalnum((unsigned char)*p) && *p != '_') p++;
        if (!*p) break;
        char tok[48];
        size_t j = 0;
        while (*p && (isalnum((unsigned char)*p) || *p == '_') && j + 1 < sizeof(tok)) {
            tok[j++] = *p++;
        }
        tok[j] = '\0';
        if (j < 2) continue;

        int tf = 0;
        const char* scan = text_low;
        while ((scan = strstr(scan, tok)) != NULL) {
            tf++;
            scan += j;
            if (tf >= 6) break;
        }
        if (tf > 0) {
            // BM25 simplifié : saturation k1=1.2
            score += ((float)tf * 2.2f) / ((float)tf + 1.2f);
        }
    }
    return score;
}

static float score_trigram_semantic(const char* query_low, const char* text_low) {
    size_t qlen = strlen(query_low);
    if (qlen < 3) return 0.0f;
    int total = 0;
    int matched = 0;
    for (size_t i = 0; i + 3 <= qlen && total < 48; i++) {
        if (query_low[i] == ' ' || query_low[i + 1] == ' ' || query_low[i + 2] == ' ') continue;
        char tri[4] = { query_low[i], query_low[i + 1], query_low[i + 2], '\0' };
        total++;
        if (strstr(text_low, tri) != NULL) matched++;
    }
    return (total > 0) ? ((float)matched / (float)total) : 0.0f;
}

typedef struct {
    int idx;
    float lex_score;
    float sem_score;
    float rrf_score;
} RankedChunk;

static int cmp_lex(const void* a, const void* b) {
    float da = ((const RankedChunk*)a)->lex_score;
    float db = ((const RankedChunk*)b)->lex_score;
    return (db > da) ? 1 : (db < da ? -1 : 0);
}

static int cmp_sem(const void* a, const void* b) {
    float da = ((const RankedChunk*)a)->sem_score;
    float db = ((const RankedChunk*)b)->sem_score;
    return (db > da) ? 1 : (db < da ? -1 : 0);
}

static int cmp_rrf(const void* a, const void* b) {
    float da = ((const RankedChunk*)a)->rrf_score;
    float db = ((const RankedChunk*)b)->rrf_score;
    return (db > da) ? 1 : (db < da ? -1 : 0);
}

void ide_assemble_ai_context(const PhxIdeEngine* eng,
                             const char* user_prompt,
                             const char* active_file,
                             char* const* active_lines,
                             int active_line_count,
                             int cursor_line,
                             const char* active_diagnostic,
                             char* system_out, size_t system_sz,
                             char* prompt_out, size_t prompt_sz) {
    // 1. Préfixe STATIQUE (optimisation KV-Cache) : Rôle + Outils + Repo Map (signatures)
    if (system_out && system_sz > 0) {
        snprintf(system_out, system_sz,
                 "Tu es l'assistant IA de Phoenix Code IDE. Reponds de facon concise et precise en francais. "
                 "Outils disponibles si besoin: [TOOL:read_file <fichier>], [TOOL:search <motif>], [TOOL:git_diff].\n"
                 "Repo Map (%d fichiers, %d symboles): ",
                 eng ? eng->file_count : 0, eng ? eng->symbol_count : 0);
        if (eng) {
            for (int i = 0; i < eng->symbol_count && i < 16; i++) {
                size_t cur = strlen(system_out);
                if (cur + 96 >= system_sz) break;
                char item[96];
                snprintf(item, sizeof(item), "%s:%s(%d) ", eng->symbols[i].file, eng->symbols[i].name, eng->symbols[i].line);
                if (cur + strlen(item) + 1 < system_sz) strcat(system_out, item);
            }
        }
    }

    if (!prompt_out || prompt_sz == 0) return;
    prompt_out[0] = '\0';

    // 2. Contexte immédiat (priorité maximale) : fichier actif autour du curseur
    if (active_file && *active_file && active_lines && active_line_count > 0) {
        char hdr[160];
        snprintf(hdr, sizeof(hdr), "[FICHIER ACTIF: %s (ligne %d/%d)]\n",
                 active_file, cursor_line + 1, active_line_count);
        strncat(prompt_out, hdr, prompt_sz - strlen(prompt_out) - 1);

        int start = cursor_line - 6;
        if (start < 0) start = 0;
        int end = cursor_line + 8;
        if (end >= active_line_count) end = active_line_count - 1;
        for (int i = start; i <= end; i++) {
            char row[200];
            snprintf(row, sizeof(row), "%d: %.160s\n", i + 1, active_lines[i] ? active_lines[i] : "");
            if (strlen(prompt_out) + strlen(row) + 320 >= prompt_sz) break;
            strcat(prompt_out, row);
        }
    }

    // 3. Diagnostics actifs + Git status bref
    if (active_diagnostic && *active_diagnostic) {
        char diag[220];
        snprintf(diag, sizeof(diag), "[DIAGNOSTIC]: %.180s\n", active_diagnostic);
        if (strlen(prompt_out) + strlen(diag) + 260 < prompt_sz) strcat(prompt_out, diag);
    }
    if (eng && eng->git.is_repo && eng->git.summary[0] != '\0') {
        char gs[220];
        snprintf(gs, sizeof(gs), "[GIT]: %.180s\n", eng->git.summary);
        if (strlen(prompt_out) + strlen(gs) + 260 < prompt_sz) strcat(prompt_out, gs);
    }

    // 4. Récupération hybride (BM25 + Trigrammes + RRF) sur les chunks AST du workspace
    if (eng && eng->chunk_count > 0 && user_prompt && *user_prompt) {
        char low_q[256];
        str_lower(user_prompt, low_q, sizeof(low_q));

        RankedChunk ranked[IDE_MAX_CHUNKS];
        int rc = eng->chunk_count;
        if (rc > IDE_MAX_CHUNKS) rc = IDE_MAX_CHUNKS;

        for (int i = 0; i < rc; i++) {
            char low_c[640];
            snprintf(low_c, sizeof(low_c), "%s %s %s", eng->chunks[i].file, eng->chunks[i].symbol, eng->chunks[i].snippet);
            for (char* p = low_c; *p; p++) *p = (char)tolower((unsigned char)*p);

            ranked[i].idx = i;
            ranked[i].lex_score = score_bm25_chunk(low_q, low_c);
            ranked[i].sem_score = score_trigram_semantic(low_q, low_c);
            // Boost explicite si @fichier mentionné dans la requête
            char at_pat[140];
            snprintf(at_pat, sizeof(at_pat), "@%s", eng->chunks[i].file);
            for (char* p = at_pat; *p; p++) *p = (char)tolower((unsigned char)*p);
            if (strstr(low_q, at_pat) != NULL) {
                ranked[i].lex_score += 20.0f;
            }
            ranked[i].rrf_score = 0.0f;
        }

        // Fusion Reciprocal Rank Fusion (RRF, k=60)
        qsort(ranked, (size_t)rc, sizeof(RankedChunk), cmp_lex);
        for (int r = 0; r < rc; r++) {
            if (ranked[r].lex_score > 0.0f) ranked[r].rrf_score += 1.0f / (60.0f + (float)(r + 1));
        }
        qsort(ranked, (size_t)rc, sizeof(RankedChunk), cmp_sem);
        for (int r = 0; r < rc; r++) {
            if (ranked[r].sem_score > 0.15f) ranked[r].rrf_score += 1.0f / (60.0f + (float)(r + 1));
        }
        qsort(ranked, (size_t)rc, sizeof(RankedChunk), cmp_rrf);

        int injected = 0;
        for (int r = 0; r < rc && injected < 2; r++) {
            if (ranked[r].rrf_score <= 0.0f) break;
            const IdeAstChunk* ch = &eng->chunks[ranked[r].idx];
            if (active_file && strcmp(ch->file, active_file) == 0) continue;
            char blk[320];
            snprintf(blk, sizeof(blk), "[CTX RRF %s:%d-%d (%s)]\n%.220s\n",
                     ch->file, ch->start_line, ch->end_line, ch->symbol, ch->snippet);
            if (strlen(prompt_out) + strlen(blk) + 180 >= prompt_sz) break;
            strcat(prompt_out, blk);
            injected++;
        }
    }

    // 5. Demande utilisateur finale (partie la plus dynamique en fin de prompt)
    char tail[280];
    snprintf(tail, sizeof(tail), "\n[QUESTION]: %.220s", user_prompt ? user_prompt : "");
    if (strlen(prompt_out) + strlen(tail) < prompt_sz) {
        strcat(prompt_out, tail);
    }
}

int ide_try_execute_agent_tool(PhxIdeEngine* eng, const char* ai_reply, char* tool_out, size_t tool_out_sz) {
    if (!eng || !ai_reply || !tool_out || tool_out_sz == 0) return 0;
    const char* p = strstr(ai_reply, "[TOOL:");
    if (!p) return 0;
    p += 6;
    char spec[160] = "";
    size_t j = 0;
    while (*p && *p != ']' && j + 1 < sizeof(spec)) spec[j++] = *p++;
    spec[j] = '\0';

    if (strncmp(spec, "read_file ", 10) == 0) {
        const char* path = spec + 10;
        if (strstr(path, "..") != NULL) return 0;
        FILE* f = fopen(path, "r");
        if (!f) {
            snprintf(tool_out, tool_out_sz, "[OUTIL read_file] Fichier introuvable: %s", path);
            return 1;
        }
        char buf[420] = "";
        size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        buf[n] = '\0';
        fclose(f);
        snprintf(tool_out, tool_out_sz, "[OUTIL read_file %s]\n%s", path, buf);
        return 1;
    }
    if (strncmp(spec, "search ", 7) == 0) {
        int hits = ide_search_workspace(eng, spec + 7);
        snprintf(tool_out, tool_out_sz, "[OUTIL search '%s']: %d resultat(s)", spec + 7, hits);
        for (int i = 0; i < hits && i < 4; i++) {
            char row[140];
            snprintf(row, sizeof(row), "\n%s:%d %s", eng->search_hits[i].file, eng->search_hits[i].line, eng->search_hits[i].text);
            if (strlen(tool_out) + strlen(row) + 1 < tool_out_sz) strcat(tool_out, row);
        }
        return 1;
    }
    if (strcmp(spec, "git_diff") == 0) {
        ide_git_refresh(eng);
        snprintf(tool_out, tool_out_sz, "[OUTIL git_diff] %s (%d lignes)", eng->git.summary, eng->git.diff_count);
        for (int i = 0; i < eng->git.diff_count && i < 6; i++) {
            if (strlen(tool_out) + strlen(eng->git.diff_lines[i]) + 2 < tool_out_sz) {
                strcat(tool_out, "\n");
                strcat(tool_out, eng->git.diff_lines[i]);
            }
        }
        return 1;
    }
    return 0;
}

// ============================================================
// GIT VCS RÉEL (status, diff, stage)
// ============================================================

void ide_git_refresh(PhxIdeEngine* eng) {
    if (!eng) return;
    memset(&eng->git, 0, sizeof(eng->git));

    FILE* fp = popen("git rev-parse --abbrev-ref HEAD 2>/dev/null", "r");
    if (!fp) {
        snprintf(eng->git.summary, sizeof(eng->git.summary), "Git indisponible.");
        return;
    }
    char br[96] = "";
    if (fgets(br, sizeof(br), fp)) {
        size_t l = strlen(br);
        while (l > 0 && (br[l - 1] == '\n' || br[l - 1] == '\r')) br[--l] = '\0';
    }
    int rc = pclose(fp);
    if (rc != 0 || br[0] == '\0') {
        eng->git.is_repo = 0;
        snprintf(eng->git.summary, sizeof(eng->git.summary), "Aucun depot Git dans ce dossier (tapez 'git init' dans le Terminal).");
        return;
    }
    eng->git.is_repo = 1;
    snprintf(eng->git.branch, sizeof(eng->git.branch), "%s", br);

    FILE* sf = popen("git status --short 2>/dev/null", "r");
    if (sf) {
        char line[256];
        while (fgets(line, sizeof(line), sf) && eng->git.status_count < IDE_MAX_GIT_LINES) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
            if (l > 0) {
                snprintf(eng->git.status_lines[eng->git.status_count++], 180, "%.175s", line);
            }
        }
        pclose(sf);
    }

    FILE* df = popen("git diff --no-color -U1 2>/dev/null", "r");
    if (df) {
        char line[256];
        while (fgets(line, sizeof(line), df) && eng->git.diff_count < IDE_MAX_GIT_LINES) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
            snprintf(eng->git.diff_lines[eng->git.diff_count++], 180, "%.175s", line);
        }
        pclose(df);
    }

    snprintf(eng->git.summary, sizeof(eng->git.summary),
             "Branche: %s | %d fichier(s) modifie(s) | %d ligne(s) de diff",
             eng->git.branch, eng->git.status_count, eng->git.diff_count);
}

int ide_git_stage_file(PhxIdeEngine* eng, const char* filename, char* status_out, size_t status_sz) {
    if (!eng || !filename || !*filename) return -1;
    for (const char* p = filename; *p; p++) {
        if (*p == '\'' || *p == ';' || *p == '&' || *p == '|' || *p == '`' || *p == '$') return -1;
    }
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "git add '%s' 2>&1", filename);
    int rc = system(cmd);
    ide_git_refresh(eng);
    if (status_out && status_sz > 0) {
        snprintf(status_out, status_sz, rc == 0 ? "[GIT] Staged (git add) : %s" : "[GIT] Echec git add : %s", filename);
    }
    return rc == 0 ? 0 : -1;
}

// ============================================================
// TERMINAL SHELL INTÉGRÉ RÉEL
// ============================================================

void ide_term_push_line(PhxIdeEngine* eng, const char* line) {
    if (!eng || !line) return;
    if (eng->term_line_count >= IDE_MAX_TERM_LINES) {
        memmove(&eng->term_lines[0], &eng->term_lines[1], sizeof(eng->term_lines[0]) * (IDE_MAX_TERM_LINES - 1));
        eng->term_line_count = IDE_MAX_TERM_LINES - 1;
    }
    snprintf(eng->term_lines[eng->term_line_count++], 200, "%.195s", line);
}

int ide_term_exec_command(PhxIdeEngine* eng, const char* cmd) {
    if (!eng || !cmd || !*cmd) return -1;
    char prompt_line[220];
    snprintf(prompt_line, sizeof(prompt_line), "$ %.190s", cmd);
    ide_term_push_line(eng, prompt_line);

    char wrapped[512];
    snprintf(wrapped, sizeof(wrapped), "(%s) 2>&1", cmd);
    FILE* fp = popen(wrapped, "r");
    if (!fp) {
        ide_term_push_line(eng, "[SHELL] Impossible d'executer la commande.");
        return -1;
    }
    char line[256];
    int lines_read = 0;
    while (fgets(line, sizeof(line), fp) && lines_read < 32) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
        ide_term_push_line(eng, line);
        lines_read++;
    }
    int rc = pclose(fp);
    if (lines_read == 0) {
        char done_msg[64];
        snprintf(done_msg, sizeof(done_msg), "[exit %d]", rc == 0 ? 0 : 1);
        ide_term_push_line(eng, done_msg);
    }
    return rc == 0 ? 0 : -1;
}

// ============================================================
// DAP (DEBUG ADAPTER PROTOCOL : CAPABILITIES, BREAKPOINTS, STEPPING)
// ============================================================

void ide_dap_initialize(IdeDapState* dap) {
    if (!dap) return;
    memset(dap, 0, sizeof(IdeDapState));
    dap->initialized = 1;
    dap->cap_conditional_bp = 1;
    dap->cap_evaluate_hover = 1;
    dap->cap_set_variable = 1;
    dap->cap_step_back = 0;
    snprintf(dap->last_event, sizeof(dap->last_event),
             "[DAP] initialize OK (capabilities: breakpoints, stepIn/next, stackTrace, scopes/variables)");
}

int ide_dap_has_breakpoint(const IdeDapState* dap, const char* file, int line_1based) {
    if (!dap || !file) return 0;
    for (int i = 0; i < dap->bp_count; i++) {
        if (dap->breakpoints[i].enabled &&
            dap->breakpoints[i].line == line_1based &&
            strcmp(dap->breakpoints[i].file, file) == 0) {
            return 1;
        }
    }
    return 0;
}

int ide_dap_toggle_breakpoint(IdeDapState* dap, const char* file, int line_1based) {
    if (!dap || !file || line_1based <= 0) return 0;
    for (int i = 0; i < dap->bp_count; i++) {
        if (dap->breakpoints[i].line == line_1based && strcmp(dap->breakpoints[i].file, file) == 0) {
            for (int k = i; k < dap->bp_count - 1; k++) dap->breakpoints[k] = dap->breakpoints[k + 1];
            dap->bp_count--;
            snprintf(dap->last_event, sizeof(dap->last_event), "[DAP] Breakpoint retire : %s:%d", file, line_1based);
            return 0;
        }
    }
    if (dap->bp_count < IDE_MAX_BREAKPOINTS) {
        IdeBreakpoint* bp = &dap->breakpoints[dap->bp_count++];
        snprintf(bp->file, sizeof(bp->file), "%s", file);
        bp->line = line_1based;
        bp->enabled = 1;
        bp->hit_count = 0;
        snprintf(dap->last_event, sizeof(dap->last_event), "[DAP] setBreakpoints : %s:%d", file, line_1based);
        return 1;
    }
    return 0;
}

static void dap_refresh_frames_and_vars(PhxIdeEngine* eng, char* const* lines, int line_count) {
    IdeDapState* dap = &eng->dap;
    dap->frame_count = 0;
    dap->var_count = 0;

    // 1. Reconstruire la pile d'appels (stackTrace) depuis les symboles contenant current_line
    for (int i = 0; i < eng->symbol_count && dap->frame_count < IDE_MAX_STACK_FRAMES; i++) {
        if (strcmp(eng->symbols[i].file, dap->current_file) == 0 &&
            dap->current_line >= eng->symbols[i].line &&
            dap->current_line <= eng->symbols[i].end_line) {
            IdeStackFrame* fr = &dap->frames[dap->frame_count++];
            snprintf(fr->func_name, sizeof(fr->func_name), "%s()", eng->symbols[i].name);
            snprintf(fr->file, sizeof(fr->file), "%s", dap->current_file);
            fr->line = dap->current_line;
        }
    }
    if (dap->frame_count == 0) {
        IdeStackFrame* fr = &dap->frames[dap->frame_count++];
        snprintf(fr->func_name, sizeof(fr->func_name), "main()");
        snprintf(fr->file, sizeof(fr->file), "%s", dap->current_file);
        fr->line = dap->current_line;
    }

    // 2. Inspecter les variables locales (scopes/variables) déclarées jusqu'à current_line
    for (int i = 0; i < line_count && i < dap->current_line && dap->var_count < IDE_MAX_VARS; i++) {
        const char* tr = lines[i] ? lines[i] : "";
        while (*tr == ' ' || *tr == '\t') tr++;
        if (strncmp(tr, "let ", 4) == 0) {
            const char* p = tr + 4;
            char vname[64] = "";
            extract_first_ident(p, vname, sizeof(vname));
            const char* eq = strchr(p, '=');
            if (vname[0] != '\0' && eq) {
                eq++;
                while (*eq == ' ' || *eq == '\t') eq++;
                char val[96] = "";
                snprintf(val, sizeof(val), "%.90s", eq);
                char* sc = strchr(val, ';');
                if (sc) *sc = '\0';
                IdeDebugVar* v = &dap->vars[dap->var_count++];
                snprintf(v->name, sizeof(v->name), "%s", vname);
                snprintf(v->type, sizeof(v->type), "auto");
                snprintf(v->value, sizeof(v->value), "%s", val);
            }
        }
    }
}

void ide_dap_launch(PhxIdeEngine* eng, const char* active_file, char* const* lines, int line_count) {
    if (!eng || !active_file || line_count <= 0) return;
    IdeDapState* dap = &eng->dap;
    dap->running = 1;
    dap->paused = 1;
    snprintf(dap->current_file, sizeof(dap->current_file), "%s", active_file);

    // Sauter au premier breakpoint dans ce fichier, sinon au début de process/fn main, sinon ligne 1
    int start_line = 1;
    for (int i = 0; i < dap->bp_count; i++) {
        if (dap->breakpoints[i].enabled && strcmp(dap->breakpoints[i].file, active_file) == 0) {
            start_line = dap->breakpoints[i].line;
            dap->breakpoints[i].hit_count++;
            break;
        }
    }
    if (start_line == 1) {
        for (int i = 0; i < line_count; i++) {
            const char* tr = lines[i] ? lines[i] : "";
            while (*tr == ' ' || *tr == '\t') tr++;
            if (strncmp(tr, "process main", 12) == 0 || strncmp(tr, "fn main", 7) == 0) {
                start_line = i + 1;
                break;
            }
        }
    }
    dap->current_line = start_line;
    dap_refresh_frames_and_vars(eng, lines, line_count);
    snprintf(dap->last_event, sizeof(dap->last_event),
             "[DAP] stopped (entry/breakpoint) -> %s:%d", active_file, start_line);
}

void ide_dap_step(PhxIdeEngine* eng, char* const* lines, int line_count, int step_in) {
    if (!eng || !eng->dap.running || line_count <= 0) return;
    IdeDapState* dap = &eng->dap;
    int next = dap->current_line + 1;
    while (next <= line_count) {
        const char* tr = lines[next - 1] ? lines[next - 1] : "";
        while (*tr == ' ' || *tr == '\t') tr++;
        if (*tr != '\0' && strncmp(tr, "//", 2) != 0) break;
        next++;
    }
    if (next > line_count) {
        dap->running = 0;
        dap->paused = 0;
        snprintf(dap->last_event, sizeof(dap->last_event), "[DAP] terminated (fin du programme)");
        return;
    }
    dap->current_line = next;
    dap_refresh_frames_and_vars(eng, lines, line_count);
    snprintf(dap->last_event, sizeof(dap->last_event),
             "[DAP] %s -> %s:%d", step_in ? "stepIn" : "next", dap->current_file, dap->current_line);
}

void ide_dap_continue(PhxIdeEngine* eng, char* const* lines, int line_count) {
    if (!eng || !eng->dap.running) return;
    IdeDapState* dap = &eng->dap;
    int next_bp = -1;
    for (int i = 0; i < dap->bp_count; i++) {
        if (dap->breakpoints[i].enabled &&
            strcmp(dap->breakpoints[i].file, dap->current_file) == 0 &&
            dap->breakpoints[i].line > dap->current_line) {
            if (next_bp < 0 || dap->breakpoints[i].line < next_bp) {
                next_bp = dap->breakpoints[i].line;
            }
        }
    }
    if (next_bp > 0 && next_bp <= line_count) {
        dap->current_line = next_bp;
        dap_refresh_frames_and_vars(eng, lines, line_count);
        snprintf(dap->last_event, sizeof(dap->last_event),
                 "[DAP] stopped (breakpoint) -> %s:%d", dap->current_file, dap->current_line);
    } else {
        dap->running = 0;
        dap->paused = 0;
        snprintf(dap->last_event, sizeof(dap->last_event), "[DAP] continue -> terminated");
    }
}

void ide_dap_stop(IdeDapState* dap) {
    if (!dap) return;
    dap->running = 0;
    dap->paused = 0;
    dap->current_line = 0;
    dap->frame_count = 0;
    snprintf(dap->last_event, sizeof(dap->last_event), "[DAP] disconnect (session arretee)");
}

// ============================================================
// SERVEUR LSP JSON-RPC 2.0 OVER STDIO (VSCode / Neovim / Vim)
// ============================================================

#define LSP_MAX_DOCS 32

typedef struct {
    char uri[512];
    char path[512];
    char* text;
} LspOpenDoc;

static void lsp_send_json(const char* body) {
    if (!body) return;
    size_t len = strlen(body);
    fprintf(stdout, "Content-Length: %zu\r\n\r\n%s", len, body);
    fflush(stdout);
}

static void lsp_json_escape(const char* src, char* dst, size_t dst_sz) {
    if (!dst || dst_sz == 0) return;
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 2 < dst_sz; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            dst[j++] = '\\';
            dst[j++] = (char)c;
        } else if (c == '\n') {
            dst[j++] = '\\'; dst[j++] = 'n';
        } else if (c == '\r') {
            dst[j++] = '\\'; dst[j++] = 'r';
        } else if (c == '\t') {
            dst[j++] = '\\'; dst[j++] = 't';
        } else if (c >= 0x20) {
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';
}

static int lsp_json_extract_str_after(const char* start, const char* key, char* out, size_t out_sz) {
    if (!start || !key || !out || out_sz == 0) return 0;
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = strstr(start, pat);
    if (!p) return 0;
    p += strlen(pat);
    while (*p && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n')) p++;
    if (*p != '"') return 0;
    p++;
    size_t j = 0;
    while (*p && *p != '"' && j + 1 < out_sz) {
        if (*p == '\\' && *(p + 1)) {
            p++;
            if (*p == 'n') out[j++] = '\n';
            else if (*p == 'r') out[j++] = '\r';
            else if (*p == 't') out[j++] = '\t';
            else out[j++] = *p;
            p++;
        } else {
            out[j++] = *p++;
        }
    }
    out[j] = '\0';
    return 1;
}

static char* lsp_json_extract_text_alloc(const char* json) {
    if (!json) return NULL;
    const char* p = strstr(json, "\"text\"");
    if (!p) return NULL;
    p += 6;
    while (*p && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n')) p++;
    if (*p != '"') return NULL;
    p++;
    size_t cap = strlen(p) + 16;
    char* out = (char*)malloc(cap);
    if (!out) return NULL;
    size_t j = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && *(p + 1)) {
            p++;
            if (*p == 'n') out[j++] = '\n';
            else if (*p == 'r') out[j++] = '\r';
            else if (*p == 't') out[j++] = '\t';
            else out[j++] = *p;
            p++;
        } else {
            out[j++] = *p++;
        }
    }
    out[j] = '\0';
    return out;
}

static int lsp_json_extract_int_after(const char* start, const char* key, int* out_val) {
    if (!start || !key || !out_val) return 0;
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = strstr(start, pat);
    if (!p) return 0;
    p += strlen(pat);
    while (*p && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n')) p++;
    if (!isdigit((unsigned char)*p) && *p != '-') return 0;
    *out_val = (int)strtol(p, NULL, 10);
    return 1;
}

static int lsp_json_extract_id_raw(const char* json, char* out, size_t out_sz) {
    if (!json || !out || out_sz == 0) return 0;
    const char* p = strstr(json, "\"id\"");
    if (!p) return 0;
    p += 4;
    while (*p && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n')) p++;
    size_t j = 0;
    if (*p == '"') {
        out[j++] = *p++;
        while (*p && *p != '"' && j + 2 < out_sz) out[j++] = *p++;
        if (*p == '"') out[j++] = '"';
        out[j] = '\0';
        return 1;
    }
    while (*p && (isdigit((unsigned char)*p) || *p == '-') && j + 1 < out_sz) {
        out[j++] = *p++;
    }
    out[j] = '\0';
    return j > 0;
}

static void lsp_uri_to_path(const char* uri, char* path_out, size_t path_sz) {
    if (!uri || !path_out || path_sz == 0) return;
    if (strncmp(uri, "file://", 7) == 0) {
        snprintf(path_out, path_sz, "%s", uri + 7);
    } else {
        snprintf(path_out, path_sz, "%s", uri);
    }
}

static LspOpenDoc* lsp_upsert_doc(LspOpenDoc* docs, int* doc_count, const char* uri, char* text_owned) {
    for (int i = 0; i < *doc_count; i++) {
        if (strcmp(docs[i].uri, uri) == 0) {
            free(docs[i].text);
            docs[i].text = text_owned;
            return &docs[i];
        }
    }
    if (*doc_count < LSP_MAX_DOCS) {
        LspOpenDoc* d = &docs[(*doc_count)++];
        snprintf(d->uri, sizeof(d->uri), "%.511s", uri);
        lsp_uri_to_path(uri, d->path, sizeof(d->path));
        d->text = text_owned;
        return d;
    }
    free(text_owned);
    return NULL;
}

static LspOpenDoc* lsp_find_doc(LspOpenDoc* docs, int doc_count, const char* uri) {
    for (int i = 0; i < doc_count; i++) {
        if (strcmp(docs[i].uri, uri) == 0) return &docs[i];
    }
    return NULL;
}

static void lsp_extract_word_at(const char* text, int line0, int col0, char* out, size_t out_sz) {
    out[0] = '\0';
    if (!text || line0 < 0 || col0 < 0 || out_sz < 2) return;
    const char* p = text;
    int cur_line = 0;
    while (*p && cur_line < line0) {
        if (*p == '\n') cur_line++;
        p++;
    }
    const char* line_start = p;
    const char* line_end = line_start;
    while (*line_end && *line_end != '\n' && *line_end != '\r') line_end++;
    int line_len = (int)(line_end - line_start);
    if (col0 > line_len) col0 = line_len;
    int start = col0;
    while (start > 0 && (isalnum((unsigned char)line_start[start - 1]) ||
                         line_start[start - 1] == '_' || line_start[start - 1] == '.')) {
        start--;
    }
    int end = col0;
    while (end < line_len && (isalnum((unsigned char)line_start[end]) || line_start[end] == '_')) {
        end++;
    }
    int len = end - start;
    if (len <= 0) return;
    if ((size_t)len >= out_sz) len = (int)out_sz - 1;
    memcpy(out, line_start + start, (size_t)len);
    out[len] = '\0';
}

static void lsp_publish_diagnostics(const char* uri, const char* filepath, const char* text) {
    if (!uri || !text) return;
    int has_err = 0;
    char err_msg[512] = "";

    // Rediriger stdout vers /dev/null pendant parse_app/check_semantics pour ne jamais polluer le flux JSON-RPC
    fflush(stdout);
    int saved_stdout = dup(STDOUT_FILENO);
    int devnull = open("/dev/null", O_WRONLY);
    if (saved_stdout >= 0 && devnull >= 0) {
        dup2(devnull, STDOUT_FILENO);
    }

    reset_symbols();
    add_symbol("printf");
    parser_set_base_dir(filepath ? filepath : ".");
    const char* src_ptr = text;
    Node* ast = parse_app(&src_ptr);
    if (!ast) {
        has_err = 1;
        const char* pe = parser_get_last_error();
        snprintf(err_msg, sizeof(err_msg), "%s", (pe && *pe) ? pe : "Syntax error in Phoenix source");
    } else {
        phx_error_t serr = check_semantics(ast);
        if (serr != ERR_SUCCESS) {
            has_err = 1;
            snprintf(err_msg, sizeof(err_msg), "Semantic error (code %d)", (int)serr);
        }
    }

    fflush(stdout);
    if (saved_stdout >= 0) {
        dup2(saved_stdout, STDOUT_FILENO);
        close(saved_stdout);
    }
    if (devnull >= 0) close(devnull);

    char esc_uri[1024];
    lsp_json_escape(uri, esc_uri, sizeof(esc_uri));
    char payload[2560];
    if (has_err) {
        int err_line = 1, err_col = 1;
        parser_get_last_error_loc(&err_line, &err_col, NULL, 0);
        int l0 = (err_line > 0) ? (err_line - 1) : 0;
        int c0 = (err_col > 0) ? (err_col - 1) : 0;
        char esc_msg[1024];
        lsp_json_escape(err_msg, esc_msg, sizeof(esc_msg));
        snprintf(payload, sizeof(payload),
                 "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\","
                 "\"params\":{\"uri\":\"%s\",\"diagnostics\":[{"
                 "\"range\":{\"start\":{\"line\":%d,\"character\":%d},\"end\":{\"line\":%d,\"character\":%d}},"
                 "\"severity\":1,\"source\":\"phxc\",\"message\":\"%s\"}]}}",
                 esc_uri, l0, c0, l0, c0 + 1, esc_msg);
    } else {
        snprintf(payload, sizeof(payload),
                 "{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\","
                 "\"params\":{\"uri\":\"%s\",\"diagnostics\":[]}}",
                 esc_uri);
    }
    lsp_send_json(payload);
}

int ide_lsp_run_stdio_server(const char* root_dir) {
    PhxIdeEngine* eng = (PhxIdeEngine*)calloc(1, sizeof(PhxIdeEngine));
    if (!eng) return 1;
    ide_engine_init(eng);

    char ws_root[512];
    if (root_dir && *root_dir) {
        snprintf(ws_root, sizeof(ws_root), "%.511s", root_dir);
    } else if (!getcwd(ws_root, sizeof(ws_root))) {
        strcpy(ws_root, ".");
    }
    ide_index_workspace_incremental(eng, ws_root);
    fprintf(stderr, "[phxc-lsp] Serveur LSP Phoenix-Lang 2.3.0 démarré sur stdio (workspace: %s, %d symboles)\n",
            ws_root, eng->symbol_count);

    LspOpenDoc docs[LSP_MAX_DOCS];
    memset(docs, 0, sizeof(docs));
    int doc_count = 0;
    int shutdown_requested = 0;

    char header_line[512];
    while (1) {
        long content_length = -1;
        while (fgets(header_line, sizeof(header_line), stdin)) {
            if (strcmp(header_line, "\r\n") == 0 || strcmp(header_line, "\n") == 0) {
                break;
            }
            if (strncmp(header_line, "Content-Length:", 15) == 0 ||
                strncmp(header_line, "content-length:", 15) == 0) {
                content_length = strtol(header_line + 15, NULL, 10);
            }
        }
        if (feof(stdin) || content_length < 0) break;
        if (content_length == 0 || content_length > 16 * 1024 * 1024) continue;

        char* body = (char*)malloc((size_t)content_length + 1);
        if (!body) break;
        size_t got = fread(body, 1, (size_t)content_length, stdin);
        body[got] = '\0';
        if ((long)got != content_length) {
            free(body);
            break;
        }

        char method[128] = "";
        char id_raw[64] = "";
        int has_id = lsp_json_extract_id_raw(body, id_raw, sizeof(id_raw));
        lsp_json_extract_str_after(body, "method", method, sizeof(method));

        if (strcmp(method, "initialize") == 0) {
            char root_uri[512] = "";
            if (lsp_json_extract_str_after(body, "rootUri", root_uri, sizeof(root_uri)) && root_uri[0]) {
                lsp_uri_to_path(root_uri, ws_root, sizeof(ws_root));
                ide_index_workspace_incremental(eng, ws_root);
            } else if (lsp_json_extract_str_after(body, "rootPath", root_uri, sizeof(root_uri)) && root_uri[0]) {
                snprintf(ws_root, sizeof(ws_root), "%.511s", root_uri);
                ide_index_workspace_incremental(eng, ws_root);
            }
            char resp[1024];
            snprintf(resp, sizeof(resp),
                     "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{"
                     "\"capabilities\":{"
                     "\"textDocumentSync\":1,"
                     "\"completionProvider\":{\"triggerCharacters\":[\".\",\":\"]},"
                     "\"definitionProvider\":true,"
                     "\"hoverProvider\":true,"
                     "\"documentSymbolProvider\":true"
                     "},"
                     "\"serverInfo\":{\"name\":\"phxc-lsp\",\"version\":\"2.3.0\"}"
                     "}}",
                     has_id ? id_raw : "null");
            lsp_send_json(resp);
        } else if (strcmp(method, "initialized") == 0) {
            // Notification client : rien à répondre
        } else if (strcmp(method, "shutdown") == 0) {
            shutdown_requested = 1;
            char resp[128];
            snprintf(resp, sizeof(resp), "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":null}",
                     has_id ? id_raw : "null");
            lsp_send_json(resp);
        } else if (strcmp(method, "exit") == 0) {
            free(body);
            break;
        } else if (strcmp(method, "textDocument/didOpen") == 0 ||
                   strcmp(method, "textDocument/didChange") == 0) {
            char uri[512] = "";
            if (lsp_json_extract_str_after(body, "uri", uri, sizeof(uri)) && uri[0]) {
                char* txt = lsp_json_extract_text_alloc(body);
                if (txt) {
                    LspOpenDoc* d = lsp_upsert_doc(docs, &doc_count, uri, txt);
                    if (d && d->text) {
                        lsp_publish_diagnostics(d->uri, d->path, d->text);
                    }
                }
            }
        } else if (strcmp(method, "textDocument/didSave") == 0) {
            ide_index_workspace_incremental(eng, ws_root);
            char uri[512] = "";
            if (lsp_json_extract_str_after(body, "uri", uri, sizeof(uri)) && uri[0]) {
                LspOpenDoc* d = lsp_find_doc(docs, doc_count, uri);
                if (d && d->text) {
                    lsp_publish_diagnostics(d->uri, d->path, d->text);
                }
            }
        } else if (strcmp(method, "textDocument/completion") == 0 && has_id) {
            char uri[512] = "";
            int line0 = 0, col0 = 0;
            lsp_json_extract_str_after(body, "uri", uri, sizeof(uri));
            const char* pos_p = strstr(body, "\"position\"");
            if (pos_p) {
                lsp_json_extract_int_after(pos_p, "line", &line0);
                lsp_json_extract_int_after(pos_p, "character", &col0);
            }
            char word[96] = "";
            LspOpenDoc* d = lsp_find_doc(docs, doc_count, uri);
            if (d && d->text) lsp_extract_word_at(d->text, line0, col0, word, sizeof(word));

            char items[32][96];
            char details[32][96];
            int n = ide_lsp_complete(eng, word, items, details, 32);

            char resp[8192];
            int off = snprintf(resp, sizeof(resp), "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":[", id_raw);
            for (int i = 0; i < n && off + 256 < (int)sizeof(resp); i++) {
                char e_lbl[192], e_det[192];
                lsp_json_escape(items[i], e_lbl, sizeof(e_lbl));
                lsp_json_escape(details[i], e_det, sizeof(e_det));
                off += snprintf(resp + off, sizeof(resp) - (size_t)off,
                                "%s{\"label\":\"%s\",\"detail\":\"%s\",\"kind\":3}",
                                (i > 0) ? "," : "", e_lbl, e_det);
            }
            snprintf(resp + off, sizeof(resp) - (size_t)off, "]}");
            lsp_send_json(resp);
        } else if (strcmp(method, "textDocument/definition") == 0 && has_id) {
            char uri[512] = "";
            int line0 = 0, col0 = 0;
            lsp_json_extract_str_after(body, "uri", uri, sizeof(uri));
            const char* pos_p = strstr(body, "\"position\"");
            if (pos_p) {
                lsp_json_extract_int_after(pos_p, "line", &line0);
                lsp_json_extract_int_after(pos_p, "character", &col0);
            }
            char word[96] = "";
            LspOpenDoc* d = lsp_find_doc(docs, doc_count, uri);
            if (d && d->text) lsp_extract_word_at(d->text, line0, col0, word, sizeof(word));

            char target_file[256] = "";
            int target_line = 1;
            char resp[1536];
            if (word[0] && ide_lsp_goto_definition(eng, word, target_file, sizeof(target_file), &target_line)) {
                char abs_path[768];
                if (target_file[0] == '/') {
                    snprintf(abs_path, sizeof(abs_path), "%s", target_file);
                } else {
                    snprintf(abs_path, sizeof(abs_path), "%s/%s", ws_root, target_file);
                }
                char esc_path[1024];
                lsp_json_escape(abs_path, esc_path, sizeof(esc_path));
                int l0 = (target_line > 0) ? (target_line - 1) : 0;
                snprintf(resp, sizeof(resp),
                         "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"uri\":\"file://%s\","
                         "\"range\":{\"start\":{\"line\":%d,\"character\":0},"
                         "\"end\":{\"line\":%d,\"character\":0}}}}",
                         id_raw, esc_path, l0, l0);
            } else {
                snprintf(resp, sizeof(resp), "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":null}", id_raw);
            }
            lsp_send_json(resp);
        } else if (strcmp(method, "textDocument/hover") == 0 && has_id) {
            char uri[512] = "";
            int line0 = 0, col0 = 0;
            lsp_json_extract_str_after(body, "uri", uri, sizeof(uri));
            const char* pos_p = strstr(body, "\"position\"");
            if (pos_p) {
                lsp_json_extract_int_after(pos_p, "line", &line0);
                lsp_json_extract_int_after(pos_p, "character", &col0);
            }
            char word[96] = "";
            LspOpenDoc* d = lsp_find_doc(docs, doc_count, uri);
            if (d && d->text) lsp_extract_word_at(d->text, line0, col0, word, sizeof(word));

            int found = -1;
            for (int i = 0; word[0] && i < eng->symbol_count; i++) {
                if (strcmp(eng->symbols[i].name, word) == 0) { found = i; break; }
            }
            char resp[1024];
            if (found >= 0) {
                char esc_sig[320];
                lsp_json_escape(eng->symbols[found].signature, esc_sig, sizeof(esc_sig));
                snprintf(resp, sizeof(resp),
                         "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"contents\":{"
                         "\"kind\":\"markdown\",\"value\":\"```phoenix\\n%s\\n```\"}}}",
                         id_raw, esc_sig);
            } else {
                snprintf(resp, sizeof(resp), "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":null}", id_raw);
            }
            lsp_send_json(resp);
        } else if (strcmp(method, "textDocument/documentSymbol") == 0 && has_id) {
            char uri[512] = "";
            char path[512] = "";
            lsp_json_extract_str_after(body, "uri", uri, sizeof(uri));
            lsp_uri_to_path(uri, path, sizeof(path));
            const char* base = strrchr(path, '/');
            base = base ? (base + 1) : path;

            char resp[8192];
            int off = snprintf(resp, sizeof(resp), "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":[", id_raw);
            int emitted = 0;
            for (int i = 0; i < eng->symbol_count && off + 256 < (int)sizeof(resp); i++) {
                const char* sb = strrchr(eng->symbols[i].file, '/');
                sb = sb ? (sb + 1) : eng->symbols[i].file;
                if (strcmp(sb, base) != 0) continue;
                char e_name[192], e_uri[600];
                lsp_json_escape(eng->symbols[i].name, e_name, sizeof(e_name));
                lsp_json_escape(uri, e_uri, sizeof(e_uri));
                int l0 = (eng->symbols[i].line > 0) ? (eng->symbols[i].line - 1) : 0;
                off += snprintf(resp + off, sizeof(resp) - (size_t)off,
                                "%s{\"name\":\"%s\",\"kind\":12,\"location\":{\"uri\":\"%s\","
                                "\"range\":{\"start\":{\"line\":%d,\"character\":0},"
                                "\"end\":{\"line\":%d,\"character\":0}}}}",
                                (emitted > 0) ? "," : "", e_name, e_uri, l0, l0);
                emitted++;
            }
            snprintf(resp + off, sizeof(resp) - (size_t)off, "]}");
            lsp_send_json(resp);
        } else if (has_id) {
            char resp[128];
            snprintf(resp, sizeof(resp), "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":null}", id_raw);
            lsp_send_json(resp);
        }

        free(body);
    }

    for (int i = 0; i < doc_count; i++) free(docs[i].text);
    free(eng);
    return shutdown_requested ? 0 : 1;
}
