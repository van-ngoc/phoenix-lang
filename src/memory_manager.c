
#include <stdlib.h>
#include <stdio.h>
#include <stdatomic.h>

typedef struct {
    void* data;
    atomic_int ref_count;
} Object;

// Incrémente la référence
void retain(Object* obj) {
    atomic_fetch_add(&obj->ref_count, 1);
}

// Libération déterministe
void release(Object* obj) {
    if (atomic_fetch_sub(&obj->ref_count, 1) == 1) {
        if (obj->data) free(obj->data);
        free(obj);
        printf("Mémoire libérée avec succès.\n");
    }
}

void* safe_alloc(size_t size) {
    void* ptr = malloc(size);
    if (!ptr) exit(1);
    return ptr;
}
