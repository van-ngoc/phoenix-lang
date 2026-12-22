//phx_errors.h
#ifndef PHX_ERRORS_H
#define PHX_ERRORS_H

typedef enum {
     /* 1. CORE VM ERRORS (0–19) */
    ERR_SUCCESS               = 0,
    ERR_GENERIC               = 1,
    ERR_NOT_FOUND             = 2,
    ERR_NO_DATA               = 3,
    ERR_ACCESS                = 4,
    ERR_OOM                   = 5,
    ERR_INVALID_OPCODE        = 6,
    ERR_STACK_OVERFLOW        = 7,
    ERR_STACK_UNDERFLOW       = 8,
    ERR_DIVIDE_BY_ZERO        = 9,
    ERR_IP_OUT_OF_BOUNDS      = 10,
    ERR_NULL_DEREF            = 11,
    ERR_TYPE_MISMATCH         = 12,
    ERR_ASSERT_FAIL           = 13,
    ERR_BYTECODE_CORRUPT      = 14,
    ERR_ILLEGAL_INSTRUCTION   = 15,
    ERR_CALL_STACK_CORRUPT    = 16,
    ERR_UNIMPLEMENTED_OPCODE  = 17,
    ERR_MEMORY_CORRUPTION     = 18,
    ERR_INTERNAL_VM_FAULT     = 19,

    /* 2. SYSTEM ERRORS (20–39) */
    ERR_PROCESS_TERMINATED    = 20,
    ERR_TIMEOUT               = 21,
    ERR_PERMISSION_DENIED     = 22,
    ERR_RESOURCE_EXHAUSTED    = 23,
    ERR_DISK_FULL             = 24,
    ERR_IO_ERROR              = 25,
    ERR_FILE_CORRUPT          = 26,
    ERR_INVALID_HEADER        = 27,
    ERR_VERSION_MISMATCH      = 28,
    ERR_DEPENDENCY_FAIL       = 29,

    /* 3. PHX LANGUAGE / COMPILER ERRORS (40–59) */
    ERR_SYNTAX_ERROR          = 40,
    ERR_UNDEFINED_VARIABLE    = 41,
    ERR_REDEFINITION          = 42,
    ERR_TYPE_INFERENCE_FAIL   = 43,
    ERR_INVALID_ASSIGNMENT    = 44,
    ERR_SCOPE_ERROR           = 45,
    ERR_FUNCTION_MISMATCH     = 46,
    ERR_RETURN_MISSING        = 47,
    ERR_MODULE_NOT_FOUND      = 48,
    ERR_IMPORT_FAIL           = 49,

    /* 4. ADVANCED / FUTURE (60–79) */
    ERR_JIT_FAILURE           = 60,
    ERR_GC_FAILURE            = 61,
    ERR_OPTIMIZATION_FAIL     = 62,
    ERR_THREAD_DEADLOCK       = 63,
    ERR_RACE_CONDITION        = 64,
    ERR_FFI_FAILURE           = 65,
    ERR_NATIVE_LINK_FAIL      = 66,

    /* 5. AI / TENSOR (80–99) */
    ERR_QUANTIZATION          = 80,
    ERR_DIM_MISMATCH          = 81,
    ERR_TENSOR_OVERFLOW       = 82,
    ERR_MODEL_CORRUPT         = 83,
    ERR_GPU_FAILURE           = 84,
    ERR_MEMORY_TRANSFER_FAIL  = 85
} phx_error_t;

typedef struct {
    int code;
    const char* message;
    const char* suggestion;
} Diagnostic;

const char* phx_get_error_string(phx_error_t err);
Diagnostic get_diagnostic(phx_error_t err);

#endif
