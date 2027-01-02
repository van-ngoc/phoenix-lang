// Fichier vide pour satisfaire la commande de compilation phx.txt
#include "phx_errors.h"

const char* phx_get_error_string(phx_error_t err) {
    switch (err) {
        // CORE VM
        case ERR_SUCCESS:             return "Success";
        case ERR_GENERIC:             return "Generic error";
        case ERR_INVALID_OPCODE:      return "Invalid opcode encountered";
        case ERR_STACK_OVERFLOW:      return "Stack overflow";
        case ERR_STACK_UNDERFLOW:     return "Stack underflow";
        case ERR_MEMORY_CORRUPTION:   return "Memory corruption detected";
        
        // SYSTEM
        case ERR_DISK_FULL:           return "Disk full";
        case ERR_IO_ERROR:            return "I/O operation failed";
        
        // LANGUAGE / COMPILER
        case ERR_SYNTAX_ERROR:        return "Syntax error in source";
        case ERR_UNDEFINED_VARIABLE:  return "Undefined variable reference";
        case ERR_TYPE_MISMATCH:       return "Type mismatch";
        case ERR_TYPE_INFERENCE_FAIL: return "Type inference failure";
        
        // AI / TENSOR
        case ERR_QUANTIZATION:        return "Quantization error in AI model";
        case ERR_TENSOR_OVERFLOW:     return "Tensor memory overflow";
        
        default:                      return "Unknown error code";
    }
}