
Voici le grand tutoriel de référence de Phoenix. Ce document pose les bases absolues de la grammaire et du fonctionnement interne pour quiconque veut implémenter le compilateur ou maîtriser le langage.

📑 The Phoenix Language Reference (v1.0)
Ce manuel de référence décrit la syntaxe et la "sémantique fondamentale" du langage Phoenix (.phx). Il se veut concis, mais exact et complet.


1. Introduction

Phoenix est un langage de programmation système de bas niveau, statiquement typé, conçu pour le calcul intensif, l'intelligence artificielle et l'infrastructure cloud (Data Centers). Sa philosophie repose sur l'absence totale de friction (pas de dépendances externes, pas d'environnements virtuels) et l'élimination des comportements indéfinis à la compilation.

1.1. Modèle d'Auto-Hébergement (Self-Hosting)
L'implémentation de référence de Phoenix est écrite en Phoenix lui-même. Le cycle de vie du compilateur s'appuie sur une image "graine" (bootstrap) capable de compiler la spécification décrite dans ce manuel.

1.2. Notations de la Grammaire
La syntaxe est décrite à l'aide d'une notation BNF (Backus-Naur Form) épurée. Les blocs d'exécution définissent localement les règles de sémantique applicables à la mémoire et aux registres matériels.



2. Analyse Lexicale (Lexical Analysis)

2.1. Structure des Lignes et Commentaires
Le code Phoenix est sensible à la casse. Les fins d'instructions sont délimitées par un point-virgule ;.

Commentaires de ligne : Commencent par // et s'étendent jusqu'à la fin de la ligne.

Commentaires de bloc : Commencent par /* et se terminent par */.

2.2. Les Jetons Sacrés (Keywords)
Les identifiants suivants sont des mots-clés réservés et ne peuvent pas être utilisés comme noms de variables ou de fonctions :
seq, vec, asm, let, mut, fn, struct, interface, module, import, export, return, try, while, if, else.

2.3. Littéraux Numériques
Entiers : Décimal (42), Hexadécimal (0x2A), Binaire (0b101010).

Flottants : 3.14159, 1e-5 (représentés nativement selon la norme IEEE 754).


3. Modèle de Données & Types (Data Model)

3.1. Hiérarchie des Types Natifs
Tout espace mémoire dans Phoenix possède un type de taille fixe, garantissant la prédictibilité des structures sur le hardware.

Types Entiers : Unsigned (u8, u32, u64) et Signed (i32, i64).

Types Flottants : f32 (standard pour les tenseurs IA), f64.

Type Booléen : bool (true, false).

Type Pointeur : *T (représente l'adresse physique en mémoire vive d'un objet de type T).


3.2. Alignement des Structures (struct)

Une struct regroupe des données de manière contiguë dans la mémoire RAM. Le compilateur Phoenix applique un alignement strict basé sur le membre le plus large de la structure afin de maximiser la vitesse des caches CPU.


4. Modèle d'Exécution & Blocs d'Intention

L'exécution du code dans Phoenix est obligatoirement sectorisée. Le compilateur bascule sa sémantique de génération de code selon trois blocs fondamentaux :

                        ┌──> seq { ... }  [Série / Arène mémoire automatique]
                        │
[ Flux d'Exécution ] ───┼──> vec { ... }  [Parallèle Synchrone / Instructions SIMD]
                        │
                        └──> asm { ... }  [Hardware Direct / OpCodes Machines]


4.1. Le Bloc Séquentiel (seq)

Définit un flux d'exécution série standard (une instruction après l'autre).

Sémantique Mémoire : L'ouverture d'un bloc seq engendre la création d'une Arène de mémoire topologique. Toutes les allocations dynamiques locales y sont rattachées. À la fermeture du bloc }, l'arène est libérée globalement.


4.2. Le Bloc Vectoriel (vec)

Définit un espace de calcul synchrone-parallèle (SIMD / Matrix-Engine).

Règles Strictes : Les boucles de branchement (for, while) et les allocations dynamiques y sont interdites.

Sémantique Matérielle : Les opérateurs arithmétiques (+, -, *) appliqués sur des tableaux fixes s'exécutent en un seul cycle d'horloge via les registres vectoriels du processeur (AVX, NEON, NPU).


4.3. Le Bloc Matériel (asm)

Permet l'injection directe d'instructions assembleur inline.

Sémantique Matérielle : Le compilateur Phoenix traduit directement le texte du bloc en OpCodes binaires cibles sans faire appel à un assembleur externe système.



5. Le Système d'Import & Modules

5.1. Déclaration de Module

Chaque fichier .phx est un module isolé. Les fonctions ou structures destinées à être utilisées en dehors du fichier doivent être explicitement précédées du mot-clé export.


5.2. Résolution des Chemins

Le compilateur Phoenix cherche les modules en interne dans sa bibliothèque standard embarquée (std), ou localement par rapport au point d'entrée du projet. Il n'y a pas de recherche dans un dossier global du système ou d'environnement virtuel.


6. Expressions & Opérateurs

6.1. Opérations Arithmétiques Vectorielles

Dans un bloc vec, l'expression A + B où A et B sont de type f32[4] n'évalue pas une addition scalaire mais une instruction vectorielle parallèle.


6.2. Prévention des Dépassements (Overflows)

Mode Dev : Toute expression provoquant un dépassement d'entier engendre un panic immédiat du programme.

Mode Release : Le code est optimisé et s'exécute à la limite physique des registres matériels.



7. Instructions Simples (Simple Statements)

7.1. Déclaration Immuable (let)

L'instruction let lie un identifiant à une valeur de manière définitive.

Plaintext

let n: u32 = 100;


7.2. Déclaration Mutable (mut)

L'instruction mut déclare un emplacement mémoire modifiable.

Plaintext

mut index: u32 = 0;

index = index + 1;


7.3. L'Instruction d'Erreur (try)

L'instruction try évalue une expression qui renvoie un type union d'erreur (!). Si l'expression échoue, l'erreur est immédiatement propagée à la fonction parente.


8. Instructions Composées (Compound Statements)

8.1. L'Instruction if

Permet l'exécution conditionnelle dans un bloc seq.

Plaintext

if condition {
    seq { ... }
} else {
    seq { ... }
}


8.2. L'Instruction while


Définit la boucle de répétition fondamentale du langage (uniquement valide dans un environnement séquentiel seq).


8.3. Définition de Fonctions (fn)

Associe un bloc de code à un identifiant invocable.


Plaintext

fn nom_fonction(paramètre: Type) TypeRetour {
    // Choix obligatoire du bloc d'intention
    seq { ... }
}



8.4. Définition d'Interfaces (interface)

Définit un contrat d'exécution statique. Toute structure implémentant les fonctions de l'interface pourra être substituée à la compilation sans aucun coût d'indirection à l'exécution (vtable-free).


9. Spécification Complète de la Grammaire (EBNF)

Pour les développeurs écrivant le Parser en C pur (la graine), voici la règle formelle simplifiée de Phoenix :


EBNF

Fichier     ::= Element* EOF
Element     ::= DefFonction | DefStruct | DefInterface | DeclarationModule
DefFonction ::= 'fn' Identifiant '(' Parametres? ')' TypeRetour? BlocCorps
BlocCorps   ::= '{' (BlocSeq | BlocVec | BlocAsm) '}'
BlocSeq     ::= 'seq' '{' Instruction* '}'
BlocVec     ::= 'vec' '{' ExpressionVectorielle* '}'
BlocAsm     ::= 'asm' '{' InstructionAssembleur* '}'



Cette documentation de référence est l'outil de travail absolu pour notre projet. 

Tu peux la sauvegarder pour qu'on puisse s'y référer à chaque fois qu'on va coder un morceau du compilateur ou de la bibliothèque std de Phoenix. 

Elle garantit qu'on sait exactement où on va !

