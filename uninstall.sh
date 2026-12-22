#!/bin/sh
# Phoenix-Lang (PHX-CORE-V2) — Désinstallateur officiel POSIX (compatible | sh)
# Supprime les binaires, bibliothèques et modules installés par install.sh et install2.sh :
#   phxc, Phx-vm, phx-vm, phoenix_vm, phxc_native, phx_sh, phx_build,
#   <prefix>/include/phx, <prefix>/lib/phx
#
# Usage :
#   sh uninstall.sh                       # Détecte et désinstalle dans /usr/local et ~/.local
#   sh uninstall.sh --user                # Désinstalle uniquement dans ~/.local (sans sudo)
#   sh uninstall.sh --prefix /chemin      # Désinstalle dans un préfixe personnalisé
#   sh uninstall.sh --dry-run             # Affiche ce qui serait supprimé sans rien effacer
#   sh uninstall.sh --clean-build         # Supprime aussi ./build si exécuté dans le dépôt
#   curl -fsSL https://raw.githubusercontent.com/van-ngoc/phoenix-lang/main/uninstall.sh | sh

set -eu

status()  { echo ">>> $*" >&2; }
warning() { echo "WARNING: $*" >&2; }
error()   { echo "ERROR: $*" >&2; exit 1; }
available() { command -v "$1" >/dev/null 2>&1; }

CUSTOM_PREFIX=""
USER_ONLY=0
DRY_RUN=0
CLEAN_BUILD=0

while [ $# -gt 0 ]; do
    case "$1" in
        --user)
            USER_ONLY=1
            shift
            ;;
        --prefix)
            [ $# -ge 2 ] || error "--prefix requiert un chemin"
            CUSTOM_PREFIX="$2"
            shift 2
            ;;
        --prefix=*)
            CUSTOM_PREFIX="${1#--prefix=}"
            shift
            ;;
        --all)
            USER_ONLY=0
            CUSTOM_PREFIX=""
            shift
            ;;
        --clean-build)
            CLEAN_BUILD=1
            shift
            ;;
        --dry-run|-n)
            DRY_RUN=1
            shift
            ;;
        -h|--help)
            cat <<'EOF'
Phoenix-Lang Uninstaller (phxc + Phx-vm + install2.sh)
Usage:
  sh uninstall.sh [--user] [--prefix DIR] [--all] [--clean-build] [--dry-run]
EOF
            exit 0
            ;;
        *)
            error "Option inconnue : $1"
            ;;
    esac
done

SUDO=""
if [ "$(id -u)" -ne 0 ] && available sudo; then
    SUDO="sudo"
fi

REMOVED_COUNT=0

uninstall_prefix() {
    P="$1"
    [ -n "$P" ] || return 0
    [ -d "$P" ] || return 0

    BIN_DIR="$P/bin"
    INC_DIR="$P/include/phx"
    LIB_DIR="$P/lib/phx"

    # Vérifier s'il y a au moins un fichier/dossier Phoenix dans ce préfixe
    FOUND=0
    for b in phxc Phx-vm phx-vm phoenix_vm Phx-vm_phx virtual_machine_phx phxc_native phx_sh phx_build; do
        if [ -e "$BIN_DIR/$b" ] || [ -L "$BIN_DIR/$b" ]; then
            FOUND=1
        fi
    done
    [ -d "$INC_DIR" ] && FOUND=1
    [ -d "$LIB_DIR" ] && FOUND=1

    if [ "$FOUND" -eq 0 ]; then
        return 0
    fi

    RM_SUDO=""
    if [ ! -w "$P" ] && [ "$(id -u)" -ne 0 ]; then
        if [ "$DRY_RUN" -eq 0 ]; then
            [ -n "$SUDO" ] || error "Droits insuffisants pour désinstaller dans '$P' (relancez avec sudo ou --user)."
            RM_SUDO="$SUDO"
        fi
    fi

    status "Désinstallation de Phoenix-Lang dans $P..."

    for b in phxc Phx-vm phx-vm phoenix_vm Phx-vm_phx virtual_machine_phx phxc_native phx_sh phx_build; do
        TARGET="$BIN_DIR/$b"
        if [ -e "$TARGET" ] || [ -L "$TARGET" ]; then
            if [ "$DRY_RUN" -eq 1 ]; then
                echo "  [dry-run] rm -f $TARGET"
            else
                $RM_SUDO rm -f "$TARGET"
                echo "  Supprimé : $TARGET"
            fi
            REMOVED_COUNT=$((REMOVED_COUNT + 1))
        fi
    done

    for d in "$INC_DIR" "$LIB_DIR"; do
        if [ -d "$d" ]; then
            if [ "$DRY_RUN" -eq 1 ]; then
                echo "  [dry-run] rm -rf $d"
            else
                $RM_SUDO rm -rf "$d"
                echo "  Supprimé : $d"
            fi
            REMOVED_COUNT=$((REMOVED_COUNT + 1))
        fi
    done
}

if [ -n "$CUSTOM_PREFIX" ]; then
    uninstall_prefix "$CUSTOM_PREFIX"
elif [ "$USER_ONLY" -eq 1 ]; then
    uninstall_prefix "$HOME/.local"
else
    uninstall_prefix "/usr/local"
    uninstall_prefix "$HOME/.local"
fi

if [ "$CLEAN_BUILD" -eq 1 ] && [ -d "./build" ] && [ -f "./src/main.c" ]; then
    if [ "$DRY_RUN" -eq 1 ]; then
        echo "  [dry-run] rm -rf ./build"
    else
        rm -rf ./build
        echo "  Supprimé : ./build"
    fi
    REMOVED_COUNT=$((REMOVED_COUNT + 1))
fi

if [ "$REMOVED_COUNT" -eq 0 ]; then
    status "Aucune installation de Phoenix-Lang (phxc / Phx-vm) trouvée."
elif [ "$DRY_RUN" -eq 1 ]; then
    status "Simulation terminée ($REMOVED_COUNT élément(s) seraient supprimés)."
else
    status "Désinstallation terminée ($REMOVED_COUNT élément(s) supprimés)."
fi
