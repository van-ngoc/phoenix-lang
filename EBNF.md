# Phoenix-Lang — Spécification Complète de la Grammaire (EBNF v2.3)

> **Modèle mémoire & ABI 64-bit** : tous les pointeurs (`*T`, `PTR64`) font **8 octets (64 bits)** et tous les champs de `struct` / `RECORD` sont alignés sur **8 octets** (sauf mention explicite `packed`).

---

```ebnf
(* ============================================================================
   1. LEXÈMES, COMMENTAIRES ET LITTÉRAUX
   ============================================================================ *)
whitespace          = " " | "\t" | "\r" | "\n" ;
line_comment        = "//" , { all_characters - "\n" } , [ "\n" ] ;
block_comment       = "/*" , { all_characters } , "*/" ;

alpha               = "a" | ... | "z" | "A" | ... | "Z" | "_" ;
digit               = "0" | ... | "9" ;
hex_digit           = digit | "a" | ... | "f" | "A" | ... | "F" ;

identifier          = alpha , { alpha | digit } ;
qualified_ident     = identifier , { "." , identifier } ;

int_literal         = digit , { digit } ;
hex_literal         = ( "0x" | "0X" ) , hex_digit , { hex_digit } ;
float_literal       = digit , { digit } , "." , digit , { digit } ;
unit_literal        = int_literal , ( "GB" | "MB" | "KB" | "ms" | "%" ) ;
bool_literal        = "true" | "false" ;
null_literal        = "null" ;

escape_seq          = "\\" , ( "n" | "t" | "r" | "0" | "\\" | '"' | "'" ) ;
string_literal      = '"' , { escape_seq | ( all_characters - '"' - "\\" ) } , '"' ;
char_literal        = "'" , ( escape_seq | ( all_characters - "'" - "\\" ) ) , "'" ;

(* ============================================================================
   2. PROGRAMME, MODULES ET VISIBILITÉ
   ============================================================================ *)
program             = { source_element }
                    | bottom_up_program
                    | natural_intent_source ;

source_element      = import_stmt
                    | visibility_prefix , declaration
                    | declaration
                    | statement ;

visibility_prefix   = "pub" | "export" | "priv" | "private" ;

import_stmt         = "import" , qualified_ident , [ "from" , string_literal ] , [ "as" , identifier ] , [ ";" ]
                    | "import" , string_literal , [ ";" ] ;

module_decl         = ( "module" | "class" ) , qualified_ident , "{" , { source_element } , "}" ;
view_decl           = "view" , qualified_ident , "{" , { import_stmt | component_decl | function_decl | view_decl } , "}" ;
component_decl      = "component" , identifier , ( "(" , [ parameter_list ] , ")" , block_statement | ui_block ) ;
config_decl         = ( "config" | "settings" ) , [ qualified_ident ] , ui_block ;

(* ============================================================================
   3. DÉCLARATIONS (FONCTIONS, STRUCTURES, ENUMS, INTERFACES, TYPES)
   ============================================================================ *)
declaration         = module_decl
                    | view_decl
                    | component_decl
                    | config_decl
                    | extern_fn_decl
                    | function_decl
                    | struct_decl
                    | enum_decl
                    | interface_decl
                    | type_alias_decl
                    | const_decl
                    | static_decl ;

extern_fn_decl      = "extern" , "fn" , identifier , "(" , [ parameter_list ] , ")" ,
                      [ ( "->" | ":" ) , type ] , [ ";" ] ;
function_decl       = ( "fn" | "function" | "process" ) , identifier , "(" , [ parameter_list ] , ")" ,
                      [ ( "->" | ":" ) , type ] , block_statement ;
parameter_list      = parameter , { "," , parameter } ;
parameter           = identifier , [ ":" , type ] ;

(* Structures alignées sur 8 octets : SIZEOF(S) et OFFSET(S, champ) *)
struct_decl         = "struct" , identifier , "{" , { struct_field } , "}" , [ ";" ] ;
struct_field        = identifier , ":" , type , [ ";" | "," ] ;

enum_decl           = "enum" , identifier , "{" , [ enum_variant , { "," , enum_variant } , [ "," ] ] , "}" , [ ";" ] ;
enum_variant        = identifier , [ "=" , [ "-" ] , ( int_literal | hex_literal ) ] ;

interface_decl      = "interface" , identifier , "{" , { interface_method } , "}" , [ ";" ] ;
interface_method    = "fn" , identifier , "(" , [ parameter_list ] , ")" , [ "->" , type ] , ";" ;

type_alias_decl     = "type" , identifier , "=" , ( type | ui_block ) , [ ";" ] ;
const_decl          = "const" , identifier , [ ":" , type ] , "=" , expression , [ ";" ] ;
static_decl         = "static" , identifier , ":" , type , [ "=" , expression ] , [ ";" ] ;

(* ============================================================================
   4. SYSTÈME DE TYPES (64-BIT, POINTEURS 8 OCTETS)
   ============================================================================ *)
type                = primitive_type
                    | pointer_type
                    | reference_type
                    | array_type
                    | slice_type
                    | fn_type
                    | generic_type
                    | qualified_ident ;

primitive_type      = "u8" | "u16" | "u32" | "u64"
                    | "i32" | "i64"
                    | "f32" | "f64"
                    | "bool" | "str" | "String" | "void" | "PTR64" ;

(* Pointeur natif 8 octets (64 bits) *)
pointer_type        = "*" , type | type , "*" ;
reference_type      = "&" , [ "mut" ] , type ;
array_type          = "[" , type , ";" , ( int_literal | identifier ) , "]"
                    | "[" , ( int_literal | identifier ) , "]" , type ;
slice_type          = "[" , "]" , type ;
fn_type             = "fn" , "(" , [ type , { "," , type } ] , ")" , [ "->" , type ] ;
generic_type        = qualified_ident , "<" , type , { "," , type } , ">" ;

(* ============================================================================
   5. INSTRUCTIONS, CONTRÔLE DE FLUX ET BLOCS D'INTENTION
   ============================================================================ *)
block_statement     = "{" , { statement } , "}" ;
ui_block            = "{" , { ui_entry } , "}" ;
ui_entry            = identifier , ":" , expression , [ ";" | "," ]
                    | identifier , string_literal , "=>" , expression , [ ";" | "," ]
                    | identifier , identifier , [ ui_block ] , [ ";" | "," ]
                    | statement ;

statement           = let_stmt
                    | mut_stmt
                    | assignment_stmt
                    | return_stmt
                    | break_stmt
                    | continue_stmt
                    | defer_stmt
                    | match_stmt
                    | try_stmt
                    | panic_stmt
                    | compound_stmt
                    | expression_stmt
                    | ";" ;

let_stmt            = "let" , [ "mut" ] , identifier , [ ":" , type ] , [ "=" , expression ] , [ ";" ] ;
mut_stmt            = "mut" , identifier , [ ":" , type ] , [ "=" , expression ] , [ ";" ] ;

lvalue              = postfix_expr | "*" , unary_expr ;
assign_op           = "=" | "+=" | "-=" | "*=" | "/=" ;
assignment_stmt     = lvalue , assign_op , expression , [ ";" ] ;

return_stmt         = "return" , [ expression ] , [ ";" ] ;
break_stmt          = "break" , [ ";" ] ;
continue_stmt       = "continue" , [ ";" ] ;
defer_stmt          = "defer" , statement ;
panic_stmt          = "panic" , expression , [ ";" ] ;

compound_stmt       = if_stmt
                    | while_stmt
                    | for_stmt
                    | seq_block
                    | vec_block
                    | asm_block ;

if_stmt             = "if" , expression , ( block_statement | statement ) ,
                      [ "else" , ( if_stmt | block_statement | statement ) ] ;
while_stmt          = "while" , expression , block_statement ;
for_stmt            = "for" , identifier , "in" , expression , ".." , expression , block_statement
                    | "for" , "(" , [ statement ] , [ expression ] , ";" , [ expression ] , ")" , block_statement ;

match_stmt          = "match" , expression , "{" , { match_arm } , "}" ;
match_arm           = [ "case" ] , match_pattern , ( "->" | "=>" ) , ( block_statement | statement ) , [ "," ] ;
match_pattern       = "_" | "default" | expression , [ ".." , expression ] , { "|" , expression , [ ".." , expression ] } ;

(* Blocs d'Intention Phoenix *)
seq_block           = "seq" , block_statement ;
vec_block           = "vec" , block_statement ;
asm_block           = "asm" , "{" , { asm_instruction } , "}" ;
asm_instruction     = identifier , [ expression , { "," , expression } ] , [ ";" ] ;

try_stmt            = "try" , block_statement , "catch" , identifier , block_statement ;

(* ============================================================================
   6. EXPRESSIONS ET PRIORITÉS D'OPÉRATEURS
   ============================================================================ *)
expression_stmt     = expression , [ ";" ] ;
expression          = logical_or ;

logical_or          = logical_and , { "||" , logical_and } ;
logical_and         = bitwise_or  , { "&&" , bitwise_or } ;
bitwise_or          = bitwise_xor , { "|"  , bitwise_xor } ;
bitwise_xor         = bitwise_and , { "^"  , bitwise_and } ;
bitwise_and         = comparison  , { "&"  , comparison } ;

comparison          = shift , [ ( "==" | "!=" | "<" | "<=" | ">" | ">=" ) , shift ] ;
shift               = additive , { ( "<<" | ">>" ) , additive } ;
additive            = multiplicative , { ( "+" | "-" ) , multiplicative } ;
multiplicative      = cast_expr , { ( "*" | "/" | "%" ) , cast_expr } ;
cast_expr           = unary_expr , { "as" , type } ;

unary_expr          = ( "-" | "!" | "~" | "*" | ( "&" , [ "mut" ] ) ) , unary_expr
                    | postfix_expr ;

postfix_expr        = primary , { call_suffix | member_suffix | index_suffix | "++" | "--" | "?" } ;
call_suffix         = "(" , [ argument_list ] , ")" , [ ui_block ] ;
argument_list       = argument , { "," , argument } ;
argument            = [ identifier , ":" ] , expression ;
member_suffix       = "." , identifier ;
index_suffix        = "[" , expression , "]" ;

primary             = int_literal
                    | hex_literal
                    | float_literal
                    | unit_literal
                    | bool_literal
                    | null_literal
                    | string_literal
                    | char_literal
                    | array_literal
                    | struct_literal
                    | if_expr
                    | closure_expr
                    | intrinsic_expr
                    | identifier
                    | "(" , expression , ")" ;

if_expr             = "if" , expression , block_statement ,
                      [ "else" , ( if_expr | block_statement ) ] ;

array_literal       = "[" , [ expression , { "," , expression } ] , "]" ;
struct_literal      = identifier , "{" , [ field_init , { "," , field_init } , [ "," ] ] , "}" ;
field_init          = identifier , ":" , expression ;

closure_expr        = "||" , ( block_statement | expression )
                    | "|" , [ identifier , { "," , identifier } ] , "|" , ( block_statement | expression )
                    | "(" , [ identifier , { "," , identifier } ] , ")" , "=>" , ( block_statement | expression ) ;

intrinsic_expr      = "SIZEOF"  , "(" , ( type | identifier ) , ")"
                    | "OFFSET"  , "(" , identifier , ( "," | "." ) , identifier , ")"
                    | "SYSCALL" , "(" , [ argument_list ] , ")"
                    | "QUERY"   , "(" , [ argument_list ] , ")" ;

(* ============================================================================
   7. EXTENSION SOUVERAINE BOTTOM-UP (ASM -> FORTRAN -> COBOL -> PROLOG)
   ============================================================================ *)
bottom_up_program   = "PROGRAM" , qualified_ident , { bu_top_decl } , "END" , "PROGRAM" ;

bu_top_decl         = "USE" , ( qualified_ident | string_literal )
                    | "DATA" , { bu_data_decl } , "END" , "DATA"
                    | bu_data_decl
                    | bu_routine ;

bu_data_decl        = "CONST"  , identifier , [ ":" , type ] , ( ":=" | "=" ) , [ "-" ] , ( int_literal | hex_literal )
                    | "ENUM"   , identifier , { enum_variant } , "END" , "ENUM"
                    | "RECORD" , identifier , { identifier , ":" , type } , "END" , "RECORD" ;

bu_routine          = "SILICON" , identifier , "(" , [ parameter_list ] , ")" , [ "GIVES" , type ] , { bu_stmt } , "END" , "SILICON"
                    | "MATH"    , identifier , "(" , [ parameter_list ] , ")" , [ "GIVES" , type ] , { bu_stmt } , "END" , "MATH"
                    | "PROC"    , identifier , "(" , [ parameter_list ] , ")" , [ "GIVES" , type ] , { bu_stmt } , "END" , "PROC"
                    | "MAIN"    , { bu_stmt } , "END" , "MAIN" ;

bu_stmt             = "SET"     , identifier , ( "TO" | ":=" ) , expression
                    | "COMPUTE" , identifier , ":=" , expression
                    | "PERFORM" , ( identifier , ":=" , expression | expression )
                    | "EXEC"    , expression
                    | "SYSCALL" , expression , { "," , expression }
                    | "FACT"    , expression , { "," , expression }
                    | "DISPLAY" , expression
                    | ( "GIVE" | "HALT" ) , [ expression ]
                    | "WHEN" , expression , "THEN" , { bu_stmt } , [ "OTHERWISE" , { bu_stmt } ] , "END" , "WHEN"
                    | "LOOP" , [ "WHILE" ] , expression , { bu_stmt } , "END" , "LOOP"
                    | "DO"   , [ "PARALLEL" ] , identifier , ( "=" | ":=" ) , expression , "TO" , expression , { bu_stmt } , "END" , "DO"
                    | silicon_instr
                    | expression ;

silicon_instr       = ( "MOV" | "ADD" | "SUB" | "MUL" | "DIV" ) , register_64 , "," , ( register_64 | expression )
                    | ( "LOAD64" | "STORE64" ) , register_64 , "," , register_64
                    | "OUT" , expression , "," , expression
                    | "RET" , [ register_64 | expression ] ;

register_64         = "R0" | "R1" | "R2" | "R3" | "R4" | "R5" | "R6" | "R7"
                    | "R8" | "R9" | "R10" | "R11" | "R12" | "R13" | "R14" | "R15" ;

(* ============================================================================
   8. MODE LANGAGE NATUREL (CONVERSATION HUMAINE -> AST PHOENIX 64-BIT)
   ============================================================================ *)
(* Tout fichier ou prompt --natural ne débutant pas par un mot-clé Phoenix est
   traduit par PHXC.ENGINE.NATURAL (IA locale + RRA déterministe) en AST valide *)
natural_intent_source = { all_characters } ;
```

---

### Signatures exactes des fonctions natives garanties par `phxc` (64-bit)

| Domaine | Signatures |
| :--- | :--- |
| **Mémoire 8 octets (`PTR`)** | `PTR.SIZE() -> i32` (`8`), `PTR.ALLOC(bytes: u64) -> PTR64`, `PTR.ADDR(p: PTR64) -> str`, `PTR.OFFSET(p: PTR64, delta: i32) -> PTR64`, `PTR.READ64(p: PTR64, off: i32) -> i64`, `PTR.WRITE64(p: PTR64, off: i32, val: i64) -> i32`, `PTR.READ8(p: PTR64, off: i32) -> u8`, `PTR.WRITE8(p: PTR64, off: i32, val: u8) -> i32`, `PTR.COPY(dst: PTR64, src: PTR64, n: u64) -> i32` |
| **Arènes (`ARENA`)** | `ARENA.CREATE(cap: u64) -> Arena`, `ARENA.ALLOC(a: Arena, bytes: u64) -> PTR64`, `ARENA.USED(a: Arena) -> u64`, `ARENA.CAP(a: Arena) -> u64`, `ARENA.RESET(a: Arena) -> i32` |
| **Chaînes (`STR`)** | `STR.LEN(s: str) -> i32`, `STR.BYTE(s: str, i: i32) -> u8`, `STR.EQ(a: str, b: str) -> bool`, `STR.SLICE(s: str, start: i32, end: i32) -> str` |
| **Bas-niveau & Calcul** | `SILICON` (`R0..R15`), `MATH.DOT(a: [i32], b: [i32]) -> i64`, `MATH.SUM(v: [i32]) -> i64`, `SYSCALL.INVOKE(id: i32, ...) -> i64` |
| **Sécurité & Audit** | `VAULT.HASH(s: str) -> str`, `VAULT.SEAL(tag: str, data: str) -> str`, `VAULT.VERIFY(data: str, hex: str) -> bool`, `AFX.COMMIT(tag: str, data: str) -> str`, `AFX.LAST_HASH() -> str`, `AFX.COUNT() -> i32` |
| **Logique & Naturel** | `LOGIC.FACT(pred: str, a: str, b: str) -> i32`, `LOGIC.QUERY(pred: str, a: str, b: str) -> bool`, `LOGIC.COUNT() -> i32`, `NATURAL.TRANSLATE(prompt: str) -> str`, `NATURAL.TRANSLATE_AI(prompt: str) -> str`, `NATURAL.RUN(code: str) -> i32`, `NATURAL.RUN_AI(prompt: str) -> i32`, `NATURAL.SAVE(path: str, code: str) -> i32` |
| **Compilateur & Build** | `System.check_dependencies(pkgs: [str]) -> bool`, `Log.info(msg: str)`, `Log.error(msg: str)`, `Parser.parse(source: str) -> AST`, `Optimizer.apply_flag(flag: str)`, `Generator.compile_to_binary(ast: AST, target: str) -> Binary`, `File.write_executable(path: str, bin: Binary) -> i32`, `Compiler.analyze(src: str) -> AnalysisResult`, `AI.Engine.fix_syntax(src: str, err: str) -> str` |
| **Fenêtres, GPU & Système** | `WindowManager.init_session(protocol: str)`, `WindowManager.create_window(title: str, w: i32, h: i32) -> Window`, `Window.create(title: str, w: i32, h: i32) -> Window`, `app.render(layout: Layout)`, `app.loop()`, `Display.set_protocol(p: str)`, `Display.set_vsync(b: bool)`, `Env.get(k: str) -> str`, `Env.has(k: str) -> bool`, `Env.set(k: str, v: str) -> bool`, `OS.env(k: str) -> str`, `OS.platform() -> str`, `OS.arch() -> str`, `OS.exec(cmd: str) -> i32`, `Color.hex(s: str) -> u32`, `Color.rgb(r,g,b) -> u32`, `Color.rgba(r,g,b,a) -> u32`, `Timer.now_ms() -> i32`, `Timer.elapsed(t0: i32) -> i32`, `Timer.sleep_ms(ms: i32)`, `Vulkan.init() / is_available() -> bool`, `Vulkan.device_name() -> str`, `EGL.init() / is_available() -> bool`, `Backup.create(src: str, dst: str) -> i32`, `Backup.verify(path: str) -> bool` |

### Types concrets du compilateur (`compiler.phx` / `debugger.phx`)
- **`Options`** (`PHX_OPTIONS_HANDLE`) : objet CLI exposé au point d'entrée avec champs en lecture `.mode: str` (`"dev"` / `"prod"`), `.output: str`, `.target: str` (`"x86_64-linux"`).
- **`AST`** (`PHX_AST_TAG`) : handle opaque d'arbre syntaxique retourné par `Parser.parse(source)` et consommé par `Generator.compile_to_binary(ast, target)`.
- **`AnalysisResult`** (`PHX_RESULT_TAG`) : retourné par `Compiler.analyze(source)`, expose `.has_errors: bool` (et méthode `.has_errors() -> bool`) ainsi que `.errors: str`.
- **`AI.Engine`** : namespace natif d'auto-correction syntaxique exposant `AI.Engine.fix_syntax(source: str, err_msg: str) -> str`.

---

### Règles sémantiques normatives (v2.3)

#### 1. Opérateur postfixe `?` et blocs `try ... catch`
- `?` est l'**opérateur de propagation d'erreur** (`OP_TRY_PROP`).
- Une valeur est considérée en erreur si :
  - c'est un entier ABI négatif (`< 0`, ex. `-1`, `-2`, `-9` ; `0` correspond à `PHX_OK` et ne déclenche **pas** de propagation), **ou**
  - c'est un résultat d'analyse (`Compiler.analyze`) avec `has_errors != 0`, **ou**
  - c'est un `struct` dont le champ `status < 0`, `code < 0` ou `has_error != 0`.
- **Comportement** :
  - **Hors `try`** : si `expr` est en erreur, `expr?` effectue un `return` anticipé de la fonction englobante avec cette valeur d'erreur ; sinon il retourne la valeur inchangée.
  - **Dans `try { ... } catch err { ... }`** : si `expr?` échoue (ou si `panic msg` est exécuté), le contrôle saute immédiatement au bloc `catch` avec la valeur d'erreur (ou le message) liée à `err`.

#### 2. `ui_block` dans `call_suffix` (`f(...) { clé: val }`) et combinaison avec `WindowManager`
- `call_suffix = "(" , [ argument_list ] , ")" , [ ui_block ]` n'attache un `ui_block` qu'en position d'expression (jamais comme corps d'une condition `if` / `while`).
- Lors de l'évaluation de `f(args) { clé: val; enfant(...) }` :
  1. `f(args)` s'exécute en premier et produit le handle parent (fenêtre `PHX_WIN_TAG`, objet `PHX_OBJ_TAG` ou widget).
  2. Chaque propriété `clé: val` applique `OP_SET_PROP` directement sur ce handle parent (`vsync`, `title`, `width`, `height`, etc.).
  3. Chaque sous-widget enfant s'exécute dans le contexte courant, et le **handle parent reste la valeur de retour** de l'expression.
- Les styles impératif et déclaratif se combinent librement :
  ```phx
  let app = WindowManager.create_window("Phoenix", 1280, 720) { vsync: true; };
  app.render(Workspace.build_view()); // ou app.render(Panel("Main") { width: 800; })
  app.loop();
  ```

#### 3. Modèle de gestion mémoire (`let` vs `ARENA` vs `PTR.ALLOC` vs `malloc`)
- **`let` / `mut` (Pile de frame)** : alloue les scalaires (`i32`, `i64`, `u8..u64`, `f32`, `f64`, `bool`, `PTR64` 8 octets) et les handles légers directement dans la frame d'appel courante (`locals[bp + idx]`), libérés automatiquement au `return` (zéro GC).
- **`ARENA` (Recommandé, non obligatoire)** : modèle idiomatique pour les allocations durables/répétitives déterministes (`ARENA.CREATE` / `ARENA.ALLOC` / `ARENA.RESET`), alignées sur 8 octets, sans fragmentation ni GC.
- **Alternatives autorisées** :
  - `PTR.ALLOC(bytes)` : arène linéaire globale de la VM (durée de vie = processus).
  - `malloc(bytes)` / `free(ptr)` (+ `defer free(ptr);`) : tas système OS pour gros tampons binaires/FFI.

#### 4. Règles de visibilité (`pub`, `export`, `priv`) dans un `module` / `class`
- **Par défaut (sans préfixe)** : les déclarations dans un fichier ou à l'intérieur d'un `module` / `class` sont **accessibles par défaut** (compatibilité complète avec les modules Phoenix existants tels que `module Compiler { function build(...) }`).
- **`pub`** : rend explicitement une déclaration publique (documentation d'API et accès inter-modules).
- **`export`** : rend la déclaration publique **et** l'expose dans la table ABI externe (point d'entrée / module importable).
- **`priv` (alias `private`)** : encapsule strictement le symbole à l'intérieur de son `module` / `class`. Tout appel qualifié externe `MonModule.fn_privee(...)` hors de `MonModule` est rejeté par l'analyse sémantique (`[LANG ERROR 45] ERR_SCOPE_ERROR`).

#### 5. Primitives globales implicites (prélude natif sans `import`)
Les symboles et espaces de noms suivants sont disponibles globalement dans tout programme Phoenix-Lang sans déclaration `import` préalable :
- **Sortie & Journaux** : `printf(fmt, ...)`, `Log.info(msg)`, `Log.error(msg)`.
- **Système, Environnement & Temps** : `Env.get(k) -> str`, `Env.has(k) -> bool`, `Env.set(k, v) -> bool`, `OS.env(k) -> str`, `OS.platform() -> str`, `OS.arch() -> str`, `OS.exec(cmd) -> i32`, `System.check_dependencies(pkgs) -> bool`, `Timer.now_ms() -> i32`, `Timer.elapsed(t0) -> i32`, `Timer.sleep_ms(ms)`, `Backup.create(src, dst) -> i32`, `Backup.verify(path) -> bool`, `File.*`.
- **Affichage, Fenêtres & GPU** : `Display.set_protocol(p)`, `Display.set_vsync(b)`, `Protocol` (`AutoDetect`, `Wayland`, `X11`), `Window.create(...)`, `WindowManager.init_session(...)`, `WindowManager.create_window(title, w, h) -> Window`, `GPU.*`, `Vulkan.init() / is_available() / device_name()`, `EGL.init() / is_available() / swap_buffers()`, `Color.rgb(r,g,b) / rgba(r,g,b,a) / hex(s) -> u32`.
- **Widgets & UI déclaratifs** : `UI`, `Layout`, `Menu`, `Panel`, `Section`, `Text`, `Label`, `Button`, `List`, `Input`, `InputBox`, `Dropdown`, `ChatDisplay`, `ChatBox`, `PromptBox`, `Workspace`, `Editor`.
- **Compilation, IA & Réseau** : `Compiler.analyze(src)`, `Parser`, `Optimizer`, `Generator`, `AI`, `AIEngine`, `Debugger`, `Audio`, `Model`, `Store`, `FilePicker`, `History`, `Math`, `Net`.

#### 6. Sémantique de `ui_entry` pour les widgets déclaratifs
À l'intérieur d'un `ui_block` (`component`, `view`, `config`, ou suffixe d'appel `f(...) { ... }`), trois formes déclaratives de widgets sont prises en charge en plus des propriétés `clé: val` et instructions classiques :
1. **Bouton d'action (`button "Label" => expr;`)** : crée un nœud `NODE_WIDGET("button")` avec enfant 0 = libellé `"Label"` et enfant 1 = expression d'action `expr` (callback ou appel), puis invoque le constructeur natif `button(label, action)`.
2. **Widget typé nommé (`list Conversations;` ou `InputBox prompt_area { ... }`)** : crée un nœud `NODE_WIDGET(WidgetType)` avec enfant 0 = identifiant `"Conversations"` / `"prompt_area"` et un éventuel `ui_block` imbriqué pour ses propriétés et sous-widgets.
3. **Widget appelé en expression (`Text("...")`, `Label("...")`, `Button("...")`, `Panel("...") { ... }`)** : évalue le constructeur natif et applique les propriétés `clé: val` du `ui_block` éventuel sur le handle retourné.

#### 7. Conversions implicites normatives (`enum → u64`, `String → bool`, `PTR64 → *T`)
- **`enum → u64` (et `i32`/`i64`)** : chaque variante d'un `enum` (qualifiée `MonEnum.VARIANTE` ou non qualifiée `VARIANTE`) est résolue en constante entière à la compilation et se convertit implicitement en `u64` / `i32` dans toute expression arithmétique, binaire ou comparaison.
- **`String → bool`** : dans tout contexte booléen (`if (s)`, `while (s)`, `!s`, `s && b`, `s || b`), une chaîne vide `""` s'évalue à **`false`**, et toute chaîne non vide (`len > 0`) s'évalue à **`true`** (`vm_is_truthy`).
- **`PTR64 → *T` (et `*T → PTR64`)** : tous les pointeurs partagent la même représentation native 64 bits (8 octets, `PHX_PTR64_TAG`). Un `PTR64` issu de `PTR.ALLOC`, `ARENA.ALLOC` ou `malloc` se déréférence directement (`*p`, `p[i]`, `PTR.READ64`/`PTR.WRITE64`) sans cast obligatoire ; un cast explicite `p as *f32` / `p as ptr<f32>` active l'indexation flottante 32 bits (4 octets/élément).

#### 8. Opérateurs bit-à-bit, `let` au niveau module, mutabilité, retour et arithmétique pointeur
- **Opérateurs bit-à-bit complets** : `~` unaire (`OP_BIT_NOT`), `&` (`OP_BIT_AND`), `|` (`OP_BIT_OR`), `^` (`OP_BIT_XOR`), `<<` (`OP_SHL`), `>>` (`OP_SHR`) sont tous tokenisés, parsés et exécutés nativement (ex. `chunk & (~mask)` et `chunk & (0xFFFFFFFF ^ mask)`).
- **`let` au niveau `module` / `class`** : accepté par `phxc` au même titre que `static`/`const` ; les symboles déclarés ainsi sont visibles dans toutes les fonctions du module.
- **Mutabilité de `let`** : `let x : u32 = 0; x = x + 1;` est **mutable par défaut** dans `phxc` (`mut` reste accepté comme marqueur explicite `let mut x` ou `mut x`).
- **Type de retour omis (`fn f(x: u32) { return 1; }`)** : lorsque `-> Type` est omis, le type de retour est **inféré** (`return expr;` est autorisé) ; seul `-> void` explicite indique l'absence de valeur de retour.
- **Arithmétique pointeur (`*(p + offset)` vs `p[i]`)** : l'addition `ptr + delta` et `PTR.OFFSET(p, delta)` avancent **à l'octet** (pas de scaling implicite : écrire `p + i * 4` pour des mots `u32` ou `p + i * 8` pour `u64`/`PTR64`), tandis que l'indexation `p[i]` scale à 1 octet pour `*u8`/`ptr<u8>` et à 4 octets pour `*f32`/`ptr<f32>`.
- **Constantes ABI globales** : `SUCCESS (0)`, `ERR_GENERIC (1)`, `ERR_NOT_FOUND (2)`, `ERR_NO_DATA (3)`, `ERR_ACCESS (4)`, `ERR_OOM (5)`, `SYS_ALLOC (1)`, `SYS_FREE (2)` sont prédéfinies conformément à `normalisation_abi.md`.
