#!/bin/bash
# PHX-CORE-V2 - Script d'installation NATIVE (Auto-Hébergé)
set -e
echo "--- Installation Native de PHX-CORE-V2 ---"

# 0. Résolution automatique de la racine du projet (fonctionne depuis n'importe quel dossier)
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$SCRIPT_DIR"
while [ "$ROOT_DIR" != "/" ] && [ ! -f "$ROOT_DIR/src/compiler/main.phx" ]; do
    ROOT_DIR="$(dirname "$ROOT_DIR")"
done
if [ ! -f "$ROOT_DIR/src/compiler/main.phx" ]; then
    echo "Erreur : racine du projet Phoenix introuvable (src/compiler/main.phx manquant)."
    exit 1
fi
cd "$ROOT_DIR"

BUILD_ONLY=0
if [ "${1:-}" = "--build-only" ]; then
    BUILD_ONLY=1
fi

# 1. Vérification du compilateur PHX (le "Seed")
if command -v phxc &> /dev/null; then
    PHXC="$(command -v phxc)"
elif [ -x "$ROOT_DIR/build/phxc" ]; then
    PHXC="$ROOT_DIR/build/phxc"
else
    echo "Erreur : Compilateur 'phxc' introuvable."
    echo "Veuillez d'abord compiler le binaire initial avec 'make'."
    exit 1
fi

OUT_DIR="$ROOT_DIR/build/native"
mkdir -p "$OUT_DIR"

# 2. Compilation auto-hébergée du noyau et des outils
echo "Compilation native du système avec $PHXC (sortie : $OUT_DIR)..."

# Compilation du compilateur lui-même (Bootstrap complet)
"$PHXC" src/compiler/main.phx -o "$OUT_DIR/phxc_native"

# Compilation des modules du compilateur et du noyau
MODULES=(
    arena ast bootloader bootstrap bridge codegen compiler Core
    docgen exception kernel_core lexer linker memory parser
    scheduler semantic source sql std Vault vm
)
for mod in "${MODULES[@]}"; do
    "$PHXC" "src/compiler/${mod}.phx" -o "$OUT_DIR/${mod}.o"
done

# Compilation des applications système disponibles dans src/apps/
if [ -f "src/apps/phx_sh.phx" ]; then
    "$PHXC" src/apps/phx_sh.phx -o "$OUT_DIR/phx_sh"
fi
if [ -f "src/apps/phx_build.phx" ]; then
    "$PHXC" src/apps/phx_build.phx -o "$OUT_DIR/phx_build"
fi

# Compilation native de la Machine Virtuelle Phoenix-Lang (Phx-vm_phx)
if [ -d "Phx-vm_phx" ] && [ -f "Phx-vm_phx/main.phx" ]; then
    echo "Compilation native de la VM Phoenix-Lang (Phx-vm_phx)..."
    "$PHXC" -I./Phx-vm_phx -O2 -Wall -Wextra -g -pthread \
        Phx-vm_phx/loader.phx \
        Phx-vm_phx/main.phx \
        Phx-vm_phx/syscall.phx \
        Phx-vm_phx/vm.phx \
        -o "$OUT_DIR/Phx-vm_phx"
    cp "$OUT_DIR/Phx-vm_phx" "$ROOT_DIR/build/Phx-vm_phx"

    VM_MODULES=(abi bytecode compiler vm_types syscall loader vm)
    for vmod in "${VM_MODULES[@]}"; do
        if [ -f "Phx-vm_phx/${vmod}.phx" ]; then
            "$PHXC" -I./Phx-vm_phx "Phx-vm_phx/${vmod}.phx" -o "$OUT_DIR/phxvm_${vmod}.o"
        fi
    done

    if [ -f "Phx-vm_phx/virtual_machine.phx" ]; then
        "$PHXC" -I./Phx-vm_phx -O2 Phx-vm_phx/virtual_machine.phx -o "$OUT_DIR/virtual_machine_phx"
    fi
fi

echo "Compilation native terminée avec succès ($OUT_DIR)."

if [ "$BUILD_ONLY" -eq 1 ]; then
    exit 0
fi

# 3. Installation des bibliothèques système (src/Std/*.phx)
echo "Installation des modules PHX dans /usr/local/include/phx..."
sudo mkdir -p /usr/local/include/phx
sudo cp src/Std/*.phx /usr/local/include/phx/

# 4. Installation des binaires natifs (sans écraser le compilateur Seed 'phxc')
echo "Installation des binaires natifs dans /usr/local/bin..."
sudo cp "$OUT_DIR/phxc_native" /usr/local/bin/phxc_native
if [ -f "$OUT_DIR/Phx-vm_phx" ]; then
    sudo cp "$OUT_DIR/Phx-vm_phx" /usr/local/bin/Phx-vm_phx
fi
if [ -f "$OUT_DIR/virtual_machine_phx" ]; then
    sudo cp "$OUT_DIR/virtual_machine_phx" /usr/local/bin/virtual_machine_phx
fi
if [ -f "$OUT_DIR/phx_sh" ]; then
    sudo cp "$OUT_DIR/phx_sh" /usr/local/bin/phx_sh
fi
if [ -f "$OUT_DIR/phx_build" ]; then
    sudo cp "$OUT_DIR/phx_build" /usr/local/bin/phx_build
fi

echo "Installation native terminée avec succès."
