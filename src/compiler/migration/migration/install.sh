
#!/bin/bash
# PHX-CORE-V2 - Script d'installation native
set -e # Arrêt immédiat en cas d'erreur
echo "--- Installation de PHX-CORE-V2 ---"



# 1. Vérification des prérequis
if [ ! -d "src" ]; then
echo "Erreur : Dossier 'src' introuvable. Veuillez lancer ce script à la racine du projet."
exit 1
fi


# 2. Compilation du compilateur racine (Bootstrap)
# Utilise le compilateur actuel pour générer le binaire final 'phxc'
echo "Compilation du compilateur PHX..."
#gcc -o phxc src/compiler/main.c src/compiler/parser.c src/compiler/lexer.c src/compiler/linker.c

gcc -Isrc -Isrc/compiler -O2 -Wall -Wextra -g -pthread \
    src/main.c src/ast.c src/parser.c \
    src/compiler.c src/vm.c src/bridge.c \
    src/symbols.c src/errors.c \
    src/instructions.c src/lexer.c \
    src/semantic.c src/utils.c src/bootstrap.c \
    src/assembler.c src/ui_window.c src/prod_runtime.c \
    src/generator.c src/loader.c \
    src/compiler_utils.c src/phx.c \
    src/vault.c src/async_logger.c \
    src/auto_fixer.c src/cache_manager.c \
    src/codegen.c src/file_io.c \
    src/hash_manager.c src/memory_manager.c \
    src/mutex.c src/native_ffi.c src/network_io.c \
    src/profiler.c src/suggest_fix.c \
    src/symbol_table.c src/syscall.c \
    -o build/phxc -lssl -lcrypto -lglfw -lGL

# 3. Installation des bibliothèques système
echo "Installation des headers et bibliothèques dans /usr/local/include/phx..."
sudo mkdir -p /usr/local/include/phx
sudo cp std/*.phx /usr/local/include/phx/


# 4. Déplacement du binaire
sudo cp phxc /usr/local/bin/
echo "Installation terminée."


# 5. Test de validation
echo "Vérification de l'installation..."
phxc --version && echo "PHX-CORE-V2 est opérationnel."