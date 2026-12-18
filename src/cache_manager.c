#include <stdio.h>
#include <stdbool.h>
#include <unistd.h>

bool check_cache(const char* module_name, const char* source_hash) {
    char cache_path[256];
    snprintf(cache_path, sizeof(cache_path), ".phx_cache/%s_%s.bin", module_name, source_hash);
    return (access(cache_path, F_OK) != -1);
}

void save_to_cache(const char* module_name, const char* source_hash, void* data) {
    (void)module_name;
    (void)source_hash;
    (void)data;
}