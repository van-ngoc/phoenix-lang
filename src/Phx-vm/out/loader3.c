#include <stdio.h>
#include <stdbool.h>
#include "vm.h"

struct Header {
//   char magic[3];     // 'P', 'H', 'X'
    uint8_t version;   // 0x00
    uint32_t entry_point; 
    uint32_t code_size;
    uint8_t padding; // Pour aligner sur 4 octets
    uint32_t magic;
    uint32_t size;
} __attribute__((packed)); // IMPORTANT : empêche le padding du compilateur

bool vm_load_binary(VMState *vm, const char *filename) {
    vm->file = fopen(filename, "rb");
    if (!vm->file) return false;

    struct Header header;
    if (fread(&header, sizeof(struct Header), 1, vm->file) != 1) {
        fclose(vm->file);
        return false;
    }

    printf("DEBUG: Magic lu = 0x%X\n", header.magic);
    // Le curseur est maintenant positionné après l'en-tête (12 ou 13 octets)
    return true;
}
