#!/bin/sh
set -eu
[ "$(uname -sm)" = "Linux x86_64" ] || exit 0
cd "$(dirname "$0")/.."
phxc=${PHXC:-./build/phxc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

check_output() {
    "$phxc" "$1" -o "$tmp/test.bin" >/dev/null
    output=$("$phxc" run "$tmp/test.bin")
    [ "$(printf '%s' "$output" | tail -n 1)" = "$2" ] || {
        printf 'Sortie inattendue : %s\n' "$output" >&2
        exit 1
    }
}

check_output examples/asm_write.phx 'Bonjour Phoenix !'
cat > "$tmp/test.phx" <<'PHX'
pub fn main() -> u32 {
    @asm {
        MOV R0, 40;
        ADD R0, 2;
    }
    if (SILICON.GET(0) == 42) {
        phx_cli_print("OK ");
    }
    @asm {
        mov rax, 1
        mov rdi, 1
        mov r8, "abcdef"
        mov rsi, r8
        mov rdx, 3
        syscall
    }
    phx_cli_print(SILICON.GET(0));
    @asm {
        mov rax, 1
        mov rdx, 64
        syscall
    }
    phx_cli_print(SILICON.GET(0));
    @asm {
        mov rax, 9999
        syscall
    }
    phx_cli_print(SILICON.GET(0));
    return 0;
}
PHX
check_output "$tmp/test.phx" 'OK abc3abcdef6-38'
