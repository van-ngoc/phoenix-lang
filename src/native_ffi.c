#include <string.h>
#include <stdio.h>
#include "phx_errors.h"

extern void log_error(phx_error_t err);

typedef void (*NativeFunc)(int* stack, int count);

// Table de routage dynamique
typedef struct {
    char module[16];
    char function[32];
    NativeFunc handler;
} FFI_Entry;

#define MAX_FFI 128
static FFI_Entry registry[MAX_FFI];
static int registry_count = 0;

void register_native(const char* name, NativeFunc func) {
    if (registry_count < MAX_FFI) {
        strncpy(registry[registry_count].function, name, 31);
        registry[registry_count].function[31] = '\0';
        registry[registry_count].module[0] = '\0';
        registry[registry_count].handler = func;
        registry_count++;
    }
}

// Le moteur de recherche de fonctions
void call_native(char* mod, char* func, int* stack, int count) {
    for(int i=0; i < registry_count; i++) {
        if(strcmp(registry[i].module, mod) == 0 && strcmp(registry[i].function, func) == 0) {
            registry[i].handler(stack, count);
            return;
        }
    }
    log_error(ERR_NOT_FOUND);
}

extern void native_socket_create(int* stack, int count);
extern void native_socket_bind(int* stack, int count);
extern void native_socket_listen(int* stack, int count);
extern void native_socket_accept(int* stack, int count);
extern void native_socket_send(int* stack, int count);

// native_ffi.c : Enregistrement du module réseau
void register_network_module() {
    register_native("socket.create", native_socket_create);
    register_native("socket.bind",   native_socket_bind);
    register_native("socket.listen", native_socket_listen);
    register_native("socket.accept", native_socket_accept);
    register_native("socket.send",   native_socket_send);
}