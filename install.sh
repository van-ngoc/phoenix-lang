#!/bin/sh
# Phoenix-Lang (PHX-CORE-V2) — Installateur officiel POSIX (compatible | sh)
# Dépôt : https://github.com/van-ngoc/phoenix-lang.git
#
# Usage :
#   curl -fsSL https://raw.githubusercontent.com/van-ngoc/phoenix-lang/main/install.sh | sh
#   curl -fsSL https://raw.githubusercontent.com/van-ngoc/phoenix-lang/main/install.sh | sh -s -- --user

set -eu

red="$( (/usr/bin/tput bold || :; /usr/bin/tput setaf 1 || :) 2>&- )"
plain="$( (/usr/bin/tput sgr0 || :) 2>&- )"

status() { echo ">>> $*" >&2; }
error()  { echo "${red}ERROR:${plain} $*" >&2; exit 1; }
warning(){ echo "WARNING: $*" >&2; }

available() { command -v "$1" >/dev/null 2>&1; }

REPO_SLUG="${PHX_REPO:-van-ngoc/phoenix-lang}"
BRANCH="${PHX_BRANCH:-main}"
CUSTOM_URL="${PHX_ARCHIVE_URL:-}"
SOURCE_DIR="${PHX_SOURCE_DIR:-}"
PREFIX="${PHX_PREFIX:-/usr/local}"
BUILD_ONLY=0
FORCE_LOCAL=0
FORCE_REBUILD=0
SKIP_DEPS=0
INSECURE="${PHX_INSECURE:-0}"

while [ $# -gt 0 ]; do
    case "$1" in
        --user)
            PREFIX="$HOME/.local"
            shift
            ;;
        --prefix)
            [ $# -ge 2 ] || error "--prefix requiert un chemin"
            PREFIX="$2"
            shift 2
            ;;
        --prefix=*)
            PREFIX="${1#--prefix=}"
            shift
            ;;
        --url)
            [ $# -ge 2 ] || error "--url requiert une URL .tar.gz"
            CUSTOM_URL="$2"
            shift 2
            ;;
        --url=*)
            CUSTOM_URL="${1#--url=}"
            shift
            ;;
        --source-dir)
            [ $# -ge 2 ] || error "--source-dir requiert un chemin"
            SOURCE_DIR="$2"
            shift 2
            ;;
        --source-dir=*)
            SOURCE_DIR="${1#--source-dir=}"
            shift
            ;;
        --branch)
            [ $# -ge 2 ] || error "--branch requiert un nom de branche"
            BRANCH="$2"
            shift 2
            ;;
        --branch=*)
            BRANCH="${1#--branch=}"
            shift
            ;;
        --local)
            FORCE_LOCAL=1
            shift
            ;;
        --force-rebuild|--rebuild)
            FORCE_REBUILD=1
            shift
            ;;
        --build-only)
            BUILD_ONLY=1
            shift
            ;;
        --no-deps)
            SKIP_DEPS=1
            shift
            ;;
        -k|--insecure)
            INSECURE=1
            shift
            ;;
        -h|--help)
            cat <<'EOF'
Phoenix-Lang Installer (GitHub / TNAS / Local)
Usage:
  curl -fsSL http://<IP_TNAS>:8080/install.sh | sh
  curl -fsSL https://raw.githubusercontent.com/van-ngoc/phoenix-lang/main/install.sh | sh
  sh install.sh [--user] [--prefix DIR] [--url TAR_GZ_URL] [--source-dir DIR] [--local] [--build-only] [--no-deps]
EOF
            exit 0
            ;;
        *)
            error "Option inconnue : $1"
            ;;
    esac
done

# 1. Vérification de l'OS et de l'architecture
OS="$(uname -s)"
ARCH="$(uname -m)"
[ "$OS" = "Linux" ] || error "Ce script est prévu pour Linux (détecté : $OS)."

case "$ARCH" in
    x86_64|amd64) ARCH="amd64" ;;
    aarch64|arm64) ARCH="arm64" ;;
    *) warning "Architecture non testée : $ARCH (compilation depuis les sources tentée)" ;;
esac

# Helper sudo (uniquement si non-root)
SUDO=""
if [ "$(id -u)" -ne 0 ]; then
    if available sudo; then
        SUDO="sudo"
    fi
fi

# 2. Vérification / installation des dépendances système
check_build_deps() {
    MISSING=""
    available gcc  || MISSING="$MISSING gcc"
    available make || MISSING="$MISSING make"
    available tar  || MISSING="$MISSING tar"
    [ -f /usr/include/openssl/ssl.h ] || [ -f /usr/local/include/openssl/ssl.h ] || MISSING="$MISSING openssl-dev"
    [ -f /usr/include/GLFW/glfw3.h ]  || [ -f /usr/local/include/GLFW/glfw3.h ]  || MISSING="$MISSING glfw-dev"
    [ -f /usr/include/GL/gl.h ]       || [ -f /usr/local/include/GL/gl.h ]       || MISSING="$MISSING gl-dev"
    echo "$MISSING"
}

install_missing_deps() {
    if available apt-get; then
        status "Installation des dépendances de build via apt-get..."
        $SUDO apt-get update -qq
        $SUDO apt-get install -y -qq build-essential curl libssl-dev libglfw3-dev libgl1-mesa-dev
    elif available dnf; then
        status "Installation des dépendances de build via dnf..."
        $SUDO dnf install -y gcc make curl openssl-devel glfw-devel mesa-libGL-devel
    elif available pacman; then
        status "Installation des dépendances de build via pacman..."
        $SUDO pacman -Sy --noconfirm base-devel curl openssl glfw-x11 mesa
    elif available zypper; then
        status "Installation des dépendances de build via zypper..."
        $SUDO zypper install -y gcc make curl libopenssl-devel libglfw-devel Mesa-libGL-devel
    else
        error "Dépendances manquantes ($1). Installez gcc, make, curl, openssl-dev, glfw-dev et OpenGL."
    fi
}

status "Installation de Phoenix-Lang ($OS/$ARCH)..."

# 2. Détection préalable d'un compilateur 'phxc' déjà installé sur le système
INSTALLED_PHXC=""
if [ "$FORCE_REBUILD" -eq 0 ]; then
    if available phxc; then
        INSTALLED_PHXC="$(command -v phxc)"
    elif [ -x "$PREFIX/bin/phxc" ]; then
        INSTALLED_PHXC="$PREFIX/bin/phxc"
    elif [ -x "/usr/local/bin/phxc" ]; then
        INSTALLED_PHXC="/usr/local/bin/phxc"
    elif [ -x "$HOME/.local/bin/phxc" ]; then
        INSTALLED_PHXC="$HOME/.local/bin/phxc"
    fi
fi

if [ -n "$INSTALLED_PHXC" ]; then
    status "Compilateur 'phxc' déjà installé détecté : $INSTALLED_PHXC"
    status "Mode auto-hébergé sélectionné (install2.sh) — compilation GCC ignorée."
else
    status "Compilateur 'phxc' non détecté -> installation complète depuis GCC (install.sh)."
    if [ "$SKIP_DEPS" -eq 0 ]; then
        MISSING_DEPS="$(check_build_deps)"
        if [ -n "$MISSING_DEPS" ]; then
            if [ -n "$SUDO" ] || [ "$(id -u)" -eq 0 ]; then
                install_missing_deps "$MISSING_DEPS"
            else
                error "Dépendances manquantes :$MISSING_DEPS (installez build-essential libssl-dev libglfw3-dev libgl1-mesa-dev)"
            fi
        fi
    fi
fi

# 3. Récupération des sources depuis GitHub via curl (ou sources locales avec --local)
TMP_DIR=""
cleanup() {
    if [ -n "$TMP_DIR" ] && [ -d "$TMP_DIR" ]; then
        rm -rf "$TMP_DIR"
    fi
}
trap cleanup EXIT INT TERM

if [ -n "$SOURCE_DIR" ]; then
    [ -f "$SOURCE_DIR/src/main.c" ] || error "Dossier source invalide (src/main.c introuvable dans $SOURCE_DIR)."
    SRC_DIR="$SOURCE_DIR"
    status "Utilisation du dossier source : $SRC_DIR"
elif [ "$FORCE_LOCAL" -eq 1 ] && [ -f "./src/main.c" ]; then
    SRC_DIR="$(pwd)"
    status "Utilisation des sources locales : $SRC_DIR"
else
    available curl || error "'curl' est requis pour télécharger Phoenix-Lang."
    TMP_DIR="$(mktemp -d /tmp/phoenix-lang.XXXXXX)"
    CURL_OPTS="-fsSL"
    [ "$INSECURE" -eq 1 ] && CURL_OPTS="-kfsSL"
    if [ -n "$CUSTOM_URL" ]; then
        status "Téléchargement de Phoenix-Lang depuis $CUSTOM_URL..."
        curl $CURL_OPTS "$CUSTOM_URL" -o "$TMP_DIR/src.tar.gz" || error "Échec du téléchargement : $CUSTOM_URL"
    else
        ARCHIVE_URL="https://github.com/${REPO_SLUG}/archive/refs/heads/${BRANCH}.tar.gz"
        status "Téléchargement de Phoenix-Lang depuis https://github.com/${REPO_SLUG} (${BRANCH})..."
        if ! curl $CURL_OPTS "$ARCHIVE_URL" -o "$TMP_DIR/src.tar.gz"; then
            if [ "$BRANCH" = "main" ]; then
                warning "Branche 'main' introuvable, tentative sur 'master'..."
                ARCHIVE_URL="https://github.com/${REPO_SLUG}/archive/refs/heads/master.tar.gz"
                curl $CURL_OPTS "$ARCHIVE_URL" -o "$TMP_DIR/src.tar.gz" || error "Échec du téléchargement depuis GitHub."
            else
                error "Échec du téléchargement : $ARCHIVE_URL"
            fi
        fi
    fi
    tar -xzf "$TMP_DIR/src.tar.gz" -C "$TMP_DIR"
    if [ -f "$TMP_DIR/src/main.c" ]; then
        SRC_DIR="$TMP_DIR"
    else
        SRC_DIR="$(find "$TMP_DIR" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
    fi
    [ -n "$SRC_DIR" ] && [ -f "$SRC_DIR/src/main.c" ] || error "Archive invalide (src/main.c introuvable)."
fi

cd "$SRC_DIR"

# 4. Si 'phxc' est déjà installé -> exécuter install2.sh (mode auto-hébergé)
NEED_GCC_BUILD=1
if [ -n "$INSTALLED_PHXC" ]; then
    if [ "$PREFIX" = "/usr/local" ] && [ -f "$SRC_DIR/install2.sh" ] && available bash; then
        status "Exécution de install2.sh avec $INSTALLED_PHXC..."
        if [ "$BUILD_ONLY" -eq 1 ]; then
            if bash "$SRC_DIR/install2.sh" --build-only; then
                exit 0
            fi
        else
            if bash "$SRC_DIR/install2.sh"; then
                exit 0
            fi
        fi
        warning "L'ancien 'phxc' ($INSTALLED_PHXC) n'a pas pu compiler les sources actuelles -> bascule vers le bootstrap GCC."
        INSTALLED_PHXC=""
    else
        NEED_GCC_BUILD=0
        PHXC="$INSTALLED_PHXC"
        PHX_VM=""
        OUT_DIR="$SRC_DIR/build/native"
        mkdir -p "$OUT_DIR"
    fi
fi

if [ "$NEED_GCC_BUILD" -eq 1 ]; then
    # Compilateur non installé (ou trop ancien) -> voie complète GCC : build/phxc + build/Phx-vm
    if [ "$SKIP_DEPS" -eq 0 ]; then
        MISSING_DEPS="$(check_build_deps)"
        if [ -n "$MISSING_DEPS" ]; then
            if [ -n "$SUDO" ] || [ "$(id -u)" -eq 0 ]; then
                install_missing_deps "$MISSING_DEPS"
            else
                error "Dépendances manquantes :$MISSING_DEPS (installez build-essential libssl-dev libglfw3-dev libgl1-mesa-dev)"
            fi
        fi
    fi
    mkdir -p build

    status "1) Compilation du compilateur Phoenix 'phxc'..."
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
        src/network_tls.c src/profiler.c src/suggest_fix.c \
        src/symbol_table.c src/syscall.c src/vm_heap.c \
        src/ide_engine.c \
        -o build/phxc -lssl -lcrypto -lglfw -lGL

    PHX_VM=""
    if [ -f "Phx-vm/loader.c" ] && [ -f "Phx-vm/main.c" ] && [ -f "Phx-vm/syscall.c" ] && [ -f "Phx-vm/vm.c" ]; then
        status "2) Compilation de la machine virtuelle Phoenix 'Phx-vm'..."
        gcc -I./Phx-vm -O2 -Wall -Wextra -g -pthread \
            Phx-vm/loader.c \
            Phx-vm/main.c \
            Phx-vm/syscall.c \
            Phx-vm/vm.c \
            -o build/Phx-vm
        PHX_VM="$SRC_DIR/build/Phx-vm"
    fi

    PHXC="$SRC_DIR/build/phxc"
    OUT_DIR="$SRC_DIR/build/native"
    mkdir -p "$OUT_DIR"
fi

# 5. Compilation auto-hébergée des modules PHX-CORE-V2 (sans install2.sh)
status "Compilation native des modules Phoenix-Lang (.phx)..."
if [ -f "src/compiler/main.phx" ]; then
    "$PHXC" src/compiler/main.phx -o "$OUT_DIR/phxc_native" >/dev/null
fi

for mod in arena ast bootloader bootstrap bridge codegen compiler Core \
           docgen exception kernel_core lexer linker memory parser \
           scheduler semantic source sql std Vault vm; do
    if [ -f "src/compiler/${mod}.phx" ]; then
        "$PHXC" "src/compiler/${mod}.phx" -o "$OUT_DIR/${mod}.o" >/dev/null
    fi
done

if [ -f "src/apps/phx_sh.phx" ]; then
    "$PHXC" src/apps/phx_sh.phx -o "$OUT_DIR/phx_sh" >/dev/null
fi
if [ -d "Phx-vm_phx" ] && [ -f "Phx-vm_phx/main.phx" ]; then
    status "Compilation native de la VM Phoenix-Lang (Phx-vm_phx)..."
    "$PHXC" -I./Phx-vm_phx -O2 -Wall -Wextra -g -pthread \
        Phx-vm_phx/loader.phx \
        Phx-vm_phx/main.phx \
        Phx-vm_phx/syscall.phx \
        Phx-vm_phx/vm.phx \
        -o "$OUT_DIR/Phx-vm_phx" >/dev/null
    if [ -f "Phx-vm_phx/virtual_machine.phx" ]; then
        "$PHXC" -I./Phx-vm_phx -O2 Phx-vm_phx/virtual_machine.phx -o "$OUT_DIR/virtual_machine_phx" >/dev/null
    fi
fi

if [ "$BUILD_ONLY" -eq 1 ]; then
    status "Build terminé (--build-only) : $PHXC${PHX_VM:+ et $PHX_VM}"
    exit 0
fi

# 6. Installation dans $PREFIX
BIN_DIR="$PREFIX/bin"
INC_DIR="$PREFIX/include/phx"
LIB_DIR="$PREFIX/lib/phx"

CHECK_DIR="$PREFIX"
while [ ! -e "$CHECK_DIR" ] && [ "$CHECK_DIR" != "/" ]; do
    CHECK_DIR="$(dirname "$CHECK_DIR")"
done

INSTALL_SUDO=""
if [ ! -w "$CHECK_DIR" ] && [ "$(id -u)" -ne 0 ]; then
    [ -n "$SUDO" ] || error "Droits insuffisants pour écrire dans '$PREFIX' (relancez avec --user)."
    INSTALL_SUDO="$SUDO"
fi

status "Installation dans $BIN_DIR..."
$INSTALL_SUDO mkdir -p "$BIN_DIR" "$INC_DIR" "$LIB_DIR"
if [ -z "$INSTALLED_PHXC" ]; then
    $INSTALL_SUDO install -m 755 "$PHXC" "$BIN_DIR/phxc"
fi
if [ -n "$PHX_VM" ] && [ -f "$PHX_VM" ]; then
    $INSTALL_SUDO install -m 755 "$PHX_VM" "$BIN_DIR/Phx-vm"
fi

if [ -f "$OUT_DIR/phxc_native" ]; then
    $INSTALL_SUDO install -m 755 "$OUT_DIR/phxc_native" "$BIN_DIR/phxc_native"
fi
if [ -f "$OUT_DIR/Phx-vm_phx" ]; then
    $INSTALL_SUDO install -m 755 "$OUT_DIR/Phx-vm_phx" "$BIN_DIR/Phx-vm_phx"
fi
if [ -f "$OUT_DIR/virtual_machine_phx" ]; then
    $INSTALL_SUDO install -m 755 "$OUT_DIR/virtual_machine_phx" "$BIN_DIR/virtual_machine_phx"
fi
if [ -f "$OUT_DIR/phx_sh" ]; then
    $INSTALL_SUDO install -m 755 "$OUT_DIR/phx_sh" "$BIN_DIR/phx_sh"
fi
for obj in "$OUT_DIR"/*.o; do
    [ -f "$obj" ] && $INSTALL_SUDO cp "$obj" "$LIB_DIR/"
done
if [ -d "src/Std" ]; then
    for modfile in src/Std/*.phx; do
        [ -f "$modfile" ] && $INSTALL_SUDO cp "$modfile" "$INC_DIR/"
    done
fi

status "Installation terminée !"
if [ -x "$BIN_DIR/phxc" ]; then
    "$BIN_DIR/phxc" --version
else
    "$PHXC" --version
fi

case ":$PATH:" in
    *":$BIN_DIR:"*) ;;
    *)
        warning "$BIN_DIR n'est pas encore dans votre PATH. Ajoutez :"
        echo "  export PATH=\"$BIN_DIR:\$PATH\"" >&2
        ;;
esac
