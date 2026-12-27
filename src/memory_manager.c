#include "memory_manager.h"
#include <stdlib.h>
#include <stdio.h>

Object* phx_rc_alloc(size_t size) {
    if (size == 0) size = 8;
    Object* obj = (Object*)calloc(1, sizeof(Object));
    if (!obj) return NULL;
    obj->data = calloc(1, size);
    if (!obj->data) {
        free(obj);
        return NULL;
    }
    obj->size = size;
    atomic_init(&obj->ref_count, 1);
    return obj;
}

// Incrémente la référence
void retain(Object* obj) {
    if (!obj) return;
    if (atomic_load(&obj->ref_count) <= 0) return;
    atomic_fetch_add(&obj->ref_count, 1);
}

// Libération déterministe avec retour du compteur restant
int phx_rc_release(Object* obj) {
    if (!obj) return 0;
    int prev = atomic_fetch_sub(&obj->ref_count, 1);
    if (prev <= 1) {
        if (obj->data) {
            free(obj->data);
            obj->data = NULL;
        }
        obj->size = 0;
        free(obj);
        return 0;
    }
    return prev - 1;
}

void release(Object* obj) {
    if (phx_rc_release(obj) == 0) {
        printf("[MEM] Objet libéré (ref_count = 0).\n");
    }
}

int phx_rc_count(const Object* obj) {
    if (!obj) return 0;
    int c = atomic_load(&obj->ref_count);
    return (c > 0) ? c : 0;
}

void* safe_alloc(size_t size) {
    void* ptr = malloc(size);
    if (!ptr) exit(1);
    return ptr;
}
