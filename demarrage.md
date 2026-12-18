Voici le "Guide de Démarrage Officiel : Apprendre Phoenix".

Tutoriel : Apprendre Phoenix (.phx) — De Zéro à Héros


Chapitre 1 : Les Fondations

Phoenix est un langage typé et compilé. Chaque programme commence par la définition de fonctions ou de variables globales dans un environnement totalement souverain.


Déclaration et Variables

En Phoenix, on utilise let pour déclarer. Le typage est explicite pour garantir la performance mémoire.

Extrait de code

// Déclaration d'un entier non signé 32 bits
let compteur : u32 = 0;

// Déclaration d'une chaîne (pointeur vers une zone RAM)

let message : *u32 = "Phoenix est souverain";


Fonctions

Les fonctions sont les briques de votre programme. Elles retournent toujours une valeur dans le registre système (EAX).

Extrait de code

fn additionner(a : u32, b : u32) {
    return a + b;
}


Chapitre 2 : Contrôle et Mémoire (Le cœur de la VM)

Contrairement à Python ou JavaScript, Phoenix vous donne un accès direct à la pile (stack) et à la mémoire RAM.

Les conditions (if)

Les conditions testent le sommet de la pile.

Extrait de code
if a == 10 {
    // bloc exécuté si vrai
} else {
    // bloc exécuté si faux
}

Gestion de la RAM (Le concept d'Arène)

Phoenix utilise une arène mémoire allouée dynamiquement. Vous manipulez des adresses mémoire (pointeurs) pour des performances brutes.



Chapitre 3 : Programmation Orientée Objet (VTable)

Phoenix simule l'objet via une structure de table de méthodes virtuelles (VTable). C'est ce qui permet de créer des architectures complexes comme phoenix-llm-20.

Extrait de code

// Exemple de création d'instance

let mon_agent : *u32 = instancier_objet(classe_agent_ia);

*(mon_agent + 2) = 1; // Accès direct au champ 'poids'


Chapitre 4 : Le Workflow de Développement

C'est ici que votre installation via curl | sh prend tout son sens :


Édition : Écrivez votre code dans un fichier .phx.

Compilation : phx-compiler mon_code.phx mon_code.bin (Traduction en bytecode).

Exécution : phx-vm mon_code.bin (Interprétation native par la VM en C).


Chapitre 5 : Intégration Avancée (IA et Web)

Vous pouvez importer des modules natifs via l'OpCode 0x75 (asm_import). C'est ainsi que vous connectez votre code Phoenix à la puissance du C :

Extrait de code

// Import d'une fonction externe (ex: module IA)

fn executer_model(prompt : *u32) {
    return asm_import(3, 300); // 3=Fonction_Stream, 300=Module_IA
}

--------------


Avis 1 : La structure pédagogique (Logique)
Pour comprendre un langage comme Phoenix, il faut une progression par "couches" :

L'Arène (Mémoire) : Comprendre comment Phoenix manipule les données sans abstraction inutile.

La Machine (VM) : Comprendre le cycle Compiler -> Bytecode -> Exécution.

L'Écosystème (Paquets) : Apprendre à utiliser phx-pip pour ne pas réinventer la roue (utiliser les bibliothèques C existantes).

Avis 2 : L'approche pratique (Par l'exemple)
Plutôt qu'une liste de règles, je propose un tutoriel basé sur "Le défi de l'Agent IA". Voici à quoi ressemblerait le tutoriel idéal :

Leçon 1 : Créer un programme qui "parle" à la mémoire (afficher des messages).

Leçon 2 : Créer une fonction qui calcule une pondération (Maths système).

Leçon 3 : Lier cette fonction à une bibliothèque dynamique (votre premier asm_import).

Leçon 4 : Créer un mini-agent qui boucle sur une entrée utilisateur.


---------------


Étape 1 : Le "Défi de l'Agent IA" (Progression par l'exemple)Nous allons construire un programme qui simule la logique d'un agent capable de traiter une donnée.Leçon 1 : Le "Hello World" SystèmeLe but est d'écrire en mémoire et d'afficher.Extrait de codefn main() {
   
     let message : *u32 = "Activation de l'agent";
     
    // Le code binaire pour imprimer est 0x70
    
    return 1; 
}



Leçon 2 : La logique de pondération (Le cerveau de l'agent)Nous créons une fonction pour calculer si une donnée est pertinente.Extrait de codefn evaluer_pertinence(donnee : u32) {
    
    if donnee > 50 {
        return 1; // Pertinent
    }
    return 0; // Ignorer
}



Leçon 3 : L'appel externe (L'extension)Ici, nous utilisons l'ID 300 (Module IA) que nous avons défini dans la VM.Extrait de codefn interroger_ia(prompt : *u32) {

    return asm_import(3, 300); 
}



Étape 2 : Référence Technique (Pour consultation future)Une fois que vous maîtrisez la logique ci-dessus, cette section devient votre manuel de poche.1. Mots-clés de la GrammaireMot-cléUtilisationletDéclare une variable ou un pointeur mémoire (let x : u32 = 10;)fnDéfinit une fonction (fn nom(args) { ... })returnTermine la fonction et stocke le résultat dans EAXif/elseBranchement conditionnel sur le sommet de la pile2. La Table des OpCodes (Niveau VM)0x01 (Const) : Pousse une valeur immédiate.0x10 (Add) : Somme les deux dernières valeurs de la pile.0x20 (Store) : Sauvegarde dans un registre.0x75 (Import) : Appel FFI (le cœur de la puissance de Phoenix).3. Gestion de la MémoireArène : Bloc de 8192 octets par défaut.Pointeurs : *u32 signifie que vous manipulez une adresse dans cette arène.


-----------------


Voici votre Premier Challenge : La Création d'un Agent de Filtrage.

Partie A : Le Challenge Pratique (Progression)

Objectif : Créer un programme en Phoenix qui analyse une liste de "données" (ex: des scores de pertinence) et ne garde que celles qui sont supérieures à un seuil défini.

Code de base à compléter :

Extrait de code

// Défi : Compléter la fonction de filtrage

fn filtrer_donnees(score : u32) {
    // Si score > 75, retourner 1 (Vrai), sinon 0 (Faux)
    // Astuce : Utilisez le IF conditionnel
}


fn main() {
    let score_actuel : u32 = 80;
    // Appel de la fonction et stockage du résultat
    return 0;
}



Essayez de compléter ce code. Si vous bloquez sur la syntaxe, c'est là que la référence ci-dessous devient utile.



Partie B : Référence Technique (Pour consultation)

Voici comment structurer les branchements logiques, essentiel pour votre challenge :

1. Structure de Branchement IF

Le processeur virtuel compare le sommet de la pile.

Syntaxe :

Extrait de code

if (condition) {
    // Bloc exécuté si (condition != 0)
} else {
    // Bloc exécuté si (condition == 0)
}


2. Architecture de la Mémoire (Visualisation)

Il est crucial de comprendre que Phoenix ne "cache" pas la mémoire. Quand vous manipulez une variable, vous travaillez directement dans l'arène allouée.

Règle d'or : Chaque variable let occupe un slot dans la pile (Stack), tandis que les données complexes (chaînes, objets) occupent l'arène (Heap).


------------

Partie A : Le Challenge Pratique

Vous devez compléter la logique pour que l'agent de filtrage soit fonctionnel. Voici la structure à remplir.

Extrait de code

// Challenge : Agent de Filtrage de Données

fn filtrer_donnees(score : u32) {
    // Écrivez votre logique ici
    // Rappel : la VM Phoenix dépile la condition pour le IF
    if score > 75 {
        return 1;
    }
    return 0;
}


fn main() {
    let score_test : u32 = 82;
    // Appelez filtrer_donnees(score_test)
    // Stockez le résultat et retournez-le
    return 0; 
}

Tentez de remplir les espaces vides et proposez-moi votre version. Je corrigerai la syntaxe et la gestion du registre EAX.



Partie B : Référence Technique — La gestion des pointeurs (*u32)

Pour réussir le challenge et aller plus loin, il faut comprendre comment Phoenix accède aux données. En Phoenix, un pointeur *u32 n'est pas juste une adresse, c'est une "clé d'accès" à une zone spécifique de votre arène mémoire (vos 32 Go).


1. Pourquoi utiliser *u32 ?

Performance : Au lieu de copier des données lourdes (comme une image ou un modèle IA), vous passez simplement l'adresse mémoire (*u32).

Accès direct : Avec *(ptr + offset), vous accédez directement à la donnée sans intermédiaire.


2. Visualisation de la VTable (Objet)

Dans le langage Phoenix, un "objet" est une structure stockée dans l'arène dont les premières cases contiennent des pointeurs vers les méthodes (la VTable).

Case 0 : Type de l'objet (Meta-data)

Case 1 : Pointeur vers la Classe (VTable)

Case 2+ : Variables d'instance (Données)


------------------------


