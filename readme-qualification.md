

            Qualification du compilateur lui-même



mkdir -p qualification/compiler

Test 01 — Source valide
Fichier : qualification/compiler/valid.phx


cat > qualification/compiler/valid.phx <<'EOF'
fn main() {
    return 0;
}
EOF

Test 02 — Erreur syntaxique
Fichier : qualification/compiler/invalid_syntax.phx


cat > qualification/compiler/invalid_syntax.phx <<'EOF'
fn main( {
    let = ;
EOF

Test 03 — Symbole inexistant
Fichier : qualification/compiler/invalid_semantic.phx


cat > qualification/compiler/invalid_semantic.phx <<'EOF'
fn main() {
    return phoenix_symbol_inexistant_987654();
}
EOF

Test 04 — Incompatibilité de type
Fichier : qualification/compiler/invalid_type.phx


cat > qualification/compiler/invalid_type.phx <<'EOF'
fn main() -> int {
    return "Phoenix";
}
EOF

Exécution des quatre tests


for file in qualification/compiler/*.phx; do
    echo
    echo "=== TEST : $file ==="

    timeout 15s phxc --check "$file"

    rc=$?
    echo "Code retour : $rc"
done



---------------------


Vérification du nouvel inventaire réel

echo "=== PHOENIX ENGINE INVENTORY ==="

echo "Familles de moteurs :"
find Engine -mindepth 1 -maxdepth 1 -type d | wc -l

echo "Répertoires :"
find Engine -type d | wc -l

echo "Fichiers Phoenix-lang :"
find Engine -type f -name '*.phx' | wc -l

echo "Lignes sources :"
find Engine -type f -name '*.phx' -print0 |
    xargs -0 -r cat | wc -l

echo "Fichiers vides :"
find Engine -type f -name '*.phx' -empty | wc -l

echo "Taille totale :"
du -sh Engine



-------------------


Qualification des 42 nouveaux domaines Web


cat > qualification/qualify-web-engines.sh <<'EOF'
#!/usr/bin/env bash

set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1

DOMAINS=(
    Web3DViewport
    WebAudioWaveform
    WebBillingMetered
    WebCalendarSched
    WebCaptchaTurnstile
    WebChartCrosshair
    WebCodeEditorIDE
    WebCollaborativeDoc
    WebColorPicker
    WebCommandPalette
    WebCookieConsentCMP
    WebCRDTStore
    WebDataGridVirtual
    WebDesignTokens
    WebDragZoomMap
    WebFeatureFlags
    WebFileUploader
    WebGameLobbyUI
    WebGraphQLClient
    WebIndexedDBSync
    WebKanbanBoard
    WebLiveStreaming
    WebMapTileEngine
    WebMarkdownPreview
    WebMediaCapture
    WebNotifications
    WebPasskeysWebAuthn
    WebPdfViewer
    WebPushMessaging
    WebRichMediaFeed
    WebServiceWorkerSW
    WebSplitPaneIDE
    WebSpreadsheetGrid
    WebStateMachine
    WebTerminalEmulator
    WebTimelineGantt
    WebTourOnboarding
    WebVideoPlayer
    WebVideoTimeline
    WebVoiceChatRTC
    WebWhiteboardCollab
    WebWorkflowBuilder
)

REPORT=$(mktemp -d "$ROOT/qualification/web-XXXXXXXX")

mkdir -p "$REPORT/logs"

EXPECTED=168
TOTAL=0
PASS=0
FAIL=0
TIMEOUT=0
ABNORMAL=0
MISSING=0
COUNT_ERRORS=0

phxc --version > "$REPORT/compiler.txt"
sha256sum "$(command -v phxc)" >> "$REPORT/compiler.txt"

printf 'file\tstatus\texit_code\n' > "$REPORT/results.tsv"
printf 'domain\tmodules\tstatus\n' > "$REPORT/domains.tsv"

echo "=========================================="
echo " PHOENIX WEB ENGINE QUALIFICATION"
echo "=========================================="
echo "Domaines attendus : ${#DOMAINS[@]}"
echo "Modules attendus  : $EXPECTED"

for DOMAIN in "${DOMAINS[@]}"; do

    DIR="Engine/$DOMAIN"

    echo
    echo "=== $DOMAIN ==="

    if [ ! -d "$DIR" ]; then
        echo "[MISSING] $DIR"
        MISSING=$((MISSING + 1))

        printf '%s\t0\tMISSING\n' "$DOMAIN" \
            >> "$REPORT/domains.tsv"

        continue
    fi

    COUNT=$(find "$DIR" -type f -name '*.phx' | wc -l)

    echo "Modules détectés : $COUNT / 4"

    if [ "$COUNT" -ne 4 ]; then
        COUNT_ERRORS=$((COUNT_ERRORS + 1))
        DOMAIN_STATUS="COUNT_MISMATCH"
    else
        DOMAIN_STATUS="COUNT_OK"
    fi

    printf '%s\t%s\t%s\n' \
        "$DOMAIN" "$COUNT" "$DOMAIN_STATUS" \
        >> "$REPORT/domains.tsv"

    while IFS= read -r -d '' FILE; do

        TOTAL=$((TOTAL + 1))

        LOG="$REPORT/logs/${FILE#Engine/}.log"

        mkdir -p "$(dirname "$LOG")"

        timeout -k 5s 30s phxc --check "$FILE" \
            > "$LOG" 2>&1

        RC=$?

        case "$RC" in
            0)
                STATUS="PASS"
                PASS=$((PASS + 1))
                ;;
            1)
                STATUS="FAIL"
                FAIL=$((FAIL + 1))
                ;;
            124)
                STATUS="TIMEOUT"
                TIMEOUT=$((TIMEOUT + 1))
                ;;
            *)
                STATUS="ABNORMAL"
                ABNORMAL=$((ABNORMAL + 1))
                ;;
        esac

        printf '[%03d/%03d] %-10s %s\n' \
            "$TOTAL" "$EXPECTED" "$STATUS" "$FILE"

        printf '%s\t%s\t%s\n' \
            "$FILE" "$STATUS" "$RC" \
            >> "$REPORT/results.tsv"

    done < <(
        find "$DIR" -type f -name '*.phx' -print0 |
            sort -z
    )

done

{
    echo
    echo "=========================================="
    echo " PHOENIX WEB QUALIFICATION REPORT"
    echo "=========================================="
    echo "Date               : $(date -Iseconds)"
    echo "Expected domains   : ${#DOMAINS[@]}"
    echo "Expected modules   : $EXPECTED"
    echo "Checked modules    : $TOTAL"
    echo "PASS               : $PASS"
    echo "FAIL               : $FAIL"
    echo "TIMEOUT            : $TIMEOUT"
    echo "ABNORMAL           : $ABNORMAL"
    echo "MISSING DOMAINS    : $MISSING"
    echo "COUNT ERRORS       : $COUNT_ERRORS"

    awk -v p="$PASS" -v t="$EXPECTED" \
        'BEGIN {
            printf "Expected coverage  : %.2f%%\n", p/t*100
        }'

} | tee "$REPORT/summary.txt"

echo "Rapport : $REPORT"

if [ "$TOTAL" -eq "$EXPECTED" ] &&
   [ "$PASS" -eq "$EXPECTED" ] &&
   [ "$MISSING" -eq 0 ] &&
   [ "$COUNT_ERRORS" -eq 0 ]; then

    echo "[QUALIFICATION] PASS"
    exit 0
fi

echo "[QUALIFICATION] FAIL"
exit 1
EOF

chmod +x qualification/qualify-web-engines.sh

--


Exécution

./qualification/qualify-web-engines.sh



----------------




Vérification du test Hardness modifié

phxc --check tests/hardness_domains.phx

echo "Code retour : $?"


----------


phxc --check tests/hardness_domains.phx

echo "Code retour : $?"


----------------


Classification des codes d'erreur

grep -rhE \
    '^\[(LANG|VM) ERROR [0-9]+\]' \
    "$REPORT/logs" |
    sort |
    uniq -c |
    sort -nr


-----------------


Extraction de tous les diagnostics

while IFS= read -r FILE; do

    echo
    echo "========================================"
    echo "SOURCE : $FILE"
    echo "========================================"

    LOG="$REPORT/logs/${FILE#Engine/}.log"

    if [ -f "$LOG" ]; then

        grep -iE \
            'erreur|error|undefined|mismatch|introuvable|non définie|incompatible' \
            "$LOG" || cat "$LOG"

    else
        echo "[MISSING LOG] $LOG"
    fi

done < "$REPORT/failed.txt" |
tee "$REPORT/diagnostics.txt"



-----------------


Examiner les moteurs prioritaires


for FILE in \
    Engine/CPU.phx \
    Engine/GPU.phx \
    Engine/NPU.phx \
    Engine/AI.phx \
    Engine/Kernel.phx \
    Engine/Compiler.phx
do
    echo
    echo "========== $FILE =========="

    phxc --check "$FILE"

    echo "Code retour : $?"

done



-------------------



Examiner les modifications exactes

git diff -- \
    src/types.h \
    src/parser.c \
    src/semantic.c \
    src/errors.c \
    src/phx_get_error_string.c




------------------


Examiner les mécanismes de résolution


grep -nE \
    'NODE_CALL|NODE_RETURN|global_symbols|import_seg_buf|PhxReturnType' \
    src/semantic.c \
    src/parser.c \
    src/types.h



-------------


Localiser les déclarations des symboles système


git grep -nE \
    'SYS_CPU_EXECUTE|SYS_GPU_VALIDATE|SYS_GPU_COMMIT|SYS_NPU_INFERENCE|verify_cpu_budget|ERR_RESOURCE_EXHAUSTION'



-----------------



Vérification des 42 nouveaux domaines Web


echo "Familles Engine :"
find Engine -mindepth 1 -maxdepth 1 -type d | wc -l

echo "Sources Engine :"
find Engine -type f -name '*.phx' | wc -l

echo "Familles Web :"
find Engine -mindepth 1 -maxdepth 1 \
    -type d -name 'Web*' | wc -l

echo "Sources Web :"
find Engine -type f -name '*.phx' |
    grep -c '^Engine/Web'



-----------------



Vérification du compilateur installé


command -v phxc

phxc --version

file build/phxc /usr/local/bin/phxc

sha256sum build/phxc /usr/local/bin/phxc

if cmp -s build/phxc /usr/local/bin/phxc; then
    echo "[PASS] Binaires identiques"
else
    echo "[FAIL] Binaires différents"
fi



-----------------



Qualification globale Engine


    ./qualification/qualify-engine.sh



puis 


    REPORT=$(find qualification/engine \
    -mindepth 1 \
    -maxdepth 1 \
    -type d | sort | tail -1)

cat "$REPORT/summary.txt"


---------------


Classification automatique des symboles non résolus


Fichier : qualification/classify-symbols.sh



cat > qualification/classify-symbols.sh <<'EOF'
#!/usr/bin/env bash

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

REPORT="${1:-$(find qualification/engine \
    -mindepth 1 \
    -maxdepth 1 \
    -type d | sort | tail -1)}"

if [ ! -d "$REPORT/logs" ]; then
    echo "[ERROR] Rapport introuvable : $REPORT"
    exit 1
fi

if [ ! -f "$REPORT/failed.txt" ]; then
    echo "[ERROR] Liste des échecs introuvable"
    exit 1
fi

OUTPUT="$REPORT/unresolved-symbols.tsv"

printf 'symbol\tfile\n' > "$OUTPUT"

while IFS= read -r FILE; do

    [ -n "$FILE" ] || continue

    LOG="$REPORT/logs/${FILE#Engine/}.log"

    [ -f "$LOG" ] || continue

    sed -nE \
        "s/.*Fonction '([^']+)' non définie.*/\1/p" \
        "$LOG" |
    sort -u |
    while IFS= read -r SYMBOL; do
        printf '%s\t%s\n' "$SYMBOL" "$FILE"
    done >> "$OUTPUT"

done < "$REPORT/failed.txt"

echo "=========================================="
echo " PHOENIX UNRESOLVED SYMBOLS"
echo "=========================================="

tail -n +2 "$OUTPUT" |
    cut -f1 |
    sort |
    uniq -c |
    sort -nr |
    tee "$REPORT/unresolved-summary.txt"

echo
echo "Rapport : $OUTPUT"

EOF

chmod +x qualification/classify-symbols.sh

./qualification/classify-symbols.sh "$REPORT"


------------


Qualification du type générique Result


    ./qualification/qualify-result.sh



---------------



Préparation des tests fonctionnels Web


cat Engine/Web3DViewport/ViewportAspectRatioPm.phx

cat Engine/WebColorPicker/ContrastRatioCheck.phx

cat Engine/WebDataGridVirtual/VirtualScrollHeight.phx

cat Engine/WebVideoTimeline/FrameToTimecodeMs.phx