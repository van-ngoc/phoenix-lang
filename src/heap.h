//heap.h
#ifndef HEAP_H
#define HEAP_H

#include <stddef.h>

#define HEAP_SIZE (1024 * 64) // Définissez votre taille ici

typedef struct {
    unsigned char* memory;
    size_t free_ptr;
    size_t capacity;
} PhoenixHeap;  // <--- Vérifiez bien la présence de ce point-virgule !

void* phx_alloc(PhoenixHeap* h, size_t size);

#endif
