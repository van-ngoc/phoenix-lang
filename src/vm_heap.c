//vm_heat.c
#include "heap.h"

//#include <stddef.h>


//#define HEAP_SIZE 1024 * 64 // Définissez la taille ici

// Forward declaration : on dit au compilateur "Il existe une structure nommée Heap"
//typedef struct Heap Heap;

//typedef Heap {
//    unsigned char* memory; // Le bloc de mémoire alloué
//    size_t free_ptr;       // L'offset actuel pour la prochaine allocation
//    size_t capacity;       // Taille totale du heap
//} Heap;


void* phx_alloc(PhoenixHeap* h, size_t size) {
     if (h->free_ptr + size > HEAP_SIZE) {
        return NULL; // ERR_OOM
      }
     void* ptr = (void*)&h->memory[h->free_ptr];
     h->free_ptr += size;
     return ptr;
}

//typedef struct {
//    unsigned char* memory; // Le bloc de mémoire alloué
//    size_t free_ptr;       // L'offset actuel pour la prochaine allocation
//    size_t capacity;       // Taille totale du heap
//} Heap;

//void* phx_alloc(Heap* h, size_t size);

//#endif
