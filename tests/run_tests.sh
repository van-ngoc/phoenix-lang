#!/bin/sh
# Suite de tests automatisés & de conformité Phoenix-Lang (EBNF / SEMANTIQUE / ABI / FORMAT_BYTECODE v2.3)
set -u

PHXC="./build/phxc"
PHXVM="./build/phx-vm"
PASS=0
FAIL=0
TMPDIR_TESTS=$(mktemp -d /tmp/phx_tests_XXXXXX)

cleanup() {
    rm -rf "$TMPDIR_TESTS"
}
trap cleanup EXIT

ok() {
    PASS=$((PASS + 1))
    printf "[PASS] %s\n" "$1"
}

fail() {
    FAIL=$((FAIL + 1))
    printf "[FAIL] %s\n" "$1" >&2
}

run_valid_phx() {
    name="$1"
    expected="$2"
    src="$TMPDIR_TESTS/$name.phx"
    bin="$TMPDIR_TESTS/$name.bin"
    cat > "$src"
    if ! "$PHXC" "$src" "$TMPDIR_TESTS/$name" >/dev/null 2>&1; then
        fail "$name (compilation échouée)"
        return
    fi
    out=$("$PHXVM" "$bin" 2>&1)
    rc=$?
    if [ "$rc" -eq 0 ] && echo "$out" | grep -q "$expected"; then
        ok "$name"
    else
        fail "$name (rc=$rc, attendu '$expected', reçu: $out)"
    fi
}

run_rejected_compile() {
    name="$1"
    expected_err="$2"
    src="$TMPDIR_TESTS/$name.phx"
    cat > "$src"
    out=$("$PHXC" --check "$src" 2>&1)
    rc=$?
    if [ "$rc" -ne 0 ] && echo "$out" | grep -q "$expected_err"; then
        ok "$name"
    else
        fail "$name (attendu rejet '$expected_err', rc=$rc, sortie: $out)"
    fi
}

run_rejected_runtime() {
    name="$1"
    expected_err="$2"
    src="$TMPDIR_TESTS/$name.phx"
    bin="$TMPDIR_TESTS/$name.bin"
    cat > "$src"
    if ! "$PHXC" "$src" "$TMPDIR_TESTS/$name" >/dev/null 2>&1; then
        # Peut déjà échouer à l'exécution pendant phxc <src> <out> ; on vérifie le .bin si présent
        true
    fi
    out=$("$PHXVM" "$bin" 2>&1)
    rc=$?
    if [ "$rc" -ne 0 ] && echo "$out" | grep -q "$expected_err"; then
        ok "$name"
    else
        fail "$name (attendu rejet runtime '$expected_err', rc=$rc, sortie: $out)"
    fi
}

echo "=== Phoenix-Lang Automated & Conformance Test Suite ==="

# 1. Vérification binaires & --version
if [ -x "$PHXC" ] && [ -x "$PHXVM" ] && "$PHXC" --version >/dev/null 2>&1 && "$PHXVM" --version >/dev/null 2>&1; then
    ok "1. Binaires phxc et phx-vm opérationnels (--version)"
else
    fail "1. Binaires phxc / phx-vm absents ou --version en échec"
fi

# 2. Diagnostics fichier:ligne:colonne + trace d'import
cat > "$TMPDIR_TESTS/bad_sub.phx" <<'EOF'
module Sub {
    fn ok() { let a = 1; }
    fn broken() {
        let x = + ;
    }
}
EOF
cat > "$TMPDIR_TESTS/root.phx" <<'EOF'
import "bad_sub.phx";
fn main() { ok(); }
EOF
OUT_DIAG=$("$PHXC" --check "$TMPDIR_TESTS/root.phx" 2>&1)
RC_DIAG=$?
if [ "$RC_DIAG" -ne 0 ] && echo "$OUT_DIAG" | grep -q "bad_sub.phx:4:17:" && echo "$OUT_DIAG" | grep -q "note: importé depuis"; then
    ok "2. Diagnostics précis fichier:ligne:colonne + contexte d'import"
else
    fail "2. Diagnostics attendus absents (rc=$RC_DIAG): $OUT_DIAG"
fi

# 3. Gestion mémoire : ARENA.RESET() invalidation générationnelle
run_valid_phx "3a_arena_reset_catch" "V1=12345 BEFORE=1 AFTER=0 CAUGHT=18" <<'EOF'
fn main() {
    let a = ARENA.CREATE(128);
    let p = ARENA.ALLOC(a, 16);
    PTR.WRITE64(p, 0, 12345);
    let v1 = PTR.READ64(p, 0);
    let valid_before = PTR.IS_VALID(p);
    ARENA.RESET(a);
    let valid_after = PTR.IS_VALID(p);
    let caught = 0;
    try {
        let bad = PTR.READ64(p, 0);
        printf("BAD=%d\n", bad);
    } catch err {
        caught = err;
    }
    printf("V1=%d BEFORE=%d AFTER=%d CAUGHT=%d\n", v1, valid_before, valid_after, caught);
}
EOF

run_rejected_runtime "3b_arena_reset_fatal" "use-after-reset" <<'EOF'
fn main() {
    let a = ARENA.CREATE(64);
    let p = ARENA.ALLOC(a, 8);
    ARENA.RESET(a);
    let v = PTR.READ64(p, 0);
    printf("SHOULD_NOT_REACH=%d\n", v);
}
EOF

# 4. Comptage de références (memory_manager.c) + détection UAF & double-free
run_valid_phx "4_refcount_uaf_df" "RC=1,2,1,0 MID=777 VALID=0 UAF=18 DF=18" <<'EOF'
fn main() {
    let p = MEM.ALLOC_RC(16);
    let c1 = MEM.REFCOUNT(p);
    let c2 = MEM.RETAIN(p);
    PTR.WRITE64(p, 0, 777);
    let c3 = MEM.RELEASE(p);
    let v_mid = PTR.READ64(p, 0);
    let c4 = MEM.RELEASE(p);
    let valid_end = PTR.IS_VALID(p);
    let caught_uaf = 0;
    try { let dead = PTR.READ64(p, 0); } catch e { caught_uaf = e; }
    let m = malloc(16);
    free(m);
    let caught_df = 0;
    try { free(m); } catch e2 { caught_df = e2; }
    printf("RC=%d,%d,%d,%d MID=%d VALID=%d UAF=%d DF=%d\n", c1, c2, c3, c4, v_mid, valid_end, caught_uaf, caught_df);
}
EOF

# 5. CLI --prod + binaire autonome ELF
cat > "$TMPDIR_TESTS/test_prod.phx" <<'EOF'
fn main() {
    let x = 21 * 2;
    printf("PROD_OK=%d\n", x);
}
EOF
OUT_BUILD=$("$PHXC" build "$TMPDIR_TESTS/test_prod.phx" --target x86_64-linux-gnu --prod --output "$TMPDIR_TESTS/app_prod" 2>&1)
RC_BUILD=$?
if [ "$RC_BUILD" -eq 0 ] && [ -x "$TMPDIR_TESTS/app_prod" ] && "$TMPDIR_TESTS/app_prod" 2>&1 | grep -q "PROD_OK=42"; then
    ok "5. Build --prod génère un exécutable ELF fonctionnel (PROD_OK=42)"
else
    fail "5. Build --prod en échec (rc=$RC_BUILD): $OUT_BUILD"
fi

# 6. Opération GPU honnête
run_valid_phx "6_gpu_honest" "GPU_AVAIL=0 GPU_ALLOC=0" <<'EOF'
fn main() {
    let avail = GPU.is_available();
    let res = GPU.alloc_memory("512MB");
    printf("GPU_AVAIL=%d GPU_ALLOC=%d\n", avail, res);
}
EOF
if "$PHXVM" "$TMPDIR_TESTS/6_gpu_honest.bin" 2>&1 | grep -q "Non implémenté"; then
    ok "6b. GPU.alloc_memory() signale explicitement 'Non implémenté'"
else
    fail "6b. Message 'Non implémenté' absent pour GPU.alloc_memory()"
fi

# 7. Serveur LSP JSON-RPC 2.0 (phxc --lsp)
OUT_LSP=$(python3 - "$PHXC" "$TMPDIR_TESTS" <<'PY'
import json, subprocess, sys, os
phxc, tdir = sys.argv[1], sys.argv[2]
p = subprocess.Popen([phxc, "--lsp", tdir], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
def send(msg):
    body = json.dumps(msg).encode("utf-8")
    p.stdin.write(f"Content-Length: {len(body)}\r\n\r\n".encode("ascii") + body)
    p.stdin.flush()
def recv():
    hdr = b""
    while b"\r\n\r\n" not in hdr:
        ch = p.stdout.read(1)
        if not ch: return None
        hdr += ch
    length = 0
    for line in hdr.decode("ascii").split("\r\n"):
        if line.lower().startswith("content-length:"):
            length = int(line.split(":", 1)[1].strip())
    return json.loads(p.stdout.read(length).decode("utf-8"))

send({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"rootUri":"file://"+tdir}})
r1 = recv()
send({"jsonrpc":"2.0","method":"initialized","params":{}})
uri = "file://" + os.path.join(tdir, "lsp_err.phx")
send({"jsonrpc":"2.0","method":"textDocument/didOpen","params":{"textDocument":{"uri":uri,"languageId":"phoenix","version":1,"text":"fn main() {\n    let a = 1;\n    let b = + ;\n}\n"}}})
r_diag = recv()
send({"jsonrpc":"2.0","id":2,"method":"shutdown","params":None})
r2 = recv()
send({"jsonrpc":"2.0","method":"exit"})
p.wait(timeout=5)
diags = (r_diag or {}).get("params", {}).get("diagnostics", [])
ok = (p.returncode == 0 and r1 and "result" in r1 and len(diags) >= 1 and diags[0]["range"]["start"]["line"] == 2 and diags[0]["range"]["start"]["character"] == 12)
print("LSP_OK" if ok else f"LSP_FAIL:{diags}")
sys.exit(0 if ok else 1)
PY
)
if [ $? -eq 0 ] && echo "$OUT_LSP" | grep -q "LSP_OK"; then
    ok "7. Serveur LSP (phxc --lsp) diagnostics JSON-RPC exacts (0-based 2:12)"
else
    fail "7. Échec test LSP: $OUT_LSP"
fi

# --- CONFORMITÉ SEMANTIQUE.md / EBNF.md / ABI.md / FORMAT_BYTECODE.md (Valide + Rejeté) ---

# C1. Séparation instructions & continuation multi-lignes
run_valid_phx "C1_valid_stmt_sep" "TOTAL=30" <<'EOF'
fn main() {
    let a = 1; let b = 2;
    let total = (a +
                 b) * 10
    printf("TOTAL=%d\n", total);
}
EOF
run_rejected_compile "C1_reject_stmt_sep" "LANG ERROR 40" <<'EOF'
fn main() {
    let a = 1 + ;
}
EOF

# C2. Types & littéraux numériques harmonisés (0b, 0x, _, scientifique, as i32)
run_valid_phx "C2_valid_literals" "N=155" <<'EOF'
fn main() {
    let mask = 0b1010_0101;
    let hex  = 0x0F;
    let sci  = 1.5e2;
    let n    = (sci as i32) + (mask & hex);
    printf("N=%d\n", n);
}
EOF
run_rejected_compile "C2_reject_cast" "LANG ERROR 40" <<'EOF'
fn main() {
    let x = 10 as ;
}
EOF

# C3. Arithmétique (shifts sûrs, modulo, division/modulo par 0)
run_valid_phx "C3_valid_arith" "ARITH=16,2,9" <<'EOF'
fn main() {
    let sh = 1 << 4;
    let m  = 17 % 5;
    let caught = 0;
    try { let z = 10 / 0; } catch err { caught = err; }
    printf("ARITH=%d,%d,%d\n", sh, m, caught);
}
EOF
run_rejected_runtime "C3_reject_mod_zero" "VM ERROR 9" <<'EOF'
fn main() {
    let boom = 10 % 0;
    printf("%d\n", boom);
}
EOF

# C4. Mémoire, null deref (ERR_NULL_DEREF=11) & free sur arène (ERR_MEMORY_CORRUPTION=18)
run_valid_phx "C4_valid_abi_ptr" "SZ=8 SUM=300" <<'EOF'
fn main() {
    let sz = PTR.SIZE();
    let p  = MEM.ALLOC_RC(16);
    PTR.WRITE64(p, 0, 100);
    PTR.WRITE64(p, 8, 200);
    let sum = PTR.READ64(p, 0) + PTR.READ64(p, 8);
    MEM.RELEASE(p);
    printf("SZ=%d SUM=%d\n", sz, sum);
}
EOF
run_rejected_runtime "C4_reject_null_deref" "VM ERROR 11" <<'EOF'
fn main() {
    let p = null;
    let v = PTR.READ64(p, 0);
    printf("%d\n", v);
}
EOF
run_rejected_runtime "C4_reject_free_arena" "VM ERROR 18" <<'EOF'
fn main() {
    let a = ARENA.CREATE(64);
    let p = ARENA.ALLOC(a, 8);
    free(p);
}
EOF

# C5. Portée & immutabilité de const
run_valid_phx "C5_valid_const_let" "RES=110" <<'EOF'
const LIMIT = 100;
fn main() {
    let x = 10;
    x = x + LIMIT;
    printf("RES=%d\n", x);
}
EOF
run_rejected_compile "C5_reject_const_assign" "LANG ERROR 44" <<'EOF'
const LIMIT = 100;
fn main() {
    LIMIT = 200;
}
EOF

# C6. Fonctions & récursion
run_valid_phx "C6_valid_recursion" "FACT=120" <<'EOF'
fn fact(n: i32) -> i32 {
    if (n <= 1) { return 1; }
    return n * fact(n - 1);
}
fn main() { printf("FACT=%d\n", fact(5)); }
EOF
run_rejected_compile "C6_reject_fn_name" "LANG ERROR 40" <<'EOF'
fn (x: i32) { return x; }
EOF

# C7. Modules & visibilité priv
run_valid_phx "C7_valid_priv_internal" "ANS=42" <<'EOF'
module MathBox {
    priv fn secret() -> i32 { return 7; }
    pub fn answer() -> i32 { return MathBox.secret() * 6; }
}
fn main() { printf("ANS=%d\n", MathBox.answer()); }
EOF
run_rejected_compile "C7_reject_priv_external" "LANG ERROR 45" <<'EOF'
module MathBox {
    priv fn secret() -> i32 { return 7; }
}
fn main() { MathBox.secret(); }
EOF

# C8. Erreurs & defer LIFO sur return anticipé
run_valid_phx "C8_valid_defer_lifo" "D2;D1;R=99" <<'EOF'
fn compute() -> i32 {
    defer printf("D1;");
    defer printf("D2;");
    return 99;
}
fn main() {
    let r = compute();
    printf("R=%d\n", r);
}
EOF
run_rejected_compile "C8_reject_defer_undef" "LANG ERROR 41" <<'EOF'
fn main() {
    defer printf("%d\n", unknown_var);
    let x = 1;
}
EOF

# C9. Tableaux, structures & for (...) explicite
run_valid_phx "C9_valid_struct_arr_for" "S=7 A=20 F=6" <<'EOF'
struct Point { x: i32; y: i32; }
fn main() {
    let p = Point { x: 3, y: 4 };
    let arr = [10, 20, 30];
    let sum = 0;
    for (let i = 0; i < 4; i = i + 1) {
        sum = sum + i;
    }
    printf("S=%d A=%d F=%d\n", p.x + p.y, arr[1], sum);
}
EOF
run_rejected_compile "C9_reject_array_comma" "LANG ERROR 40" <<'EOF'
fn main() {
    let arr = [10 20];
}
EOF

# C10. Closures & interfaces
run_valid_phx "C10_valid_closure_iface" "OK=1" <<'EOF'
interface Printable { fn show(); }
fn apply(cb: fn(i32) -> i32) -> i32 { return 1; }
fn main() {
    let f = |x| { return x + 1; };
    printf("OK=%d\n", apply(f));
}
EOF
run_rejected_compile "C10_reject_closure_undef" "LANG ERROR 41" <<'EOF'
fn main() {
    let f = |x| { return x + unknown_var; };
}
EOF

# C11. Blocs d'intention seq / vec
run_valid_phx "C11_valid_seq" "SEQ=5" <<'EOF'
fn main() {
    seq { let a = 5; printf("SEQ=%d\n", a); }
}
EOF
run_rejected_compile "C11_reject_seq_brace" "LANG ERROR 40" <<'EOF'
fn main() {
    seq let a = 1;
}
EOF

# C12. Mode langage naturel pré-lexical
if "$PHXC" --natural "Calcule la somme de 1 à 10" --no-ai --check >/dev/null 2>&1; then
    ok "C12_valid_natural_mode"
else
    fail "C12_valid_natural_mode"
fi
run_rejected_compile "C12_reject_mixed_prose" "LANG ERROR 4" <<'EOF'
fn main() { calcule la somme sans syntaxe }
EOF

# C13. Format Bytecode PHXB v2.3 (valide + en-tête corrompu rejeté)
if python3 - "$TMPDIR_TESTS/C1_valid_stmt_sep.bin" <<'PY'
import struct, sys
with open(sys.argv[1], "rb") as f:
    hdr = f.read(276)
magic = hdr[0:4]
maj, minv, flags, hsz, entry, cwords = struct.unpack("<HHIIII", hdr[4:24])
assert magic == b"PHXB", f"magic={magic}"
assert (maj, minv, flags, hsz, entry) == (2, 3, 3, 276, 0), (maj, minv, flags, hsz, entry)
assert cwords > 0
PY
then
    ok "C13_valid_phxb_header (PHXB v2.3, LE, 276B)"
else
    fail "C13_valid_phxb_header"
fi

python3 -c '
import sys
with open(sys.argv[1], "wb") as f:
    f.write(b"BAD!" + b"\x00" * 300)
' "$TMPDIR_TESTS/bad_hdr.bin"
OUT_BADHDR=$("$PHXVM" "$TMPDIR_TESTS/bad_hdr.bin" 2>&1)
RC_BADHDR=$?
if [ "$RC_BADHDR" -ne 0 ] && echo "$OUT_BADHDR" | grep -q "SYS ERROR 27"; then
    ok "C13_reject_bad_header (ERR_INVALID_HEADER=27)"
else
    fail "C13_reject_bad_header (rc=$RC_BADHDR): $OUT_BADHDR"
fi

# C14. Séparation UI déclarative (ex: Phoenix-Claw) vs UI IDE (phoenix-code-ide-21)
cat > "$TMPDIR_TESTS/C14_decl_ui.phx" <<'EOF'
fn main() {
    let app = WindowManager.create_window("Phoenix-Claw", 1600, 1000) {
        vsync: true;
    };
    app.render(Panel("Phoenix-Claw | Obsidian") {
        Label("Agent Omni — inference not connected");
        Label("GGUF — no model loaded");
    });
    return 0;
}
EOF
"$PHXC" "$TMPDIR_TESTS/C14_decl_ui.phx" "$TMPDIR_TESTS/C14_decl_ui" >/dev/null 2>&1
OUT_DECL=$(DISPLAY="" WAYLAND_DISPLAY="" "$PHXVM" "$TMPDIR_TESTS/C14_decl_ui.bin" 2>&1)
if echo "$OUT_DECL" | grep -q "Rendu déclaratif (3 widgets) sur 'Phoenix-Claw'"; then
    ok "C14a_declarative_ui_mode (Phoenix-Claw -> mode déclaratif 3 widgets)"
else
    fail "C14a_declarative_ui_mode (sortie: $OUT_DECL)"
fi

cat > "$TMPDIR_TESTS/C14_ide_ui.phx" <<'EOF'
fn main() {
    let app = Window.create("phoenix-code-ide-21", 1920, 1080);
    app.render(UI.init_layout());
    return 0;
}
EOF
"$PHXC" "$TMPDIR_TESTS/C14_ide_ui.phx" "$TMPDIR_TESTS/C14_ide_ui" >/dev/null 2>&1
OUT_IDE=$(DISPLAY="" WAYLAND_DISPLAY="" "$PHXVM" "$TMPDIR_TESTS/C14_ide_ui.bin" 2>&1)
if echo "$OUT_IDE" | grep -q "Rendu du layout IDE #1 sur 'phoenix-code-ide-21'"; then
    ok "C14b_ide_ui_mode (phoenix-code-ide-21 -> mode IDE préservé)"
else
    fail "C14b_ide_ui_mode (sortie: $OUT_IDE)"
fi

# 14. Non-régression Phx-vm_phx/*.phx
PHXVM_OK=1
for f in Phx-vm_phx/*.phx; do
    [ -e "$f" ] || continue
    if ! "$PHXC" --check "$f" >/dev/null 2>&1; then
        fail "14. Régression --check sur $f"
        PHXVM_OK=0
    fi
done
if [ "$PHXVM_OK" -eq 1 ]; then
    ok "14. Non-régression Phx-vm_phx/*.phx (--check 100% valide)"
fi

echo "=== Résultat : $PASS réussis, $FAIL échecs ==="
[ "$FAIL" -eq 0 ]
