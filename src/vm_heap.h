//vm_heat.h
#ifndef VM_HEAP_H
#define VM_HEAP_H
#include "heap.h"

//#include <stddef.h>

//#define HEAP_SIZE 65536 // 64KB


//typedef struct {
//    unsigned char* memory;
//    size_t free_ptr;
//    void* buffer;
//    size_t capacity;
//    size_t used;
//} Heap;

void* phx_alloc(Heap* h, size_t size);

#endif
