# Lexique & Spécifications de la Grammaire Phoenix

## 1. Mots-clés et Syntaxe du Langage

* `let` : Déclaration d'une variable locale ou d'un pointeur mémoire.
  * *Exemple :* `let x : u32 = 10;`
  * *Exemple Chaîne :* `let texte : *u32 = "Phoenix Engine";`
* `fn` : Déclaration d'une fonction isolée prenant des arguments typés.
  * *Exemple :* `fn additionner(a : u32, b : u32) { return a + b; }`
* `if` / `else` : Structures conditionnelles basées sur l'état de la pile d'exécution.
* `while` : Boucle itérative de contrôle.
* `return` : Quitte la fonction courante et pousse le résultat dans le registre `EAX`.

## 2. Table des OpCodes Matériels (Spécifications VM)

La VM décode et exécute les instructions sur 8 bits suivies de leurs arguments :

| OpCode (Hex) | Nom Machine | Description |
|---|---|---|
| `0x00` | `OP_HALT` | Arrêt immédiat de la machine virtuelle. |
| `0x01` | `OP_CONST` | Pousse un entier 32 bits (Big Endian) sur la pile d'exécution. |
| `0x10` | `OP_ADD` | Dépile deux valeurs, les additionne, et pousse le résultat. |
| `0x11` | `OP_SUB` | Dépile deux valeurs, les soustrait, et pousse le résultat. |
| `0x12` | `OP_MUL` | Dépile deux valeurs, les multiplie, et pousse le résultat. |
| `0x13` | `OP_DIV` | Dépile deux valeurs, réalise la division entière, pousse le résultat. |
| `0x14` | `OP_EQ` | Compare les deux valeurs du sommet de la pile (1 si égal, sinon 0). |
| `0x20` | `OP_STORE` | Stocke la valeur au sommet de la pile dans un registre local. |
| `0x21` | `OP_LOAD` | Charge la valeur d'un registre local sur la pile d'exécution. |
| `0x30` | `OP_RET` | Dépile l'adresse de retour de la pile d'appels et y redirige l'IP. |
| `0x40` | `OP_JIF_F` | Saut conditionnel vers une adresse cible si le sommet de la pile est 0. |
| `0x41` | `OP_JUMP` | Saut inconditionnel vers une adresse cible. |
| `0x50` | `OP_CALL` | Sauvegarde l'IP actuel sur la pile d'appels et saute à la fonction cible. |
| `0x60` | `OP_LOAD_IND` | Lit une valeur en RAM à l'adresse spécifiée par le sommet de la pile. |
| `0x61` | `OP_STORE_IND`| Écrit une valeur en RAM à l'adresse spécifiée. |
| `0x62` | `OP_ALLOC` | Alloue un bloc continu de taille N dans l'arène de la RAM. |
| `0x70` | `OP_PRINT_CHAR`| Extrait une valeur ASCII de la pile et l'affiche à l'écran. |
| `0x75` | `OP_IMPORT` | Appel FFI synchrone vers le gestionnaire de modules natifs (IA, OS, Web). |

## 3. Cartographie de la Mémoire de l'Arène (8 Ko RAM)

* **`0` à `999`** : Zone réservée aux registres internes et variables de travail système.
* **`1000` à `8192`** : Arène d'allocation dynamique. C'est ici que sont copiées les chaînes de caractères littérales lors de leur évaluation et instanciés les Objets via leur empreinte de VTable.