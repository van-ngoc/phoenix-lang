// src/prod_runtime.h
#ifndef PROD_RUNTIME_H
#define PROD_RUNTIME_H

#include <stddef.h>
#include <stdio.h>
#include <stdint.h>

// Magic footer pour exécutable ELF natif autonome (binaire phxc + bytecode embarqué)
#define PHX_ELF_MAGIC "PHXELF01"
#define PHX_ELF_FOOTER_SIZE 16

typedef struct {
    char gpu_name[128];
    int gpu_temp_c;
    int vram_used_mb;
    int vram_total_mb;
    int vram_percent;
    int ram_used_mb;
    int ram_total_mb;
    int nvidia_available;
} PhxHwStats;

// Packaging & chargement ELF natif autonome
int phx_write_standalone_elf(const char* out_path, const unsigned char* bytecode, size_t bytecode_len);
long phx_seek_embedded_bytecode(FILE* f, long total);
int phx_extract_embedded_bytecode(unsigned char** out_buf, size_t* out_len);

// Télémétrie matérielle réelle (nvidia-smi + /sys/class/hwmon + /proc/meminfo)
void phx_query_hw_stats(PhxHwStats* stats);
int  phx_get_gpu_temp(void);
int  phx_get_gpu_vram_percent(void);

typedef struct {
    char source[16];      // "HF" ou "OLLAMA"
    char id[160];         // ex: "Qwen/Qwen2.5-Coder-7B-Instruct-GGUF" ou "qwen2.5-coder"
    char download_url[320]; // URL directe ou nom ollama
} PhxModelSearchResult;

typedef void (*PhxDownloadProgressCb)(int percent, const char* info, void* user_data);

// Découverte / recherche / téléchargement / chargement / suppression réelle de modèles (Ollama + HuggingFace + ./models/)
int  phx_scan_real_models(char models[][128], int max_models);
int  phx_search_models_real(const char* query, const char* format, PhxModelSearchResult* results, int max_results, char* status_out, size_t status_sz);
int  phx_resolve_hf_file_url(const char* repo_id, const char* format, char* url_out, size_t url_sz);
int  phx_resolve_ollama_gguf_url(const char* model_spec, char* url_out, size_t url_sz, char* fname_out, size_t fname_sz);
int  phx_download_model_blocking(const char* source, const char* format,
                                 PhxDownloadProgressCb cb, void* user_data,
                                 int* active_pid,
                                 char* saved_name_out, size_t saved_name_sz,
                                 char* status_out, size_t status_sz);
int  phx_download_model_async(const char* source, const char* format, char* status_out, size_t status_sz);
int  phx_load_model_real(const char* model_name, char* status_out, size_t status_sz);
int  phx_delete_real_model(const char* model_name, char* status_out, size_t status_sz);

// Inférence IA locale réelle (Ollama HTTP API 127.0.0.1:11434 ou llama-server 127.0.0.1:8080)
int  phx_ai_query_real(const char* prompt, const char* active_model, char* response_out, size_t response_sz, int* active_pid);
int  phx_ai_query_with_context(const char* system_prompt, const char* user_prompt, const char* active_model,
                               char* response_out, size_t response_sz, int* active_pid);
int  phx_ai_fim_complete(const char* prefix, const char* suffix, const char* active_model,
                         char* completion_out, size_t completion_sz, int* active_pid);
void phx_ai_abort_pid(int pid);

// Persistance réelle sur disque (./data/ et ./backups/)
int  phx_create_real_snapshot(const char* active_file, int line_count, const PhxHwStats* hw,
                              char* out_path, size_t out_path_sz);
int  phx_save_conversation_disk(int conv_id, const char* title, const char* content);
int  phx_load_conversation_disk(int conv_id, char* out_buf, size_t out_sz);

// Audio réel (arecord/parec) et dialogues natifs (zenity/kdialog) + gestion fenêtres
int  phx_capture_audio_real(const char* out_wav, int seconds, char* status_out, size_t status_sz);
int  phx_open_file_picker_real(char* selected_path, size_t path_sz);
int  phx_open_folder_picker_real(char* selected_dir, size_t dir_sz);
int  phx_save_file_dialog_real(const char* suggested_name, char* selected_path, size_t path_sz);
int  phx_prompt_text_dialog_real(const char* title, const char* prompt, const char* default_val, char* out, size_t out_sz);
int  phx_spawn_new_window_real(const char* profile_name, const char* work_dir);
int  phx_copy_to_clipboard_real(const char* text);

// Exécution commande système réelle (sync / async)
int  phx_system_execute(const char* cmd, int async_mode);

// Moteur Langage Naturel -> Phoenix-Lang Bottom-Up 64-bit (Hybride IA locale + RRA déterministe)
int  phx_is_natural_source(const char* src);
int  phx_natural_to_phx(const char* prompt, int allow_ai, char* phx_out, size_t phx_sz,
                        char* engine_used, size_t eng_sz);

#endif
