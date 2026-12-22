
// ============================================================================
//
// PHOENIX VIRTUAL MACHINE (VM) V2 - ENTRÉES/SORTIES ET SYSCALLS
// ============================================================================
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define RAM_SIZE 8192
#define REG_SIZE 1024
#define STACK_SIZE 256

// Définition de la structure de la Machine Virtuelle
typedef struct {
    uint8_t *code;
    size_t code_size;
    uint32_t ip;
    // Instruction Pointer
    uint32_t stack[STACK_SIZE];
    uint32_t sp;
    // Stack Pointer
    uint32_t registers[REG_SIZE];
    uint32_t call_stack[STACK_SIZE];
    uint32_t csp;
    // Call Stack Pointer
    uint32_t ram[RAM_SIZE];
    uint32_t arena_offset;
} VirtualMachine;

// Fonction utilitaire pour lire un entier 32 bits (Big Endian) depuis le bytecode
uint32_t read_u32(const uint8_t *code, uint32_t *ip) {
    uint32_t val = (code[*ip] << 24) | (code[*ip + 1] << 16) | (code[*ip + 2] << 8) | code[*ip + 3];
    *ip += 4;
    return val;
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        printf("Usage: %s <fichier.bin>\n", argv[0]);
        return 1;
    }

    // 1. Chargement du fichier binaire Phoenix (.bin)
    FILE *file = fopen(argv[1], "rb");
    if (!file) {
        printf("Erreur : Impossible d'ouvrir le fichier %s\n", argv[1]);
        return 1;
    }

    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);

    uint8_t *binary_code = malloc(file_size);
    fread(binary_code, 1, file_size, file);
    fclose(file);

    // 2. Initialisation de la Machine Virtuelle
    VirtualMachine vm = {0};
    vm.code = binary_code;
    vm.code_size = file_size;
    vm.arena_offset = 1000; // L'arène commence à l'adresse 1000 en RAM
    
    int running = 1;
    uint32_t ret_val = 0;
    
    printf("[Phoenix VM] Lancement du moteur physique en C...\n");
   
    // 3. Boucle de décodage des OpCodes (Fetch-Decode-Execute)
    while (running && vm.ip < vm.code_size) {
        uint8_t op = vm.code[vm.ip++];

        switch (op) {
            case 0x00: // OP_HALT
            running = 0;
            break;

            case 0x01: // OP_CONST
            vm.stack[vm.sp++] = read_u32(vm.code, &vm.ip);
            break;

            case 0x10: // OP_ADD
            vm.stack[vm.sp - 2] = vm.stack[vm.sp - 2] + vm.stack[vm.sp - 1];
            vm.sp--;
            break;

            case 0x11: // OP_SUB
                vm.stack[vm.sp - 2] = vm.stack[vm.sp - 2] - vm.stack[vm.sp - 1];
                vm.sp--;
                break;

            case 0x12: // OP_MUL
                vm.stack[vm.sp - 2] = vm.stack[vm.sp - 2] * vm.stack[vm.sp - 1];
                vm.sp--;
                break;

            case 0x13: // OP_DIV
                vm.stack[vm.sp - 2] = vm.stack[vm.sp - 2] / vm.stack[vm.sp - 1];
                vm.sp--;
                break;

            case 0x14: // OP_EQ
                vm.stack[vm.sp - 2] = (vm.stack[vm.sp - 2] == vm.stack[vm.sp - 1]) ? 1 : 0;
                vm.sp--;
                break;

            case 0x20: // OP_STORE
                vm.registers[vm.code[vm.ip++]] = vm.stack[--vm.sp];
                break;

            case 0x21: // OP_LOAD
                vm.stack[vm.sp++] = vm.registers[vm.code[vm.ip++]];
                break;

            case 0x40: { // OP_JIF_F
                uint32_t tgt = read_u32(vm.code, &vm.ip);
                if (vm.stack[--vm.sp] == 0) {
                    vm.ip = tgt;
                }
                break;
            }

            case 0x41: // OP_JUMP
                vm.ip = read_u32(vm.code, &vm.ip);
                break;

            case 0x50: { // OP_CALL
                uint32_t tgt = read_u32(vm.code, &vm.ip);
                vm.call_stack[vm.csp++] = vm.ip;
                vm.ip = tgt;
                break;
            }

            case 0x60: // OP_LOAD_IND
                vm.stack[vm.sp - 1] = vm.ram[vm.stack[vm.sp - 1]];
                break;

            case 0x61: { // OP_STORE_IND
                uint32_t addr = vm.stack[--vm.sp];
                vm.ram[addr] = vm.stack[--vm.sp];
                break;
            }

            case 0x62: { // OP_ALLOC
                uint32_t size = vm.stack[vm.sp - 1];
                vm.stack[vm.sp - 1] = vm.arena_offset;
                vm.arena_offset += size;
                if (vm.arena_offset > RAM_SIZE) {
                    printf("[Erreur] RAM Out of Memory dans l'arène.\n");
                    return 2;
                }
                break;
            }

            case 0x30: // OP_RET
                ret_val = (vm.sp > 0) ? vm.stack[vm.sp - 1] : 0;
                if (vm.csp > 0) {
                    vm.ip = vm.call_stack[--vm.csp];
                } else {
                    running = 0;
                }
                break;

            // --- NOUVEAUX OPCODES DE SYSCALLS SYSTÈME ---
            case 0x70: { // OP_PRINT_CHAR
                uint32_t ascii_code = vm.stack[--vm.sp];
                putchar((char)ascii_code);
                fflush(stdout);
                break;
            }

            case 0x71: { // OP_WRITE_FILE
                uint32_t taille = vm.stack[--vm.sp];
                uint32_t adresse_tampon = vm.stack[--vm.sp];
                
                // Écriture brute locale dans "projet_phoenix.bin"
                FILE *out = fopen("projet_phoenix.bin", "wb");
                if (out) {
                    for (uint32_t i = 0; i < taille; i++) {
                        uint8_t byte = (uint8_t)(vm.ram[adresse_tampon + i] & 0xFF);
                        fputc(byte, out);
                    }
                    fclose(out);
                }
                vm.stack[vm.sp++] = 1; // Retourne 1 pour indiquer le succès
                break;
            }
            
            default:
                printf("Opcode inconnu rencontré : 0x%02X à l'adresse 0x%04X\n", op, vm.ip - 1);
                running = 0;
                break;
            }
        }

        printf("--> [Phoenix VM] Machine virtuelle arrêtée nativement.\n");
        printf("--> Registre de sortie global (EAX) = %u\n", ret_val);
        
        free(binary_code);
        return 0;
}