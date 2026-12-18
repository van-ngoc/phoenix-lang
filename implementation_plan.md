# Implementation Plan: Control Flow, Strings, and Assembler

Ce plan d'implémentation détaille les étapes pour ajouter les conditions (`if`), les boucles (`while`), le support des variables chaînes de caractères (`strings`), et l'intégration de votre assembleur au compilateur principal.

## 1. Intégration de l'Assembleur (`phxc --asm`)
Actuellement, `assembler.c` possède sa fonction `assembler_main`. Nous allons exposer une option en ligne de commande dans `main.c`.
- **Modification dans `main.c`** :
  Si l'utilisateur tape `./build/phxc --asm fichier.asm fichier.bin`, le programme basculera vers le mode assembleur en appelant `assembler_main`.

## 2. Support des Chaînes de Caractères (Strings)
Jusqu'à présent, les chaînes n'étaient stockées que sous forme d'arguments statiques dans `printf`. Pour permettre de les assigner à des variables :
- **OpCode `OP_PUSH_STR`** : Ajout d'une nouvelle instruction.
- **Compilateur** : Lorsqu'il rencontre `let var = "texte"`, il émettra `OP_PUSH_STR` suivi des caractères de la chaîne (et `\0`) dans le binaire.
- **VM** : À l'exécution, `OP_PUSH_STR` lira la chaîne du bytecode, la stockera dans un gestionnaire de mémoire simplifié (une liste de chaînes dans `VMState`), et empilera son identifiant (ID).
- **`printf`** : Support du format `%s` pour afficher la chaîne correspondant à l'ID en dépilant la valeur.

## 3. Contrôle de flux (`if` et `while`)
- **Lexer** : Ajout des mots-clés `if` et `while`, ainsi que des opérateurs de comparaison `==`, `<`, `>`.
- **Parser** :
  - `parse_statement` reconnaîtra `if (condition) { bloc }` et créera un `NODE_IF`.
  - `parse_statement` reconnaîtra `while (condition) { bloc }` et créera un `NODE_WHILE`.
- **OpCodes** : Ajout de `OP_LESS_THAN`, `OP_GREATER_THAN`, `OP_EQUAL`, `OP_JUMP`, `OP_JUMP_IF_FALSE`.
- **Compilateur** :
  - Pour `if` : Évaluation de la condition, émission de `OP_JUMP_IF_FALSE` vers la fin du bloc, compilation du bloc, puis résolution de l'adresse de saut.
  - Pour `while` : Enregistrement de l'adresse de début, évaluation de la condition, `OP_JUMP_IF_FALSE` vers la fin du bloc, compilation du bloc, émission de `OP_JUMP` vers le début, puis résolution de l'adresse de sortie.
- **VM** : Implémentation de la logique de saut (modification de `pc` - Program Counter) et des opérateurs relationnels (`1` pour vrai, `0` pour faux).



