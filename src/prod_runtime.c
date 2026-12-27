// src/prod_runtime.c
#define _POSIX_C_SOURCE 200809L
#include "prod_runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

// ============================================================
// 1. PACKAGING & AUTO-BOOT ELF NATIF AUTONOME
// ============================================================

int phx_write_standalone_elf(const char* out_path, const unsigned char* bytecode, size_t bytecode_len) {
    if (!out_path || !bytecode || bytecode_len == 0) return -1;

    // Lire l'exécutable ELF courant (/proc/self/exe)
    char self_path[512];
    ssize_t rlen = readlink("/proc/self/exe", self_path, sizeof(self_path) - 1);
    if (rlen <= 0) return -1;
    self_path[rlen] = '\0';

    FILE* self_f = fopen(self_path, "rb");
    if (!self_f) return -1;
    fseek(self_f, 0, SEEK_END);
    long self_size = ftell(self_f);
    fseek(self_f, 0, SEEK_SET);
    if (self_size <= 0) {
        fclose(self_f);
        return -1;
    }

    // Si /proc/self/exe contient déjà un payload embarqué, ne copier que la base ELF
    long base_elf_size = self_size;
    if (self_size > PHX_ELF_FOOTER_SIZE) {
        unsigned char footer[PHX_ELF_FOOTER_SIZE];
        fseek(self_f, self_size - PHX_ELF_FOOTER_SIZE, SEEK_SET);
        if (fread(footer, 1, PHX_ELF_FOOTER_SIZE, self_f) == PHX_ELF_FOOTER_SIZE &&
            memcmp(footer, PHX_ELF_MAGIC, 8) == 0) {
            uint64_t embedded_offset = 0;
            memcpy(&embedded_offset, footer + 8, sizeof(uint64_t));
            if (embedded_offset > 0 && (long)embedded_offset < self_size) {
                base_elf_size = (long)embedded_offset;
            }
        }
        fseek(self_f, 0, SEEK_SET);
    }

    // Créer les dossiers parents si nécessaire (ex: ./bin/)
    char dir_copy[512];
    strncpy(dir_copy, out_path, sizeof(dir_copy) - 1);
    dir_copy[sizeof(dir_copy) - 1] = '\0';
    char* last_slash = strrchr(dir_copy, '/');
    if (last_slash && last_slash != dir_copy) {
        *last_slash = '\0';
        mkdir(dir_copy, 0755);
    }

    char tmp_path[540];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", out_path);
    FILE* out = fopen(tmp_path, "wb");
    if (!out) {
        fclose(self_f);
        return -1;
    }

    unsigned char chunk[65536];
    long remaining = base_elf_size;
    while (remaining > 0) {
        size_t to_read = (remaining < (long)sizeof(chunk)) ? (size_t)remaining : sizeof(chunk);
        size_t n = fread(chunk, 1, to_read, self_f);
        if (n == 0) break;
        fwrite(chunk, 1, n, out);
        remaining -= (long)n;
    }
    fclose(self_f);

    uint64_t payload_offset = (uint64_t)base_elf_size;
    fwrite(bytecode, 1, bytecode_len, out);

    // Écrire le footer 16 octets : "PHXELF01" + uint64_t payload_offset
    unsigned char footer[PHX_ELF_FOOTER_SIZE];
    memcpy(footer, PHX_ELF_MAGIC, 8);
    memcpy(footer + 8, &payload_offset, sizeof(uint64_t));
    fwrite(footer, 1, PHX_ELF_FOOTER_SIZE, out);

    fclose(out);
    chmod(tmp_path, 0755);
    if (rename(tmp_path, out_path) != 0) {
        remove(tmp_path);
        return -1;
    }
    return 0;
}

// Positionne le flux au début du PHXB et exclut le pied de page ELF.
long phx_seek_embedded_bytecode(FILE* f, long total) {
    unsigned char footer[PHX_ELF_FOOTER_SIZE];
    if (total <= PHX_ELF_FOOTER_SIZE + 276 ||
        fseek(f, -PHX_ELF_FOOTER_SIZE, SEEK_END) != 0 ||
        fread(footer, 1, sizeof(footer), f) != sizeof(footer) ||
        memcmp(footer, PHX_ELF_MAGIC, 8) != 0) return 0;

    uint64_t offset;
    memcpy(&offset, footer + 8, sizeof(offset));
    long end = total - PHX_ELF_FOOTER_SIZE;
    if (!offset || offset >= (uint64_t)(end - 276)) return 0;
    long len = end - (long)offset;
    if ((len - 276) % sizeof(int) || fseek(f, (long)offset, SEEK_SET) != 0) return 0;
    return len;
}

int phx_extract_embedded_bytecode(unsigned char** out_buf, size_t* out_len) {
    if (!out_buf || !out_len) return 0;
    *out_buf = NULL;
    *out_len = 0;
    FILE* f = fopen("/proc/self/exe", "rb");
    if (!f) return 0;
    size_t len = fseek(f, 0, SEEK_END) == 0 ? phx_seek_embedded_bytecode(f, ftell(f)) : 0;
    if (!len) {
        fclose(f);
        return 0;
    }
    unsigned char* buf = (unsigned char*)malloc(len);
    if (!buf) {
        fclose(f);
        return 0;
    }
    size_t n = fread(buf, 1, len, f);
    fclose(f);
    if (n != len) {
        free(buf);
        return 0;
    }

    *out_buf = buf;
    *out_len = len;
    return 1;
}

// ============================================================
// 2. TÉLÉMÉTRIE MATÉRIELLE RÉELLE (nvidia-smi + /proc/meminfo)
// ============================================================

static void query_ram_meminfo(int* used_mb, int* total_mb) {
    *used_mb = 0;
    *total_mb = 0;
    FILE* f = fopen("/proc/meminfo", "r");
    if (!f) return;
    long mem_total_kb = 0, mem_avail_kb = 0;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "MemTotal: %ld kB", &mem_total_kb) == 1) continue;
        if (sscanf(line, "MemAvailable: %ld kB", &mem_avail_kb) == 1) continue;
    }
    fclose(f);
    if (mem_total_kb > 0) {
        *total_mb = (int)(mem_total_kb / 1024);
        *used_mb = (int)((mem_total_kb - mem_avail_kb) / 1024);
    }
}

void phx_query_hw_stats(PhxHwStats* stats) {
    if (!stats) return;
    memset(stats, 0, sizeof(PhxHwStats));
    query_ram_meminfo(&stats->ram_used_mb, &stats->ram_total_mb);

    FILE* fp = popen("nvidia-smi --query-gpu=name,temperature.gpu,memory.used,memory.total --format=csv,noheader,nounits 2>/dev/null", "r");
    if (fp) {
        char line[256];
        if (fgets(line, sizeof(line), fp)) {
            char name[128] = "";
            int temp = 0, used = 0, total = 0;
            if (sscanf(line, "%127[^,], %d, %d, %d", name, &temp, &used, &total) == 4) {
                snprintf(stats->gpu_name, sizeof(stats->gpu_name), "%s", name);
                stats->gpu_temp_c = temp;
                stats->vram_used_mb = used;
                stats->vram_total_mb = total;
                stats->vram_percent = (total > 0) ? (used * 100 / total) : 0;
                stats->nvidia_available = 1;
            }
        }
        pclose(fp);
    }

    // Fallback température via /sys/class/thermal si nvidia-smi indisponible
    if (!stats->nvidia_available) {
        strcpy(stats->gpu_name, "GPU Linux");
        FILE* tf = fopen("/sys/class/thermal/thermal_zone0/temp", "r");
        if (tf) {
            int milli = 0;
            if (fscanf(tf, "%d", &milli) == 1 && milli > 0) {
                stats->gpu_temp_c = milli / 1000;
            }
            fclose(tf);
        }
    }
}

int phx_get_gpu_temp(void) {
    PhxHwStats s;
    phx_query_hw_stats(&s);
    return s.gpu_temp_c;
}

int phx_get_gpu_vram_percent(void) {
    PhxHwStats s;
    phx_query_hw_stats(&s);
    return s.vram_percent;
}

// ============================================================
// 3. DÉCOUVERTE, TÉLÉCHARGEMENT (aria2c/ollama) & SUPPRESSION RÉELLE DE MODÈLES
// ============================================================

static int has_model_ext(const char* name) {
    size_t n = strlen(name);
    return (n > 5 && strcmp(name + n - 5, ".gguf") == 0) ||
           (n > 12 && strcmp(name + n - 12, ".safetensors") == 0) ||
           (n > 5 && strcmp(name + n - 5, ".exl2") == 0) ||
           (n > 4 && strcmp(name + n - 4, ".pth") == 0) ||
           (n > 5 && strcmp(name + n - 5, ".onnx") == 0);
}

static void scan_model_dir(const char* dir_path, char models[][128], int* count, int max_models) {
    DIR* d = opendir(dir_path);
    if (!d) return;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL && *count < max_models) {
        if (ent->d_name[0] == '.') continue;
        if (has_model_ext(ent->d_name)) {
            snprintf(models[*count], 128, "%.127s", ent->d_name);
            (*count)++;
        }
    }
    closedir(d);
}

int phx_scan_real_models(char models[][128], int max_models) {
    int count = 0;
    // 1. Modèles réels dans ./models et ~/models
    scan_model_dir("./models", models, &count, max_models);
    const char* home = getenv("HOME");
    if (home) {
        char hm[256];
        snprintf(hm, sizeof(hm), "%s/models", home);
        scan_model_dir(hm, models, &count, max_models);
    }

    // 2. Modèles réels installés dans Ollama (si installé/actif)
    FILE* fp = popen("ollama list 2>/dev/null", "r");
    if (fp) {
        char line[256];
        int first = 1;
        while (fgets(line, sizeof(line), fp) && count < max_models) {
            if (first) { first = 0; continue; } // En-tête NAME ID SIZE MODIFIED
            char mname[128] = "";
            if (sscanf(line, "%127s", mname) == 1 && mname[0] != '\0') {
                snprintf(models[count], 128, "ollama:%s", mname);
                count++;
            }
        }
        pclose(fp);
    }
    return count;
}

static int is_safe_arg(const char* s) {
    if (!s || !*s) return 0;
    for (const char* p = s; *p; p++) {
        if (*p == '\'' || *p == ';' || *p == '&' || *p == '|' || *p == '`' || *p == '$' || *p == '\n' || *p == '\r') {
            return 0;
        }
    }
    return 1;
}

static int is_safe_url(const char* s) {
    if (!s || !*s) return 0;
    for (const char* p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32 || c == '\n' || c == '\r' || c == '\'' || c == '"' || c == '`' || c == ';') {
            return 0;
        }
    }
    return 1;
}

static char* read_popen_dynamic(const char* cmd, size_t max_bytes) {
    FILE* fp = popen(cmd, "r");
    if (!fp) return NULL;
    size_t cap = 65536;
    if (cap > max_bytes) cap = max_bytes;
    char* buf = (char*)malloc(cap + 1);
    if (!buf) {
        pclose(fp);
        return NULL;
    }
    size_t len = 0;
    while (len < max_bytes) {
        if (len + 8192 > cap) {
            size_t new_cap = cap * 2;
            if (new_cap > max_bytes) new_cap = max_bytes;
            char* nb = (char*)realloc(buf, new_cap + 1);
            if (!nb) break;
            buf = nb;
            cap = new_cap;
        }
        size_t avail = cap - len;
        size_t n = fread(buf + len, 1, avail, fp);
        if (n == 0) break;
        len += n;
    }
    buf[len] = '\0';
    pclose(fp);
    return buf;
}

static void url_encode_query(const char* src, char* dst, size_t dst_sz) {
    static const char hex[] = "0123456789ABCDEF";
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 4 < dst_sz; i++) {
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            dst[j++] = (char)c;
        } else if (c == ' ') {
            dst[j++] = '+';
        } else {
            dst[j++] = '%';
            dst[j++] = hex[(c >> 4) & 0xF];
            dst[j++] = hex[c & 0xF];
        }
    }
    dst[j] = '\0';
}

static void url_encode_path(const char* src, char* dst, size_t dst_sz) {
    static const char hex[] = "0123456789ABCDEF";
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 4 < dst_sz; i++) {
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '/') {
            dst[j++] = (char)c;
        } else {
            dst[j++] = '%';
            dst[j++] = hex[(c >> 4) & 0xF];
            dst[j++] = hex[c & 0xF];
        }
    }
    dst[j] = '\0';
}

static void str_to_lower_copy(const char* src, char* dst, size_t dst_sz) {
    size_t i = 0;
    for (; src && src[i] && i + 1 < dst_sz; i++) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = '\0';
}

static void extract_clean_filename_from_url(const char* url, const char* fallback_ext, char* out, size_t out_sz) {
    if (!url || !out || out_sz == 0) return;
    char tmp[512];
    strncpy(tmp, url, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';
    char* q = strchr(tmp, '?');
    if (q) *q = '\0';
    char* h = strchr(tmp, '#');
    if (h) *h = '\0';

    const char* base = strrchr(tmp, '/');
    base = (base && *(base + 1)) ? (base + 1) : "downloaded_model";

    size_t j = 0;
    for (const char* p = base; *p && j + 1 < out_sz; p++) {
        unsigned char c = (unsigned char)*p;
        if (isalnum(c) || c == '.' || c == '-' || c == '_') {
            out[j++] = (char)c;
        } else {
            out[j++] = '_';
        }
    }
    out[j] = '\0';
    if (out[0] == '\0' || strcmp(out, ".") == 0 || strcmp(out, "..") == 0) {
        snprintf(out, out_sz, "model_%ld%s", (long)time(NULL), fallback_ext ? fallback_ext : ".gguf");
    } else if (!has_model_ext(out) && fallback_ext && *fallback_ext) {
        if (strlen(out) + strlen(fallback_ext) + 1 < out_sz) {
            strcat(out, fallback_ext);
        }
    }
}

static int already_in_results(PhxModelSearchResult* results, int count, const char* src, const char* id) {
    for (int i = 0; i < count; i++) {
        if (strcmp(results[i].source, src) == 0 && strcmp(results[i].id, id) == 0) return 1;
    }
    return 0;
}

int phx_search_models_real(const char* query, const char* format, PhxModelSearchResult* results, int max_results, char* status_out, size_t status_sz) {
    if (!results || max_results <= 0) return 0;
    char qenc[256] = "";
    url_encode_query((query && *query) ? query : "coder", qenc, sizeof(qenc));

    PhxModelSearchResult ollama_res[8];
    int ollama_found = 0;
    PhxModelSearchResult hf_res[8];
    int hf_found = 0;

    // 1. Recherche réelle sur HuggingFace Hub API (https://huggingface.co/api/models)
    {
        char cmd[512];
        const char* fmt_filter = (format && *format && strcmp(format, "exl2") != 0) ? format : "";
        if (fmt_filter[0] != '\0') {
            snprintf(cmd, sizeof(cmd),
                     "curl -sL --max-time 10 'https://huggingface.co/api/models?search=%s&filter=%s&sort=downloads&direction=-1&limit=8' 2>/dev/null",
                     qenc, fmt_filter);
        } else {
            snprintf(cmd, sizeof(cmd),
                     "curl -sL --max-time 10 'https://huggingface.co/api/models?search=%s&sort=downloads&direction=-1&limit=8' 2>/dev/null",
                     qenc);
        }
        char* json = read_popen_dynamic(cmd, 512 * 1024);
        if (json) {
            const char* p = json;
            while ((p = strstr(p, "\"id\":\"")) != NULL && hf_found < 6) {
                p += 6;
                char repo[160];
                size_t j = 0;
                while (*p && *p != '"' && j < sizeof(repo) - 1) {
                    repo[j++] = *p++;
                }
                repo[j] = '\0';
                if (repo[0] != '\0' && strchr(repo, '/') != NULL && !already_in_results(hf_res, hf_found, "HF", repo)) {
                    strcpy(hf_res[hf_found].source, "HF");
                    snprintf(hf_res[hf_found].id, sizeof(hf_res[hf_found].id), "%s", repo);
                    snprintf(hf_res[hf_found].download_url, sizeof(hf_res[hf_found].download_url), "hf:%s", repo);
                    hf_found++;
                }
            }
            free(json);
        }
    }

    // 2. Recherche réelle sur Ollama Library (https://ollama.com/search?q=...)
    {
        char cmd[512];
        snprintf(cmd, sizeof(cmd),
                 "curl -sL --max-time 10 'https://ollama.com/search?q=%s' 2>/dev/null", qenc);
        char* html = read_popen_dynamic(cmd, 512 * 1024);
        if (html) {
            const char* p = html;
            while ((p = strstr(p, "href=\"/library/")) != NULL && ollama_found < 6) {
                p += 15; // skip href="/library/
                char mname[128];
                size_t j = 0;
                while (*p && *p != '"' && *p != '/' && *p != '?' && j < sizeof(mname) - 1) {
                    mname[j++] = *p++;
                }
                mname[j] = '\0';
                if (mname[0] != '\0' && !already_in_results(ollama_res, ollama_found, "OLLAMA", mname)) {
                    strcpy(ollama_res[ollama_found].source, "OLLAMA");
                    strncpy(ollama_res[ollama_found].id, mname, sizeof(ollama_res[ollama_found].id) - 1);
                    ollama_res[ollama_found].id[sizeof(ollama_res[ollama_found].id) - 1] = '\0';
                    snprintf(ollama_res[ollama_found].download_url, sizeof(ollama_res[ollama_found].download_url), "ollama:%s", mname);
                    ollama_found++;
                }
            }
            free(html);
        }
    }

    // Intercaler HF et OLLAMA pour afficher les deux sources dès les premières lignes
    int count = 0;
    int hi = 0, oi = 0;
    while (count < max_results && (hi < hf_found || oi < ollama_found)) {
        if (hi < hf_found && count < max_results) {
            results[count++] = hf_res[hi++];
        }
        if (oi < ollama_found && count < max_results) {
            results[count++] = ollama_res[oi++];
        }
    }

    if (status_out && status_sz > 0) {
        if (count > 0) {
            snprintf(status_out, status_sz, "[SEARCH] %d modele(s) trouve(s) (HF: %d, Ollama: %d)",
                     count, hf_found, ollama_found);
        } else {
            snprintf(status_out, status_sz, "[SEARCH] Aucun resultat (verifiez votre connexion internet ou la requete).");
        }
    }
    return count;
}

static int score_hf_candidate(const char* fname, const char* target_ext) {
    char low[320];
    str_to_lower_copy(fname, low, sizeof(low));
    size_t flen = strlen(low);
    size_t elen = strlen(target_ext);
    int matches_ext = (flen > elen && strcmp(low + flen - elen, target_ext) == 0);
    int is_gguf = (flen > 5 && strcmp(low + flen - 5, ".gguf") == 0);
    int is_st = (flen > 12 && strcmp(low + flen - 12, ".safetensors") == 0);
    if (!matches_ext && !is_gguf && !is_st) return 0;

    int score = matches_ext ? 40 : 15;

    // Écarter les projecteurs vision / adaptateurs / draft models
    if (strstr(low, "mmproj") != NULL || strstr(low, "imatrix") != NULL ||
        strstr(low, "mtp/") != NULL || strstr(low, "/mtp-") != NULL ||
        strncmp(low, "mtp-", 4) == 0 || strstr(low, "dflash") != NULL) {
        return 2;
    }

    if (is_gguf) {
        if (strstr(low, "q4_k_m") != NULL) score += 60;
        else if (strstr(low, "ud-q4_k") != NULL) score += 55;
        else if (strstr(low, "q4_k_s") != NULL || strstr(low, "q4_0") != NULL) score += 50;
        else if (strstr(low, "iq4_xs") != NULL || strstr(low, "q5_k_m") != NULL) score += 45;
        else if (strstr(low, "q3_k_m") != NULL) score += 40;
        else if (strstr(low, "q6_k") != NULL || strstr(low, "q8_0") != NULL) score += 30;
        else if (strstr(low, "f16") != NULL || strstr(low, "bf16") != NULL) score += 10;
        else score += 20;
    } else if (is_st) {
        if (strcmp(low, "model.safetensors") == 0) score += 50;
        else score += 25;
    }

    // Préférer un fichier unique plutôt qu'un shard multi-parties (-00001-of-00003)
    if (strstr(low, "-of-") != NULL) {
        score -= 25;
    }
    // Léger bonus pour les fichiers à la racine du dépôt
    if (strchr(fname, '/') == NULL) {
        score += 5;
    }
    return score > 0 ? score : 1;
}

int phx_resolve_hf_file_url(const char* repo_id, const char* format, char* url_out, size_t url_sz) {
    if (!repo_id || !*repo_id || !is_safe_arg(repo_id)) return -1;
    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "curl -sL --max-time 15 'https://huggingface.co/api/models/%s/tree/main?recursive=true' 2>/dev/null",
             repo_id);
    char* json = read_popen_dynamic(cmd, 2 * 1024 * 1024);
    if (!json) return -1;

    char ext[32] = ".gguf";
    if (format && (strcmp(format, "safetensors") == 0 ||
                   strcmp(format, "diffusers") == 0 ||
                   strcmp(format, "exl2") == 0)) {
        strcpy(ext, ".safetensors");
    }

    char best_file[320] = "";
    int best_score = 0;
    const char* p = json;
    while ((p = strstr(p, "\"path\":\"")) != NULL) {
        p += 8;
        char fname[320];
        size_t j = 0;
        while (*p && *p != '"' && j < sizeof(fname) - 1) fname[j++] = *p++;
        fname[j] = '\0';

        int sc = score_hf_candidate(fname, ext);
        if (sc > best_score) {
            best_score = sc;
            snprintf(best_file, sizeof(best_file), "%s", fname);
        }
    }
    free(json);

    if (best_file[0] == '\0') return -1;
    char enc_path[512];
    url_encode_path(best_file, enc_path, sizeof(enc_path));
    snprintf(url_out, url_sz, "https://huggingface.co/%s/resolve/main/%s", repo_id, enc_path);
    return 0;
}

int phx_resolve_ollama_gguf_url(const char* model_spec, char* url_out, size_t url_sz, char* fname_out, size_t fname_sz) {
    if (!model_spec || !*model_spec || !is_safe_arg(model_spec)) return -1;

    char repo[160] = "";
    char tag[64] = "latest";
    const char* colon = strchr(model_spec, ':');
    if (colon) {
        size_t rlen = (size_t)(colon - model_spec);
        if (rlen >= sizeof(repo)) rlen = sizeof(repo) - 1;
        memcpy(repo, model_spec, rlen);
        repo[rlen] = '\0';
        if (*(colon + 1) != '\0') {
            strncpy(tag, colon + 1, sizeof(tag) - 1);
            tag[sizeof(tag) - 1] = '\0';
        }
    } else {
        strncpy(repo, model_spec, sizeof(repo) - 1);
        repo[sizeof(repo) - 1] = '\0';
    }
    if (repo[0] == '\0') return -1;

    char reg_repo[200];
    if (strchr(repo, '/') != NULL) {
        snprintf(reg_repo, sizeof(reg_repo), "%s", repo);
    } else {
        snprintf(reg_repo, sizeof(reg_repo), "library/%s", repo);
    }

    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "curl -sL --max-time 15 -H 'Accept: application/vnd.docker.distribution.manifest.v2+json' "
             "'https://registry.ollama.ai/v2/%s/manifests/%s' 2>/dev/null",
             reg_repo, tag);
    char* json = read_popen_dynamic(cmd, 256 * 1024);
    if (!json) return -1;

    const char* mp = strstr(json, "application/vnd.ollama.image.model");
    if (!mp) {
        free(json);
        return -1;
    }
    const char* dp = strstr(mp, "\"digest\":\"");
    if (!dp) {
        dp = strstr(mp, "\"digest\": \"");
        if (dp) dp += 11;
    } else {
        dp += 10;
    }
    if (!dp) {
        free(json);
        return -1;
    }
    char digest[128] = "";
    size_t j = 0;
    while (*dp && *dp != '"' && j < sizeof(digest) - 1) {
        digest[j++] = *dp++;
    }
    digest[j] = '\0';
    free(json);

    if (strncmp(digest, "sha256:", 7) != 0) return -1;

    snprintf(url_out, url_sz, "https://registry.ollama.ai/v2/%s/blobs/%s", reg_repo, digest);
    if (fname_out && fname_sz > 0) {
        char clean[160];
        snprintf(clean, sizeof(clean), "%s_%s", repo, tag);
        for (char* p = clean; *p; p++) {
            if (*p == '/' || *p == ':' || *p == ' ') *p = '_';
        }
        snprintf(fname_out, fname_sz, "%s.gguf", clean);
    }
    return 0;
}

static int parse_percent_from_line(const char* line) {
    if (!line) return -1;
    const char* pct = strrchr(line, '%');
    if (!pct) return -1;
    const char* p = pct - 1;
    // Ignorer la partie décimale éventuelle (ex: "42.5%")
    while (p >= line && (*p == '.' || isdigit((unsigned char)*p))) p--;
    p++;
    if (!isdigit((unsigned char)*p)) return -1;
    int val = atoi(p);
    if (val < 0) val = 0;
    if (val > 100) val = 100;
    return val;
}

static int run_downloader_child(char* const argv[], const char* label, const char* filename,
                                PhxDownloadProgressCb cb, void* user_data, int* active_pid,
                                char* last_err_out, size_t last_err_sz) {
    int pipefd[2];
    if (pipe(pipefd) != 0) return -1;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }
    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[1]);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(pipefd[1]);
    if (active_pid) *active_pid = (int)pid;

    char linebuf[512];
    size_t llen = 0;
    char chunk[256];
    ssize_t r;
    int last_pct = 0;
    if (last_err_out && last_err_sz > 0) last_err_out[0] = '\0';

    while ((r = read(pipefd[0], chunk, sizeof(chunk))) > 0) {
        for (ssize_t i = 0; i < r; i++) {
            char c = chunk[i];
            if (c == '\r' || c == '\n') {
                if (llen > 0) {
                    linebuf[llen] = '\0';
                    int pct = parse_percent_from_line(linebuf);
                    if (pct >= 0) {
                        last_pct = pct;
                        if (cb) {
                            char msg[256];
                            snprintf(msg, sizeof(msg), "[%s] %d%% - %.160s", label, pct, filename ? filename : linebuf);
                            cb(pct, msg, user_data);
                        }
                    } else if (strstr(linebuf, "ERROR") || strstr(linebuf, "error") ||
                               strstr(linebuf, "404") || strstr(linebuf, "401") ||
                               strstr(linebuf, "403") || strstr(linebuf, "failed")) {
                        if (last_err_out && last_err_sz > 0) {
                            strncpy(last_err_out, linebuf, last_err_sz - 1);
                            last_err_out[last_err_sz - 1] = '\0';
                        }
                    }
                    llen = 0;
                }
            } else if (llen + 1 < sizeof(linebuf)) {
                linebuf[llen++] = c;
            }
        }
    }
    close(pipefd[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    if (active_pid) *active_pid = 0;

    if (WIFSIGNALED(status)) {
        return -2; // Annulé par l'utilisateur
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        if (cb && last_pct < 100) {
            char msg[256];
            snprintf(msg, sizeof(msg), "[%s] 100%% - %.160s", label, filename ? filename : "OK");
            cb(100, msg, user_data);
        }
        return 0;
    }
    return -1;
}

static int ollama_daemon_reachable(void) {
    if (system("command -v ollama >/dev/null 2>&1") != 0) return 0;
    return system("curl -s --max-time 2 http://127.0.0.1:11434/api/tags >/dev/null 2>&1") == 0;
}

static int resolve_download_target(const char* source, const char* format,
                                   int* use_ollama_cli,
                                   char* url_out, size_t url_sz,
                                   char* fname_out, size_t fname_sz,
                                   char* err_out, size_t err_sz) {
    *use_ollama_cli = 0;
    url_out[0] = '\0';
    fname_out[0] = '\0';

    const char* ext_fb = (format && (strcmp(format, "safetensors") == 0 ||
                                     strcmp(format, "diffusers") == 0 ||
                                     strcmp(format, "exl2") == 0))
                         ? ".safetensors" : ".gguf";

    // Cas 1 : URL directe http(s)://
    if (strncmp(source, "http://", 7) == 0 || strncmp(source, "https://", 8) == 0) {
        if (!is_safe_url(source)) {
            snprintf(err_out, err_sz, "[DOWNLOAD] URL invalide.");
            return -1;
        }
        strncpy(url_out, source, url_sz - 1);
        url_out[url_sz - 1] = '\0';
        extract_clean_filename_from_url(source, ext_fb, fname_out, fname_sz);
        return 0;
    }

    // Cas 2 : Dépôt HuggingFace (hf:owner/repo ou owner/repo)
    const char* hf_repo = NULL;
    if (strncmp(source, "hf:", 3) == 0) {
        hf_repo = source + 3;
    } else if (strncmp(source, "ollama:", 7) != 0 && strchr(source, '/') != NULL && strchr(source, ' ') == NULL) {
        hf_repo = source;
    }
    if (hf_repo) {
        if (phx_resolve_hf_file_url(hf_repo, format, url_out, url_sz) != 0) {
            snprintf(err_out, err_sz, "[HF] Aucun fichier %s trouve dans %s.", format ? format : "gguf", hf_repo);
            return -1;
        }
        extract_clean_filename_from_url(url_out, ext_fb, fname_out, fname_sz);
        return 0;
    }

    // Cas 3 : Modèle Ollama (ollama:name ou nom simple)
    const char* ollama_name = (strncmp(source, "ollama:", 7) == 0) ? (source + 7) : source;
    if (!is_safe_arg(ollama_name)) {
        snprintf(err_out, err_sz, "[DOWNLOAD] Nom de modele invalide.");
        return -1;
    }

    // Si le daemon Ollama est réellement actif localement, utiliser `ollama pull`
    if (ollama_daemon_reachable()) {
        *use_ollama_cli = 1;
        strncpy(url_out, ollama_name, url_sz - 1);
        url_out[url_sz - 1] = '\0';
        snprintf(fname_out, fname_sz, "ollama:%s", ollama_name);
        return 0;
    }

    // Sinon, télécharger directement le GGUF depuis le registre officiel Ollama (zéro dépendance ollama CLI !)
    if (phx_resolve_ollama_gguf_url(ollama_name, url_out, url_sz, fname_out, fname_sz) == 0) {
        return 0;
    }

    // Dernier recours : rechercher automatiquement sur HuggingFace et résoudre le premier dépôt
    PhxModelSearchResult tmp[4];
    int n = phx_search_models_real(ollama_name, format ? format : "gguf", tmp, 4, NULL, 0);
    for (int i = 0; i < n; i++) {
        if (strcmp(tmp[i].source, "HF") == 0) {
            if (phx_resolve_hf_file_url(tmp[i].id, format, url_out, url_sz) == 0) {
                extract_clean_filename_from_url(url_out, ext_fb, fname_out, fname_sz);
                return 0;
            }
        }
    }

    snprintf(err_out, err_sz, "[DOWNLOAD] Impossible de resoudre '%s' sur Ollama ou HuggingFace.", ollama_name);
    return -1;
}

int phx_download_model_blocking(const char* source, const char* format,
                                PhxDownloadProgressCb cb, void* user_data,
                                int* active_pid,
                                char* saved_name_out, size_t saved_name_sz,
                                char* status_out, size_t status_sz) {
    if (!source || !*source) {
        snprintf(status_out, status_sz, "[DOWNLOAD] Selectionnez un modele ou saisissez une URL.");
        return -1;
    }
    mkdir("./models", 0755);

    if (cb) {
        char init_msg[256];
        snprintf(init_msg, sizeof(init_msg), "[DOWNLOAD] Resolution de '%s'...", source);
        cb(0, init_msg, user_data);
    }

    int use_ollama_cli = 0;
    char resolved_url[640] = "";
    char filename[256] = "";
    char err_msg[256] = "";

    if (resolve_download_target(source, format, &use_ollama_cli,
                                resolved_url, sizeof(resolved_url),
                                filename, sizeof(filename),
                                err_msg, sizeof(err_msg)) != 0) {
        snprintf(status_out, status_sz, "%s", err_msg);
        if (cb) cb(0, err_msg, user_data);
        return -1;
    }

    if (use_ollama_cli) {
        if (cb) {
            char msg[256];
            snprintf(msg, sizeof(msg), "[OLLAMA] Pull en cours : %s...", resolved_url);
            cb(1, msg, user_data);
        }
        char* argv[] = { "ollama", "pull", resolved_url, NULL };
        char child_err[256] = "";
        int rc = run_downloader_child(argv, "OLLAMA", resolved_url, cb, user_data, active_pid, child_err, sizeof(child_err));
        if (rc == 0) {
            if (saved_name_out && saved_name_sz > 0) snprintf(saved_name_out, saved_name_sz, "ollama:%s", resolved_url);
            snprintf(status_out, status_sz, "[OLLAMA] Telechargement termine : %s -> cliquez Charger", resolved_url);
            return 0;
        }
        if (rc == -2) {
            snprintf(status_out, status_sz, "[DOWNLOAD] Telechargement annule.");
            return -2;
        }
        snprintf(status_out, status_sz, "[OLLAMA] Echec pull : %.160s", child_err[0] ? child_err : resolved_url);
        return -1;
    }

    // Téléchargement HTTP(S) réel dans ./models/<filename>
    if (cb) {
        char msg[256];
        snprintf(msg, sizeof(msg), "[DOWNLOAD] Demarrage : %s", filename);
        cb(1, msg, user_data);
    }

    int rc = -1;
    char child_err[256] = "";

    // 1. Tenter aria2c (multi-connexions rapide + reprise)
    if (system("command -v aria2c >/dev/null 2>&1") == 0) {
        char* argv[] = {
            "aria2c",
            "-x", "8", "-s", "8", "-j", "8",
            "--continue=true",
            "--auto-file-renaming=false",
            "--allow-overwrite=true",
            "--max-tries=5",
            "--retry-wait=2",
            "--summary-interval=1",
            "--console-log-level=notice",
            "--show-console-readout=true",
            "-d", "./models",
            "-o", filename,
            resolved_url,
            NULL
        };
        rc = run_downloader_child(argv, "ARIA2C", filename, cb, user_data, active_pid, child_err, sizeof(child_err));
    }

    // 2. Fallback automatique sur curl si aria2c absent ou échec réseau/CDN
    if (rc == -1 && system("command -v curl >/dev/null 2>&1") == 0) {
        char full_out[512];
        snprintf(full_out, sizeof(full_out), "./models/%s", filename);
        if (cb) {
            char msg[256];
            snprintf(msg, sizeof(msg), "[CURL] Fallback telechargement : %s", filename);
            cb(1, msg, user_data);
        }
        char* argv[] = {
            "curl", "-fL", "-C", "-", "--progress-bar",
            "-o", full_out,
            resolved_url,
            NULL
        };
        rc = run_downloader_child(argv, "CURL", filename, cb, user_data, active_pid, child_err, sizeof(child_err));
    }

    if (rc == -2) {
        snprintf(status_out, status_sz, "[DOWNLOAD] Telechargement annule par l'utilisateur.");
        return -2;
    }

    char full_path[512];
    snprintf(full_path, sizeof(full_path), "./models/%s", filename);
    struct stat st;
    if (rc == 0 && stat(full_path, &st) == 0 && st.st_size > 0) {
        long mb = (long)(st.st_size / (1024 * 1024));
        if (saved_name_out && saved_name_sz > 0) {
            strncpy(saved_name_out, filename, saved_name_sz - 1);
            saved_name_out[saved_name_sz - 1] = '\0';
        }
        snprintf(status_out, status_sz, "[DOWNLOAD] Termine : %s (%ld MB) -> cliquez Charger", filename, mb);
        return 0;
    }

    snprintf(status_out, status_sz, "[DOWNLOAD] Echec : %.170s", child_err[0] ? child_err : filename);
    return -1;
}

int phx_download_model_async(const char* source, const char* format, char* status_out, size_t status_sz) {
    if (!source || !*source) {
        snprintf(status_out, status_sz, "[DOWNLOAD] Selectionnez un modele ou saisissez une URL.");
        return -1;
    }
    mkdir("./models", 0755);

    int use_ollama_cli = 0;
    char resolved_url[640] = "";
    char filename[256] = "";
    char err_msg[256] = "";

    if (resolve_download_target(source, format, &use_ollama_cli,
                                resolved_url, sizeof(resolved_url),
                                filename, sizeof(filename),
                                err_msg, sizeof(err_msg)) != 0) {
        snprintf(status_out, status_sz, "%s", err_msg);
        return -1;
    }

    if (use_ollama_cli) {
        pid_t pid = fork();
        if (pid == 0) {
            execlp("ollama", "ollama", "pull", resolved_url, (char*)NULL);
            _exit(127);
        }
        snprintf(status_out, status_sz, "[OLLAMA] Pull lance (PID=%d) : %s", (int)pid, resolved_url);
        return 0;
    }

    if (system("command -v aria2c >/dev/null 2>&1") == 0) {
        pid_t pid = fork();
        if (pid == 0) {
            execlp("aria2c", "aria2c",
                   "-x", "8", "-s", "8", "-j", "8",
                   "--continue=true",
                   "--auto-file-renaming=false",
                   "--allow-overwrite=true",
                   "-d", "./models", "-o", filename, resolved_url, (char*)NULL);
            _exit(127);
        }
        snprintf(status_out, status_sz, "[ARIA2C] Telechargement lance (PID=%d) : %s", (int)pid, filename);
        return 0;
    }

    if (system("command -v curl >/dev/null 2>&1") == 0) {
        char full_out[512];
        snprintf(full_out, sizeof(full_out), "./models/%s", filename);
        pid_t pid = fork();
        if (pid == 0) {
            execlp("curl", "curl", "-fL", "-C", "-", "-o", full_out, resolved_url, (char*)NULL);
            _exit(127);
        }
        snprintf(status_out, status_sz, "[CURL] Telechargement lance (PID=%d) : %s", (int)pid, filename);
        return 0;
    }

    snprintf(status_out, status_sz, "[DOWNLOAD] Erreur: ni aria2c ni curl n'est installe.");
    return -1;
}

static int find_llama_server_bin(char* out, size_t out_sz) {
    const char* home = getenv("HOME");
    char candidates[6][512];
    int n = 0;
    if (home) {
        snprintf(candidates[n++], sizeof(candidates[0]), "%s/.local/bin/llama-server", home);
        snprintf(candidates[n++], sizeof(candidates[0]), "%s/.local/lib/llama-cpp/llama-server", home);
    }
    snprintf(candidates[n++], sizeof(candidates[0]), "./bin/llama-server");
    snprintf(candidates[n++], sizeof(candidates[0]), "/usr/local/bin/llama-server");
    snprintf(candidates[n++], sizeof(candidates[0]), "/usr/bin/llama-server");

    for (int i = 0; i < n; i++) {
        if (access(candidates[i], X_OK) == 0) {
            snprintf(out, out_sz, "%.*s", (int)(out_sz - 1), candidates[i]);
            return 1;
        }
    }
    FILE* fp = popen("command -v llama-server 2>/dev/null", "r");
    if (fp) {
        char buf[512] = "";
        if (fgets(buf, sizeof(buf), fp)) {
            size_t len = strlen(buf);
            while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) buf[--len] = '\0';
            if (len > 0 && access(buf, X_OK) == 0) {
                snprintf(out, out_sz, "%s", buf);
                pclose(fp);
                return 1;
            }
        }
        pclose(fp);
    }
    return 0;
}

static void read_last_log_line(const char* path, char* out, size_t out_sz) {
    out[0] = '\0';
    FILE* f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (len > 0) {
            snprintf(out, out_sz, "%s", line);
        }
    }
    fclose(f);
}

int phx_load_model_real(const char* model_name, char* status_out, size_t status_sz) {
    if (!model_name || !*model_name || !is_safe_arg(model_name)) {
        snprintf(status_out, status_sz, "[LOAD] Selectionnez d'abord un modele local.");
        return -1;
    }

    // Cas 1 : Modèle Ollama -> préchargement réel dans VRAM/RAM via POST /api/generate
    if (strncmp(model_name, "ollama:", 7) == 0) {
        const char* m = model_name + 7;
        char cmd[512];
        snprintf(cmd, sizeof(cmd),
                 "curl -s --max-time 120 -H 'Content-Type: application/json' "
                 "-d '{\"model\":\"%s\",\"prompt\":\"\",\"keep_alive\":\"10m\"}' "
                 "http://127.0.0.1:11434/api/generate >/dev/null 2>&1", m);
        int rc = system(cmd);
        if (rc == 0) {
            snprintf(status_out, status_sz, "[LOAD] Modele Ollama charge : %s", m);
            return 0;
        }
        snprintf(status_out, status_sz, "[LOAD] Ollama inactif sur :11434 pour %s", m);
        return -1;
    }

    // Cas 2 : Fichier modèle local (.gguf / .safetensors / .exl2) dans ./models/ ou ~/models/
    char full_path[512] = "";
    struct stat st;
    snprintf(full_path, sizeof(full_path), "./models/%s", model_name);
    if (stat(full_path, &st) != 0) {
        const char* home = getenv("HOME");
        if (home) {
            snprintf(full_path, sizeof(full_path), "%s/models/%s", home, model_name);
        }
    }
    if (stat(full_path, &st) != 0) {
        snprintf(status_out, status_sz, "[LOAD] Fichier introuvable : %s", model_name);
        return -1;
    }

    long mb = (long)(st.st_size / (1024 * 1024));
    PhxHwStats hw;
    phx_query_hw_stats(&hw);

    size_t flen = strlen(full_path);
    if (flen > 5 && strcmp(full_path + flen - 5, ".gguf") == 0) {
        char llama_bin[512] = "";
        if (!find_llama_server_bin(llama_bin, sizeof(llama_bin))) {
            snprintf(status_out, status_sz,
                     "[LOAD] llama-server introuvable (installez-le dans ~/.local/bin/llama-server).");
            return -1;
        }

        system("pkill -TERM -f 'llama-server.*--port 8080' >/dev/null 2>&1 || true");
        struct timespec ts_stop = {0, 300000000};
        nanosleep(&ts_stop, NULL);

        // Mode grands modèles (jusqu'à 25-30+ Go) : mmap disque (sans --mlock), --no-warmup, --fit off, 1 slot, KV cache Q8_0
        int is_large_model = (mb >= 6000) || (hw.ram_total_mb > 0 && mb > (hw.ram_total_mb * 7) / 10);
        const char* ctx_str = is_large_model ? "1024" : "2048";
        const char* batch_str = is_large_model ? "128" : "512";
        const char* ubatch_str = is_large_model ? "128" : "256";
        const char* ngl_str = "0";
        if (hw.nvidia_available) {
            // Sur GPU 4 Go (ex. GTX 970) avec gros modèle 25-30 Go, décharger quelques couches seulement pour éviter OOM VRAM
            ngl_str = is_large_model ? "8" : "20";
        }

        pid_t pid = fork();
        if (pid == 0) {
            FILE* lf = fopen("/tmp/phx_llama_server.log", "w");
            if (lf) {
                dup2(fileno(lf), STDOUT_FILENO);
                dup2(fileno(lf), STDERR_FILENO);
                fclose(lf);
            }
            if (is_large_model) {
                execl(llama_bin, "llama-server",
                      "-m", full_path,
                      "--host", "127.0.0.1",
                      "--port", "8080",
                      "-c", ctx_str,
                      "-b", batch_str,
                      "-ub", ubatch_str,
                      "-np", "1",
                      "-fa", "on",
                      "-ctk", "q8_0",
                      "-ctv", "q8_0",
                      "--no-repack",
                      "--load-mode", "mmap",
                      "--lazy-mode", "on",
                      "--no-warmup",
                      "--fit", "off",
                      "-ngl", ngl_str,
                      (char*)NULL);
            } else {
                execl(llama_bin, "llama-server",
                      "-m", full_path,
                      "--host", "127.0.0.1",
                      "--port", "8080",
                      "-c", ctx_str,
                      "-b", batch_str,
                      "-ub", ubatch_str,
                      "-np", "1",
                      "-fa", "on",
                      "-ctk", "q8_0",
                      "-ctv", "q8_0",
                      "--no-warmup",
                      "--fit", "off",
                      "-ngl", ngl_str,
                      (char*)NULL);
            }
            _exit(127);
        }
        if (pid < 0) {
            snprintf(status_out, status_sz, "[LOAD] Erreur fork llama-server.");
            return -1;
        }

        // Attendre que llama-server soit prêt sur :8080/health (jusqu'à 120s pour modèles 25-30 Go)
        for (int attempt = 0; attempt < 480; attempt++) {
            int wstatus = 0;
            pid_t dead = waitpid(pid, &wstatus, WNOHANG);
            if (dead == pid) {
                char errline[180] = "";
                read_last_log_line("/tmp/phx_llama_server.log", errline, sizeof(errline));
                snprintf(status_out, status_sz, "[LOAD] Echec llama-server : %.160s",
                         errline[0] ? errline : "memoire/swap insuffisante ou modele incompatible");
                return -1;
            }
            FILE* hf = popen("curl -s --max-time 1 http://127.0.0.1:8080/health 2>/dev/null", "r");
            if (hf) {
                char hbuf[256] = "";
                size_t hn = fread(hbuf, 1, sizeof(hbuf) - 1, hf);
                hbuf[hn] = '\0';
                pclose(hf);
                if (strstr(hbuf, "\"ok\"") != NULL) {
                    snprintf(status_out, status_sz,
                             "[LOAD] Serveur IA pret (:8080, mmap%s) : %s (%ld MB)",
                             is_large_model ? "+Q8KV" : "", model_name, mb);
                    return 0;
                }
            }
            struct timespec ts_poll = {0, 250000000};
            nanosleep(&ts_poll, NULL);
        }

        snprintf(status_out, status_sz,
                 "[LOAD] llama-server demarre (PID=%d, chargement mmap) : %s (%ld MB)",
                 (int)pid, model_name, mb);
        return 0;
    }

    snprintf(status_out, status_sz, "[LOAD] Modele local actif : %s (%ld MB)", model_name, mb);
    return 0;
}

int phx_delete_real_model(const char* model_name, char* status_out, size_t status_sz) {
    if (!model_name || !*model_name || !is_safe_arg(model_name)) {
        snprintf(status_out, status_sz, "[DELETE] Aucun modele selectionne a supprimer.");
        return -1;
    }
    if (strncmp(model_name, "ollama:", 7) == 0) {
        char cmd[256];
        snprintf(cmd, sizeof(cmd), "ollama rm '%s' >/dev/null 2>&1", model_name + 7);
        int rc = system(cmd);
        snprintf(status_out, status_sz, rc == 0 ? "[OLLAMA] Modele supprime : %s" : "[OLLAMA] Echec suppression : %s", model_name + 7);
        return rc == 0 ? 0 : -1;
    }
    char path[512];
    snprintf(path, sizeof(path), "./models/%s", model_name);
    if (remove(path) == 0) {
        snprintf(status_out, status_sz, "[DELETE] Modele supprime : %s", path);
        return 0;
    }
    const char* home = getenv("HOME");
    if (home) {
        snprintf(path, sizeof(path), "%s/models/%s", home, model_name);
        if (remove(path) == 0) {
            snprintf(status_out, status_sz, "[DELETE] Modele supprime : %s", path);
            return 0;
        }
    }
    snprintf(status_out, status_sz, "[DELETE] Impossible de supprimer : %s", model_name);
    return -1;
}

// ============================================================
// 4. INFÉRENCE IA LOCALE RÉELLE (Ollama / llama-server via curl)
// ============================================================

static void json_escape(const char* src, char* dst, size_t dst_sz) {
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 2 < dst_sz; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            dst[j++] = '\\';
            dst[j++] = (char)c;
        } else if (c == '\n') {
            dst[j++] = '\\';
            dst[j++] = 'n';
        } else if (c == '\r' || c == '\t') {
            dst[j++] = ' ';
        } else if (c >= 32) {
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';
}

static int extract_json_string_field(const char* json, const char* key, char* out, size_t out_sz) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":\"", key);
    const char* p = strstr(json, pat);
    if (!p) {
        snprintf(pat, sizeof(pat), "\"%s\": \"", key);
        p = strstr(json, pat);
    }
    if (!p) return 0;
    p += strlen(pat);
    size_t j = 0;
    while (*p && *p != '"' && j + 1 < out_sz) {
        if (*p == '\\' && *(p + 1)) {
            p++;
            if (*p == 'n') out[j++] = '\n';
            else if (*p == 't') out[j++] = ' ';
            else if (*p == 'r') { /* skip */ }
            else out[j++] = *p;
        } else {
            out[j++] = *p;
        }
        p++;
    }
    out[j] = '\0';
    return j > 0;
}

int phx_ai_query_with_context(const char* system_prompt, const char* user_prompt, const char* active_model,
                              char* response_out, size_t response_sz, int* active_pid) {
    if (!user_prompt || !response_out || response_sz == 0) return -1;
    response_out[0] = '\0';

    char model_name[128] = "";
    int force_llama_server = 0;
    if (active_model && strncmp(active_model, "ollama:", 7) == 0) {
        snprintf(model_name, sizeof(model_name), "%s", active_model + 7);
    } else if (active_model && *active_model) {
        force_llama_server = 1;
    }

    if (!force_llama_server && model_name[0] == '\0') {
        FILE* tags = popen("curl -s --max-time 2 http://127.0.0.1:11434/api/tags 2>/dev/null", "r");
        if (tags) {
            char tbuf[4096] = "";
            size_t n = fread(tbuf, 1, sizeof(tbuf) - 1, tags);
            tbuf[n] = '\0';
            pclose(tags);
            extract_json_string_field(tbuf, "name", model_name, sizeof(model_name));
        }
    }

    char* esc_sys = (char*)calloc(1, 3072);
    char* esc_usr = (char*)calloc(1, 6144);
    char* payload = (char*)calloc(1, 10240);
    if (!esc_sys || !esc_usr || !payload) {
        free(esc_sys); free(esc_usr); free(payload);
        snprintf(response_out, response_sz, "Erreur memoire.");
        return -1;
    }
    json_escape((system_prompt && *system_prompt) ? system_prompt : "Tu es un assistant de code precis.", esc_sys, 3072);
    json_escape(user_prompt, esc_usr, 6144);

    const char* url = NULL;
    if (!force_llama_server && model_name[0] != '\0') {
        url = "http://127.0.0.1:11434/api/generate";
        snprintf(payload, 10240,
                 "{\"model\":\"%s\",\"system\":\"%s\",\"prompt\":\"%s\",\"stream\":false}",
                 model_name, esc_sys, esc_usr);
    } else {
        url = "http://127.0.0.1:8080/v1/chat/completions";
        snprintf(payload, 10240,
                 "{\"model\":\"%s\",\"max_tokens\":256,\"messages\":["
                 "{\"role\":\"system\",\"content\":\"%s\"},"
                 "{\"role\":\"user\",\"content\":\"%s\"}]}",
                 (active_model && *active_model) ? active_model : "local", esc_sys, esc_usr);
    }
    free(esc_sys);
    free(esc_usr);

    char req_path[128];
    snprintf(req_path, sizeof(req_path), "/tmp/phx_ai_req_%d.json", (int)getpid());
    FILE* rf = fopen(req_path, "w");
    if (!rf) {
        free(payload);
        snprintf(response_out, response_sz, "Erreur ecriture payload IA.");
        return -1;
    }
    fwrite(payload, 1, strlen(payload), rf);
    fclose(rf);
    free(payload);

    char data_arg[140];
    snprintf(data_arg, sizeof(data_arg), "@%s", req_path);

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        remove(req_path);
        snprintf(response_out, response_sz, "Erreur pipe systeme.");
        return -1;
    }

    pid_t pid = fork();
    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        execlp("curl", "curl", "-s", "--max-time", "300",
               "-H", "Content-Type: application/json",
               "--data-binary", data_arg, url, (char*)NULL);
        _exit(127);
    }
    close(pipefd[1]);
    if (active_pid) *active_pid = (int)pid;

    char* raw = (char*)calloc(1, 32768);
    if (!raw) {
        close(pipefd[0]);
        waitpid(pid, NULL, 0);
        remove(req_path);
        if (active_pid) *active_pid = 0;
        snprintf(response_out, response_sz, "Erreur memoire.");
        return -1;
    }
    size_t total = 0;
    ssize_t r;
    while ((r = read(pipefd[0], raw + total, 32767 - total)) > 0) {
        total += (size_t)r;
        if (total >= 32767) break;
    }
    raw[total] = '\0';
    close(pipefd[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    remove(req_path);
    if (active_pid) *active_pid = 0;

    if (total == 0) {
        free(raw);
        if (force_llama_server) {
            snprintf(response_out, response_sz,
                     "Serveur llama-server inactif sur :8080. Cliquez sur Charger pour demarrer le modele.");
        } else {
            snprintf(response_out, response_sz,
                     "Aucun modele charge (:8080 / :11434). Selectionnez un modele local (jusqu'a 30 Go en mmap) puis cliquez Charger.");
        }
        return -1;
    }

    int ok = 0;
    if (extract_json_string_field(raw, "response", response_out, response_sz)) {
        ok = 1;
    } else if (extract_json_string_field(raw, "content", response_out, response_sz)) {
        ok = 1;
    } else if (extract_json_string_field(raw, "reasoning_content", response_out, response_sz)) {
        ok = 1;
    } else if (extract_json_string_field(raw, "message", response_out, response_sz)) {
        ok = 1;
    } else {
        snprintf(response_out, response_sz, "%.300s", raw);
        ok = 1;
    }
    free(raw);
    return ok ? 0 : -1;
}

int phx_ai_query_real(const char* prompt, const char* active_model, char* response_out, size_t response_sz, int* active_pid) {
    return phx_ai_query_with_context(NULL, prompt, active_model, response_out, response_sz, active_pid);
}

int phx_ai_fim_complete(const char* prefix, const char* suffix, const char* active_model,
                        char* completion_out, size_t completion_sz, int* active_pid) {
    char fim_prompt[2048];
    snprintf(fim_prompt, sizeof(fim_prompt),
             "Complete UNIQUEMENT le code manquant entre PREFIX et SUFFIX (une ou deux lignes max, sans explication, sans balises markdown).\n"
             "<|fim_prefix|>\n%.900s\n<|fim_suffix|>\n%.600s\n<|fim_middle|>",
             prefix ? prefix : "", suffix ? suffix : "");
    return phx_ai_query_with_context(
        "Tu es un moteur de completion de code Fill-in-the-Middle (FIM). Renvoie uniquement le code brut a inserer.",
        fim_prompt, active_model, completion_out, completion_sz, active_pid);
}

void phx_ai_abort_pid(int pid) {
    if (pid > 0) {
        kill((pid_t)pid, SIGTERM);
    }
}

// ============================================================
// 5. PERSISTANCE RÉELLE (./data/ et ./backups/)
// ============================================================

int phx_create_real_snapshot(const char* active_file, int line_count, const PhxHwStats* hw,
                             char* out_path, size_t out_path_sz) {
    mkdir("./backups", 0755);
    time_t now = time(NULL);
    snprintf(out_path, out_path_sz, "./backups/snapshot_%ld.phx.snap", (long)now);

    FILE* f = fopen(out_path, "w");
    if (!f) return -1;
    fprintf(f, "{\n");
    fprintf(f, "  \"timestamp\": %ld,\n", (long)now);
    fprintf(f, "  \"active_file\": \"%s\",\n", active_file ? active_file : "");
    fprintf(f, "  \"line_count\": %d,\n", line_count);
    if (hw) {
        fprintf(f, "  \"gpu\": \"%s\",\n", hw->gpu_name);
        fprintf(f, "  \"gpu_temp_c\": %d,\n", hw->gpu_temp_c);
        fprintf(f, "  \"vram_used_mb\": %d,\n", hw->vram_used_mb);
        fprintf(f, "  \"vram_total_mb\": %d,\n", hw->vram_total_mb);
        fprintf(f, "  \"ram_used_mb\": %d,\n", hw->ram_used_mb);
        fprintf(f, "  \"ram_total_mb\": %d\n", hw->ram_total_mb);
    } else {
        fprintf(f, "  \"mode\": \"production\"\n");
    }
    fprintf(f, "}\n");
    fclose(f);
    return 0;
}

int phx_save_conversation_disk(int conv_id, const char* title, const char* content) {
    mkdir("./data", 0755);
    char path[256];
    snprintf(path, sizeof(path), "./data/conv_%d.phx", conv_id);
    FILE* f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "title=%s\n%s\n", title ? title : "Chat", content ? content : "");
    fclose(f);
    return 0;
}

int phx_load_conversation_disk(int conv_id, char* out_buf, size_t out_sz) {
    char path[256];
    snprintf(path, sizeof(path), "./data/conv_%d.phx", conv_id);
    FILE* f = fopen(path, "r");
    if (!f) return -1;
    size_t n = fread(out_buf, 1, out_sz - 1, f);
    out_buf[n] = '\0';
    fclose(f);
    return 0;
}

// ============================================================
// 6. AUDIO RÉEL (arecord) & SÉLECTEUR DE FICHIERS (zenity/kdialog)
// ============================================================

int phx_capture_audio_real(const char* out_wav, int seconds, char* status_out, size_t status_sz) {
    if (seconds <= 0) seconds = 3;
    mkdir("./data", 0755);
    if (system("command -v arecord >/dev/null 2>&1") != 0) {
        snprintf(status_out, status_sz, "[AUDIO] arecord introuvable sur le systeme.");
        return -1;
    }
    pid_t pid = fork();
    if (pid == 0) {
        char dur[16];
        snprintf(dur, sizeof(dur), "%d", seconds);
        execlp("arecord", "arecord", "-q", "-d", dur, "-f", "cd", out_wav, (char*)NULL);
        _exit(127);
    }
    snprintf(status_out, status_sz, "[AUDIO] Enregistrement micro reel (%ds -> %s, PID=%d)", seconds, out_wav, (int)pid);
    return 0;
}

int phx_open_file_picker_real(char* selected_path, size_t path_sz) {
    if (!selected_path || path_sz == 0) return -1;
    selected_path[0] = '\0';
    const char* cmd = NULL;
    if (system("command -v zenity >/dev/null 2>&1") == 0) {
        cmd = "zenity --file-selection --title='Phoenix IDE - Open File' 2>/dev/null";
    } else if (system("command -v kdialog >/dev/null 2>&1") == 0) {
        cmd = "kdialog --getopenfilename . 2>/dev/null";
    }
    if (!cmd) return -1;

    FILE* fp = popen(cmd, "r");
    if (!fp) return -1;
    if (fgets(selected_path, (int)path_sz, fp)) {
        size_t len = strlen(selected_path);
        while (len > 0 && (selected_path[len - 1] == '\n' || selected_path[len - 1] == '\r')) {
            selected_path[--len] = '\0';
        }
    }
    pclose(fp);
    return selected_path[0] != '\0' ? 0 : -1;
}

int phx_open_folder_picker_real(char* selected_dir, size_t dir_sz) {
    if (!selected_dir || dir_sz == 0) return -1;
    selected_dir[0] = '\0';
    const char* cmd = NULL;
    if (system("command -v zenity >/dev/null 2>&1") == 0) {
        cmd = "zenity --file-selection --directory --title='Phoenix IDE - Open Folder' 2>/dev/null";
    } else if (system("command -v kdialog >/dev/null 2>&1") == 0) {
        cmd = "kdialog --getexistingdirectory . 2>/dev/null";
    }
    if (!cmd) return -1;

    FILE* fp = popen(cmd, "r");
    if (!fp) return -1;
    if (fgets(selected_dir, (int)dir_sz, fp)) {
        size_t len = strlen(selected_dir);
        while (len > 0 && (selected_dir[len - 1] == '\n' || selected_dir[len - 1] == '\r')) {
            selected_dir[--len] = '\0';
        }
    }
    pclose(fp);
    return selected_dir[0] != '\0' ? 0 : -1;
}

static void sanitize_single_quote_arg(const char* src, char* dst, size_t dst_sz) {
    size_t j = 0;
    if (src) {
        for (size_t i = 0; src[i] && j + 1 < dst_sz; i++) {
            char c = src[i];
            if (c == '\'' || c == '\n' || c == '\r' || c == ';' || c == '`') continue;
            dst[j++] = c;
        }
    }
    dst[j] = '\0';
}

int phx_save_file_dialog_real(const char* suggested_name, char* selected_path, size_t path_sz) {
    if (!selected_path || path_sz == 0) return -1;
    selected_path[0] = '\0';
    char safe_name[192];
    sanitize_single_quote_arg((suggested_name && *suggested_name) ? suggested_name : "untitled.phx",
                              safe_name, sizeof(safe_name));
    char cmd[512];
    if (system("command -v zenity >/dev/null 2>&1") == 0) {
        snprintf(cmd, sizeof(cmd),
                 "zenity --file-selection --save --confirm-overwrite --filename='%s' --title='Phoenix IDE - Save As' 2>/dev/null",
                 safe_name);
    } else if (system("command -v kdialog >/dev/null 2>&1") == 0) {
        snprintf(cmd, sizeof(cmd), "kdialog --getsavefilename '%s' 2>/dev/null", safe_name);
    } else {
        return -1;
    }

    FILE* fp = popen(cmd, "r");
    if (!fp) return -1;
    if (fgets(selected_path, (int)path_sz, fp)) {
        size_t len = strlen(selected_path);
        while (len > 0 && (selected_path[len - 1] == '\n' || selected_path[len - 1] == '\r')) {
            selected_path[--len] = '\0';
        }
    }
    pclose(fp);
    return selected_path[0] != '\0' ? 0 : -1;
}

int phx_prompt_text_dialog_real(const char* title, const char* prompt, const char* default_val,
                                char* out, size_t out_sz) {
    if (!out || out_sz == 0) return -1;
    out[0] = '\0';
    char stitle[128], sprompt[192], sdef[192];
    sanitize_single_quote_arg(title ? title : "Phoenix IDE", stitle, sizeof(stitle));
    sanitize_single_quote_arg(prompt ? prompt : "Nom :", sprompt, sizeof(sprompt));
    sanitize_single_quote_arg(default_val ? default_val : "", sdef, sizeof(sdef));

    char cmd[768];
    if (system("command -v zenity >/dev/null 2>&1") == 0) {
        snprintf(cmd, sizeof(cmd),
                 "zenity --entry --title='%s' --text='%s' --entry-text='%s' 2>/dev/null",
                 stitle, sprompt, sdef);
    } else if (system("command -v kdialog >/dev/null 2>&1") == 0) {
        snprintf(cmd, sizeof(cmd),
                 "kdialog --title '%s' --inputbox '%s' '%s' 2>/dev/null",
                 stitle, sprompt, sdef);
    } else {
        return -1;
    }

    FILE* fp = popen(cmd, "r");
    if (!fp) return -1;
    if (fgets(out, (int)out_sz, fp)) {
        size_t len = strlen(out);
        while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r')) {
            out[--len] = '\0';
        }
    }
    pclose(fp);
    return out[0] != '\0' ? 0 : -1;
}

int phx_spawn_new_window_real(const char* profile_name, const char* work_dir) {
    char exe_path[512];
    ssize_t n = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (n <= 0) return -1;
    exe_path[n] = '\0';

    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        if (work_dir && *work_dir) {
            if (chdir(work_dir) != 0) { /* ignore */ }
        }
        if (profile_name && *profile_name) {
            setenv("PHX_PROFILE", profile_name, 1);
        }
        execl(exe_path, exe_path, (char*)NULL);
        _exit(127);
    }
    return (pid > 0) ? 0 : -1;
}

int phx_copy_to_clipboard_real(const char* text) {
    if (!text || !*text) return -1;
    const char* cmd = NULL;
    if (system("command -v wl-copy >/dev/null 2>&1") == 0) {
        cmd = "wl-copy 2>/dev/null";
    } else if (system("command -v xclip >/dev/null 2>&1") == 0) {
        cmd = "xclip -selection clipboard 2>/dev/null";
    } else if (system("command -v xsel >/dev/null 2>&1") == 0) {
        cmd = "xsel --clipboard --input 2>/dev/null";
    }
    if (!cmd) return -1;
    FILE* fp = popen(cmd, "w");
    if (!fp) return -1;
    fwrite(text, 1, strlen(text), fp);
    pclose(fp);
    return 0;
}

// ============================================================
// 7. EXÉCUTION SYSTÈME RÉELLE
// ============================================================

int phx_system_execute(const char* cmd, int async_mode) {
    if (!cmd || !*cmd) return -1;
    if (async_mode) {
        pid_t pid = fork();
        if (pid == 0) {
            execl("/bin/sh", "sh", "-c", cmd, (char*)NULL);
            _exit(127);
        }
        return (pid > 0) ? 0 : -1;
    }
    return system(cmd);
}

// ============================================================
// 8. MOTEUR LANGAGE NATUREL -> PHOENIX-LANG BOTTOM-UP 64-BIT
// ============================================================

int phx_is_natural_source(const char* src) {
    if (!src) return 0;
    const char* p = src;
    while (*p) {
        while (*p && isspace((unsigned char)*p)) p++;
        if ((unsigned char)p[0] == 0xE2 && (unsigned char)p[1] == 0x80 && (unsigned char)p[2] == 0x8B) {
            p += 3;
            continue;
        }
        if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
            p += 3;
            continue;
        }
        if ((unsigned char)p[0] == 0xC2 && (unsigned char)p[1] == 0xA0) {
            p += 2;
            continue;
        }
        if (p[0] == '/' && p[1] == '/') {
            while (*p && *p != '\n') p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(p[0] == '*' && p[1] == '/')) p++;
            if (p[0] == '*' && p[1] == '/') p += 2;
            continue;
        }
        break;
    }
    if (!*p) return 0;
    if (!isalpha((unsigned char)*p) && *p != '_') return 1;

    char tok[64];
    size_t i = 0;
    while (*p && (isalnum((unsigned char)*p) || *p == '_') && i + 1 < sizeof(tok)) {
        tok[i++] = *p++;
    }
    tok[i] = '\0';

    static const char* phx_starts[] = {
        "PROGRAM", "DATA", "RECORD", "ENUM", "CONST", "USE",
        "SILICON", "MATH", "PROC", "MAIN",
        "module", "class", "view", "component", "config", "settings",
        "type", "typedef", "import", "export", "pub", "priv", "private", "extern",
        "struct", "enum", "interface",
        "fn", "function", "process", "let", "mut", "var", "const", "static",
        "if", "while", "for", "return", "seq", "vec", "asm", "try", "panic", "defer", "match",
        "create_window", "draw_rect"
    };
    for (size_t k = 0; k < sizeof(phx_starts) / sizeof(phx_starts[0]); k++) {
        if (strcmp(tok, phx_starts[k]) == 0) return 0;
    }
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '(' || *p == '.' || *p == '=' || *p == '[' || *p == ':' || *p == '{' || *p == ';') return 0;
    return 1;
}

static void natural_normalize_ascii(const char* in, char* out, size_t out_sz) {
    size_t j = 0;
    const unsigned char* s = (const unsigned char*)in;
    while (*s && j + 1 < out_sz) {
        if (s[0] == 0xC3 && s[1] != 0) {
            unsigned char c2 = s[1];
            char repl = ' ';
            if (c2 == 0xA9 || c2 == 0xA8 || c2 == 0xAA || c2 == 0xAB ||
                c2 == 0x89 || c2 == 0x88 || c2 == 0x8A || c2 == 0x8B) repl = 'e';
            else if (c2 == 0xA0 || c2 == 0xA2 || c2 == 0xA4 ||
                     c2 == 0x80 || c2 == 0x82) repl = 'a';
            else if (c2 == 0xA7 || c2 == 0x87) repl = 'c';
            else if (c2 == 0xB4 || c2 == 0xB6 || c2 == 0x94) repl = 'o';
            else if (c2 == 0xB9 || c2 == 0xBB || c2 == 0xBC || c2 == 0x99) repl = 'u';
            else if (c2 == 0xAE || c2 == 0xAF || c2 == 0x8E) repl = 'i';
            out[j++] = repl;
            s += 2;
        } else {
            out[j++] = (char)tolower(s[0]);
            s++;
        }
    }
    out[j] = '\0';
}

static void natural_sanitize_lit(const char* in, char* out, size_t out_sz) {
    size_t j = 0;
    for (size_t i = 0; in && in[i] && j + 1 < out_sz; i++) {
        char c = in[i];
        if (c == '"' || c == '\\') continue;
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        out[j++] = c;
    }
    while (j > 0 && out[j - 1] == ' ') j--;
    out[j] = '\0';
}

static int natural_extract_numbers(const char* norm, int nums[], int max_nums) {
    int count = 0;
    const char* p = norm;
    while (*p && count < max_nums) {
        if (isdigit((unsigned char)*p) || (*p == '-' && isdigit((unsigned char)p[1]))) {
            char* endp = NULL;
            long v = strtol(p, &endp, 10);
            if (endp != p) {
                nums[count++] = (int)v;
                p = endp;
                continue;
            }
        }
        p++;
    }
    return count;
}

static int natural_extract_quoted(const char* raw, char* out, size_t out_sz) {
    const char* q1 = strchr(raw, '"');
    if (!q1) return 0;
    const char* q2 = strchr(q1 + 1, '"');
    if (!q2 || q2 <= q1 + 1) return 0;
    size_t len = (size_t)(q2 - q1 - 1);
    if (len >= out_sz) len = out_sz - 1;
    memcpy(out, q1 + 1, len);
    out[len] = '\0';
    return 1;
}

int phx_natural_to_phx(const char* prompt, int allow_ai, char* phx_out, size_t phx_sz,
                       char* engine_used, size_t eng_sz) {
    if (!prompt || !*prompt || !phx_out || phx_sz < 256) return -1;
    phx_out[0] = '\0';
    if (engine_used && eng_sz > 0) snprintf(engine_used, eng_sz, "RRA-DETERMINISTE");

    // 1. Voie IA locale (Ollama :11434 ou llama-server :8080) si demandée et active
    if (allow_ai) {
        const char* sys_prompt =
            "Tu es le compilateur Phoenix-Lang Bottom-Up 64-bit (pointeurs 8 octets). "
            "Traduis l'intention utilisateur UNIQUEMENT en code Phoenix-Lang valide sans markdown ni explication. "
            "Regles strictes : commence par PROGRAM NATURAL.AI et termine par END PROGRAM. "
            "Utilise MAIN ... HALT 0 ... END MAIN, DISPLAY \"...\", SET X TO val, COMPUTE X := expr, "
            "DO I = a TO b ... END DO, WHEN cond THEN ... OTHERWISE ... END WHEN, "
            "ARENA.CREATE(4096), ARENA.ALLOC(Z, 64), PTR.WRITE64, PTR.READ64, PTR.ADDR, PTR.SIZE(), "
            "VAULT.SEAL, VAULT.VERIFY, AFX.COMMIT, FACT, QUERY. Jamais d'accolades {} ni de point-virgule ;.";
        char ai_buf[4096];
        ai_buf[0] = '\0';
        if (phx_ai_query_with_context(sys_prompt, prompt, "", ai_buf, sizeof(ai_buf), NULL) == 0) {
            const char* start = strstr(ai_buf, "PROGRAM ");
            const char* end = start ? strstr(start, "END PROGRAM") : NULL;
            if (start && end) {
                size_t len = (size_t)((end - start) + strlen("END PROGRAM"));
                if (len + 2 < phx_sz) {
                    memcpy(phx_out, start, len);
                    phx_out[len] = '\n';
                    phx_out[len + 1] = '\0';
                    if (engine_used && eng_sz > 0) snprintf(engine_used, eng_sz, "IA-LOCALE");
                    return 0;
                }
            }
        }
    }

    // 2. Voie RRA Déterministe (hors-ligne, 0 ms, garantie 100 % compilable)
    char norm[1024];
    char clean_prompt[192];
    char quoted[192] = "";
    natural_normalize_ascii(prompt, norm, sizeof(norm));
    natural_sanitize_lit(prompt, clean_prompt, sizeof(clean_prompt));
    int has_quote = natural_extract_quoted(prompt, quoted, sizeof(quoted));
    if (has_quote) natural_sanitize_lit(quoted, quoted, sizeof(quoted));

    int nums[8] = {0};
    int n_nums = natural_extract_numbers(norm, nums, 8);

    // Intention A : Mémoire / Pointeur 8 octets / Arène / Allouer
    if (strstr(norm, "allou") || strstr(norm, "pointeur") || strstr(norm, "memoire") ||
        strstr(norm, "octet") || strstr(norm, "arene") || strstr(norm, "adresse")) {
        int bytes = (n_nums >= 1 && nums[0] >= 8 && nums[0] <= 65536) ? nums[0] : 64;
        int val   = (n_nums >= 2) ? nums[1] : 42;
        snprintf(phx_out, phx_sz,
            "// Traduit depuis langage naturel : %.140s\n"
            "PROGRAM NATURAL.MEMORY\n\n"
            "SILICON WRITE_VAL64(P: PTR64, V: I64) GIVES I64\n"
            "    MOV R1, P\n"
            "    MOV R2, V\n"
            "    STORE64 R1, R2\n"
            "    LOAD64 R0, R1\n"
            "    RET R0\n"
            "END SILICON\n\n"
            "MAIN\n"
            "    DISPLAY \"[NATURAL->PHX] Allocation memoire 64-bit (%d octets, PTR=\" + PTR.SIZE() + \"o)\"\n"
            "    SET Z TO ARENA.CREATE(4096)\n"
            "    SET P TO ARENA.ALLOC(Z, %d)\n"
            "    COMPUTE LU := WRITE_VAL64(P, %d)\n"
            "    DISPLAY \"  Adresse 64-bit : \" + PTR.ADDR(P) + \" | Valeur ecrite/lue = \" + LU\n"
            "    DISPLAY \"  Arena utilisee : \" + ARENA.USED(Z) + \" octets\"\n"
            "    HALT 0\n"
            "END MAIN\n\n"
            "END PROGRAM\n",
            clean_prompt, bytes, bytes, val);
        return 0;
    }

    // Intention B : Sécurité / Sceller / Hash / Audit Merkle / Vault
    if (strstr(norm, "scell") || strstr(norm, "hash") || strstr(norm, "sha") ||
        strstr(norm, "audit") || strstr(norm, "merkle") || strstr(norm, "vault") ||
        strstr(norm, "sign") || strstr(norm, "integrit") || strstr(norm, "secur")) {
        const char* payload = has_quote ? quoted : clean_prompt;
        snprintf(phx_out, phx_sz,
            "// Traduit depuis langage naturel : %.140s\n"
            "PROGRAM NATURAL.SECURITY\n\n"
            "MAIN\n"
            "    SET PAYLOAD TO \"%.160s\"\n"
            "    COMPUTE SHA    := VAULT.HASH(PAYLOAD)\n"
            "    COMPUTE SEAL   := VAULT.SEAL(PAYLOAD)\n"
            "    COMPUTE OK     := VAULT.VERIFY(PAYLOAD, SEAL)\n"
            "    COMPUTE MERKLE := AFX.COMMIT(950, PAYLOAD)\n"
            "    DISPLAY \"[NATURAL->PHX] Scellage cryptographique SHA-256\"\n"
            "    DISPLAY \"  SHA-256 : \" + SHA\n"
            "    DISPLAY \"  Verif   : \" + OK + \" | Merkle=\" + MERKLE\n"
            "    WHEN OK == 1 THEN\n"
            "        DISPLAY \"  STATUT  : INTEGRITE CERTIFIEE\"\n"
            "    END WHEN\n"
            "    HALT 0\n"
            "END MAIN\n\n"
            "END PROGRAM\n",
            clean_prompt, payload);
        return 0;
    }

    // Intention C : Logique / Prolog / Règle / Solvable / Humain
    if (strstr(norm, "prolog") || strstr(norm, "logiq") || strstr(norm, "solvable") ||
        strstr(norm, "socrate") || strstr(norm, "humain") || strstr(norm, "regle") ||
        strstr(norm, "verifie si")) {
        const char* subj = strstr(norm, "socrate") ? "socrate"
                         : (strstr(norm, "client") ? "CLIENT_001" : "PHOENIX_AGENT");
        const char* pred = strstr(norm, "solvable") ? "solvable" : "humain";
        snprintf(phx_out, phx_sz,
            "// Traduit depuis langage naturel : %.140s\n"
            "PROGRAM NATURAL.LOGIC\n\n"
            "MAIN\n"
            "    FACT \"%s\", \"%s\", \"VRAI\"\n"
            "    COMPUTE PROUVE := QUERY(\"%s\", \"%s\", \"VRAI\")\n"
            "    DISPLAY \"[NATURAL->PHX] Inference Prolog : %s(%s) = \" + PROUVE\n"
            "    WHEN PROUVE == 1 THEN\n"
            "        DISPLAY \"  DECISION COBOL : CONDITION PROUVEE ET AUTORISEE\"\n"
            "    OTHERWISE\n"
            "        DISPLAY \"  DECISION COBOL : CONDITION REFUSEE\"\n"
            "    END WHEN\n"
            "    HALT 0\n"
            "END MAIN\n\n"
            "END PROGRAM\n",
            clean_prompt, pred, subj, pred, subj, pred, subj);
        return 0;
    }

    // Intention D : Registres SILICON / Assembleur / Addition simple de 2 nombres
    if (strstr(norm, "registre") || strstr(norm, "silicon") || strstr(norm, "assembleur") ||
        strstr(norm, "asm") || strstr(norm, "ajoute") || strstr(norm, "additionne")) {
        int a = (n_nums >= 1) ? nums[0] : 15;
        int b = (n_nums >= 2) ? nums[1] : 27;
        snprintf(phx_out, phx_sz,
            "// Traduit depuis langage naturel : %.140s\n"
            "PROGRAM NATURAL.SILICON\n\n"
            "SILICON ADD_REG64(A: I64, B: I64) GIVES I64\n"
            "    MOV R0, A\n"
            "    ADD R0, B\n"
            "    RET R0\n"
            "END SILICON\n\n"
            "MAIN\n"
            "    COMPUTE RES := ADD_REG64(%d, %d)\n"
            "    DISPLAY \"[NATURAL->PHX] Registre SILICON R0 (%d + %d) = \" + RES\n"
            "    HALT 0\n"
            "END MAIN\n\n"
            "END PROGRAM\n",
            clean_prompt, a, b, a, b);
        return 0;
    }

    // Intention E : Somme / Calcul / Suite / Multiplication / Produit scalaire (Fortran MATH)
    if (strstr(norm, "somme") || strstr(norm, "calcul") || strstr(norm, "total") ||
        strstr(norm, "scalaire") || strstr(norm, "vecteur") || strstr(norm, "multipli") ||
        strstr(norm, "produit")) {
        if (strstr(norm, "multipli") || strstr(norm, "produit")) {
            if (strstr(norm, "scalaire")) {
                int n = (n_nums >= 1 && nums[0] >= 1 && nums[0] <= 100) ? nums[0] : 5;
                snprintf(phx_out, phx_sz,
                    "// Traduit depuis langage naturel : %.140s\n"
                    "PROGRAM NATURAL.MATH_DOT\n\n"
                    "MATH SCALAIRE_N(N: I64) GIVES I64\n"
                    "    SET VA TO MATH.VECTOR(N)\n"
                    "    SET VB TO MATH.VECTOR(N)\n"
                    "    DO PARALLEL I = 0 TO N - 1\n"
                    "        EXEC PTR.WRITE64(VA, I * 8, I + 1)\n"
                    "        EXEC PTR.WRITE64(VB, I * 8, (I + 1) * 10)\n"
                    "    END DO\n"
                    "    GIVE MATH.DOT(VA, VB, N)\n"
                    "END MATH\n\n"
                    "MAIN\n"
                    "    PERFORM R := SCALAIRE_N(%d)\n"
                    "    DISPLAY \"[NATURAL->PHX] Produit scalaire Fortran (N=%d) = \" + R\n"
                    "    HALT 0\n"
                    "END MAIN\n\n"
                    "END PROGRAM\n",
                    clean_prompt, n, n);
                return 0;
            }
            int a = (n_nums >= 1) ? nums[0] : 6;
            int b = (n_nums >= 2) ? nums[1] : 7;
            snprintf(phx_out, phx_sz,
                "// Traduit depuis langage naturel : %.140s\n"
                "PROGRAM NATURAL.MUL\n\n"
                "SILICON MUL_REG64(A: I64, B: I64) GIVES I64\n"
                "    MOV R0, A\n"
                "    MUL R0, B\n"
                "    RET R0\n"
                "END SILICON\n\n"
                "MAIN\n"
                "    COMPUTE R := MUL_REG64(%d, %d)\n"
                "    DISPLAY \"[NATURAL->PHX] Produit (%d * %d) = \" + R\n"
                "    HALT 0\n"
                "END MAIN\n\n"
                "END PROGRAM\n",
                clean_prompt, a, b, a, b);
            return 0;
        }
        int a = (n_nums >= 2) ? nums[0] : 1;
        int b = (n_nums >= 2) ? nums[1] : ((n_nums == 1 && nums[0] > 0) ? nums[0] : 10);
        if (b < a) { int t = a; a = b; b = t; }
        if (b - a > 10000) b = a + 10000;
        snprintf(phx_out, phx_sz,
            "// Traduit depuis langage naturel : %.140s\n"
            "PROGRAM NATURAL.SUM\n\n"
            "MATH SOMME_INTERVALLE(DEBUT: I64, FIN: I64) GIVES I64\n"
            "    SET ACC TO 0\n"
            "    DO I = DEBUT TO FIN\n"
            "        COMPUTE ACC := ACC + I\n"
            "    END DO\n"
            "    GIVE ACC\n"
            "END MATH\n\n"
            "MAIN\n"
            "    PERFORM TOTAL := SOMME_INTERVALLE(%d, %d)\n"
            "    DISPLAY \"[NATURAL->PHX] Somme Fortran de %d a %d = \" + TOTAL\n"
            "    HALT 0\n"
            "END MAIN\n\n"
            "END PROGRAM\n",
            clean_prompt, a, b, a, b);
        return 0;
    }

    // Intention F : Répétition / Boucle N fois
    if (strstr(norm, "fois") || strstr(norm, "repet") || strstr(norm, "boucle") || strstr(norm, "compt")) {
        int n = (n_nums >= 1 && nums[0] >= 1 && nums[0] <= 50) ? nums[0] : 5;
        const char* msg = has_quote ? quoted : "Phoenix-Lang Bottom-Up 64-bit";
        snprintf(phx_out, phx_sz,
            "// Traduit depuis langage naturel : %.140s\n"
            "PROGRAM NATURAL.LOOP\n\n"
            "MAIN\n"
            "    DO I = 1 TO %d\n"
            "        DISPLAY \"[\" + I + \"] %.140s\"\n"
            "    END DO\n"
            "    HALT 0\n"
            "END MAIN\n\n"
            "END PROGRAM\n",
            clean_prompt, n, msg);
        return 0;
    }

    // Intention G : Affichage direct / Conversation générale
    const char* msg = has_quote ? quoted : clean_prompt;
    snprintf(phx_out, phx_sz,
        "// Traduit depuis langage naturel : %.140s\n"
        "PROGRAM NATURAL.INTENT\n\n"
        "MAIN\n"
        "    SET INTENTION TO \"%.160s\"\n"
        "    COMPUTE MERKLE := AFX.COMMIT(951, INTENTION)\n"
        "    DISPLAY \"[NATURAL->PHX] \" + INTENTION\n"
        "    DISPLAY \"  Audit Merkle : \" + MERKLE\n"
        "    HALT 0\n"
        "END MAIN\n\n"
        "END PROGRAM\n",
        clean_prompt, msg);
    return 0;
}
