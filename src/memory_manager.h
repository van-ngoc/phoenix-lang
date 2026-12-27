#ifndef PHX_MEMORY_MANAGER_H
#define PHX_MEMORY_MANAGER_H

#include <stddef.h>
#include <stdatomic.h>

typedef struct {
    void* data;
    size_t size;
    atomic_int ref_count;
} Object;

// Alloue un objet géré par comptage de références (ref_count initial = 1)
Object* phx_rc_alloc(size_t size);

// Incrémente atomiquement le compteur de références
void retain(Object* obj);

// Décrémente le compteur et libère lorsque celui-ci atteint 0
void release(Object* obj);

// Décrémente le compteur, libère si 0, et retourne le nouveau ref_count (0 si libéré)
int phx_rc_release(Object* obj);

// Retourne le compteur de références courant (0 si obj == NULL)
int phx_rc_count(const Object* obj);

// Allocation sécurisée (quitte en cas d'OOM)
void* safe_alloc(size_t size);

#endif
