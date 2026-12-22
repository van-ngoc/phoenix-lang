#!/bin/bash
# PHX-CORE-V2 - Script d'installation complète 2-étapes (Bootstrap GCC -> Auto-Hébergement PHX)
# Combine install.sh (GCC -> build/phxc) + install2.sh (phxc -> phxc_native + modules .o + phx_sh)
#
# Usage :
#   ./install3.sh                      # Compile GCC + PHX et installe dans /usr/local (sudo)
#   ./install3.sh --user               # Compile GCC + PHX et installe dans ~/.local (sans sudo)
#   ./install3.sh --prefix /chemin     # Compile GCC + PHX et installe dans /chemin
#   ./install3.sh --build-only         # Compile uniquement dans build/ et build/native/

set -euo pipefail

echo "============================================================"
echo "  PHX-CORE-V2 — Installation Complète (GCC -> phxc -> PHX)  "
echo "============================================================"

# 0. Résolution automatique de la racine du dépôt (fonctionne depuis n'importe quel dossier)
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$SCRIPT_DIR"
while [ "$ROOT_DIR" != "/" ] && { [ ! -f "$ROOT_DIR/src/main.c" ] || [ ! -f "$ROOT_DIR/src/compiler/main.phx" ]; }; do
    ROOT_DIR="$(dirname "$ROOT_DIR")"
done
if [ ! -f "$ROOT_DIR/src/main.c" ] || [ ! -f "$ROOT_DIR/src/compiler/main.phx" ]; then
    echo "Erreur : racine du projet Phoenix introuvable (src/main.c ou src/compiler/main.phx manquant)." >&2
    exit 1
fi
cd "$ROOT_DIR"

PREFIX="/usr/local"
BUILD_ONLY=0
while [ $# -gt 0 ]; do
    case "$1" in
        --user)
            PREFIX="$HOME/.local"
            shift
            ;;
        --prefix)
            PREFIX="${2:?--prefix requiert un chemin}"
            shift 2
            ;;
        --prefix=*)
            PREFIX="${1#--prefix=}"
            shift
            ;;
        --build-only)
            BUILD_ONLY=1
            shift
            ;;
        -h|--help)
            echo "Usage: $0 [--user | --prefix DIR | --build-only]"
            exit 0
            ;;
        *)
            echo "Option inconnue : $1" >&2
            exit 1
            ;;
    esac
done

# 1. Vérification des prérequis
if ! command -v gcc >/dev/null 2>&1; then
    echo "Erreur : compilateur 'gcc' introuvable." >&2
    exit 1
fi

mkdir -p build build/native

# ============================================================================
# ÉTAPE 1 (comme install.sh) : Bootstrap C via GCC -> build/phxc
# ============================================================================
echo ""
echo "[Étape 1/4] Compilation du compilateur racine 'build/phxc' avec GCC..."

gcc -Isrc -Isrc/compiler -O2 -Wall -Wextra -g -pthread \
    src/main.c src/ast.c src/parser.c \
    src/compiler.c src/vm.c src/bridge.c \
    src/symbols.c src/errors.c \
    src/instructions.c src/lexer.c \
    src/semantic.c src/utils.c src/bootstrap.c \
    src/assembler.c src/ui_window.c src/prod_runtime.c \
    src/generator.c src/loader.c \
    src/compiler_utils.c src/phx.c \
    src/vault.c src/async_logger.c src/auto_fixer.c \
    src/cache_manager.c src/codegen.c src/file_io.c \
    src/hash_manager.c src/memory_manager.c \
    src/mutex.c src/native_ffi.c src/network_io.c src/network_tls.c \
    src/profiler.c src/suggest_fix.c \
    src/symbol_table.c src/syscall.c \
    src/vm_heap.c src/ide_engine.c \
    -o build/phxc -lssl -lcrypto -lglfw -lGL

PHXC="$ROOT_DIR/build/phxc"
OUT_DIR="$ROOT_DIR/build/native"
echo "  [OK] Seed C compilé : $PHXC"
"$PHXC" --version

# ============================================================================
# ÉTAPE 2 (comme install2.sh) : Auto-hébergement PHX avec build/phxc
# ============================================================================
echo ""
echo "[Étape 2/4] Compilation auto-hébergée de Phoenix-Lang avec $PHXC..."

# Compilation du compilateur lui-même (Bootstrap natif ELF)
"$PHXC" src/compiler/main.phx -o "$OUT_DIR/phxc_native" >/dev/null
echo "  [OK] $OUT_DIR/phxc_native (ELF x86_64)"

# Compilation de tous les modules du compilateur et du noyau (.o)
MODULES=(
    arena ast bootloader bootstrap bridge codegen compiler Core
    docgen exception kernel_core lexer linker memory parser
    scheduler semantic source sql std Vault vm
)
for mod in "${MODULES[@]}"; do
    "$PHXC" "src/compiler/${mod}.phx" -o "$OUT_DIR/${mod}.o" >/dev/null
done
echo "  [OK] ${#MODULES[@]} modules compilateur (.o) générés dans $OUT_DIR/"

# Compilation des applications système disponibles dans src/apps/
if [ -f "src/apps/phx_sh.phx" ]; then
    "$PHXC" src/apps/phx_sh.phx -o "$OUT_DIR/phx_sh" >/dev/null
    echo "  [OK] $OUT_DIR/phx_sh (ELF x86_64)"
fi
if [ -f "src/apps/phx_build.phx" ]; then
    "$PHXC" src/apps/phx_build.phx -o "$OUT_DIR/phx_build" >/dev/null
    echo "  [OK] $OUT_DIR/phx_build (ELF x86_64)"
fi

if [ "$BUILD_ONLY" -eq 1 ]; then
    echo ""
    echo "Build complet terminé (--build-only) : $PHXC et $OUT_DIR"
    exit 0
fi

# ============================================================================
# ÉTAPE 3 : Installation système (binaires, Std/*.phx et objets .o)
# ============================================================================
BIN_DIR="$PREFIX/bin"
INC_DIR="$PREFIX/include/phx"
LIB_DIR="$PREFIX/lib/phx"

CHECK_DIR="$PREFIX"
while [ ! -e "$CHECK_DIR" ] && [ "$CHECK_DIR" != "/" ]; do
    CHECK_DIR="$(dirname "$CHECK_DIR")"
done

SUDO=""
if [ ! -w "$CHECK_DIR" ] && [ "$(id -u)" -ne 0 ]; then
    if command -v sudo >/dev/null 2>&1; then
        SUDO="sudo"
    else
        echo "Erreur : droits insuffisants pour écrire dans '$PREFIX' (utilisez --user)." >&2
        exit 1
    fi
fi

echo ""
echo "[Étape 3/4] Installation dans $PREFIX ..."
$SUDO mkdir -p "$BIN_DIR" "$INC_DIR" "$LIB_DIR"
$SUDO install -m 755 "$PHXC" "$BIN_DIR/phxc"
$SUDO install -m 755 "$OUT_DIR/phxc_native" "$BIN_DIR/phxc_native"
if [ -f "$OUT_DIR/phx_sh" ]; then
    $SUDO install -m 755 "$OUT_DIR/phx_sh" "$BIN_DIR/phx_sh"
fi
if [ -f "$OUT_DIR/phx_build" ]; then
    $SUDO install -m 755 "$OUT_DIR/phx_build" "$BIN_DIR/phx_build"
fi
$SUDO cp "$OUT_DIR"/*.o "$LIB_DIR/"
$SUDO cp src/Std/*.phx "$INC_DIR/"

# ============================================================================
# ÉTAPE 4 : Validation finale
# ============================================================================
echo ""
echo "[Étape 4/4] Vérification de l'installation..."
"$BIN_DIR/phxc" --version
echo "PHX-CORE-V2 est compilé, auto-hébergé et opérationnel dans $PREFIX."
