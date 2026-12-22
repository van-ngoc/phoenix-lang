
gcc -Isrc -Isrc/compiler -O2 -Wall -Wextra -g -pthread \
    src/main.c        == ok
    src/ast.c          == ok
    src/parser.c \     == ok
    src/compiler.c 
    src/vm.c          == ok
    src/bridge.c \
    src/symbols.c 
    src/errors.c \
    src/instructions.c 
    src/lexer.c \    == ok
    src/semantic.c 
    src/utils.c 
    src/bootstrap.c \  == ok 
    src/assembler.c 
    src/ui_window.c 
    src/prod_runtime.c \
    src/generator.c 
    src/loader.c \
    src/compiler_utils.c 
    src/phx.c \
    src/vault.c 
    src/async_logger.c \
    src/auto_fixer.c 
    src/cache_manager.c \
    src/codegen.c 
    src/file_io.c \
    src/hash_manager.c 
    src/memory_manager.c \
    src/mutex.c 
    src/native_ffi.c 
    src/network_io.c \
    src/profiler.c 
    src/suggest_fix.c \
    src/symbol_table.c 
    src/syscall.c \

    -o build/phxc -lssl -lcrypto -lglfw -lGL