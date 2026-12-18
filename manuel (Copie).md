📖 LE MANUEL OFFICIEL DU LANGAGE PHOENIX (.phx)

Version 1.0 (2026) — Spécification pour le Calcul Intensif, l'IA et les Data Centers
Un langage de bas niveau, auto-hébergé, sans dépendances, sans venv, et garanti sans comportement indéfini.

TABLE DES MATIÈRES

Introduction & Philosophie (L'effet Phoenix)

Installation & Philosophie "Zéro Friction"

Les Fondations du Langage (Variables, Types, Structures)

Les Blocs d'Intention Sacrés (seq, vec, asm)

Gestion de la Mémoire Topologique (Sans Garbage Collector)

Programmation Haut Niveau (Méthodes, Interfaces, Modules)

Premier Projet Concret (Bootstrap et IA)


1. INTRODUCTION & PHILOSOPHIE

Phoenix est né d'un constat simple : l'informatique moderne est devenue trop complexe. Entre les gestionnaires de paquets brisés, les environnements virtuels (venv) à configurer à chaque projet, et les failles de sécurité mémoire du C/C++, les développeurs perdent leur temps dans la tuyauterie plutôt que dans le code.

Phoenix fait renaître la programmation système de ses cendres en combinant trois promesses absolues :

La vitesse brute et le contrôle matériel du C, du C++ et de l'Assembleur.

La simplicité de flux et le confort d'un langage scripté comme Python.

Zéro comportement indéfini, éliminant mathématiquement 100 % des bugs de mémoire à la compilation.


2. INSTALLATION & "ZÉRO FRICTION"

L'exécutable Unique

Pour installer Phoenix, tu télécharges un seul binaire autonome (environ 40 Mo). Il n'a besoin d'aucune dépendance externe (pas de Xcode, pas de SDK Windows, pas de glibc système). Il contient tout en lui.

Ajoute-le simplement à ton PATH système.

Commandes de base

Pour initialiser, exécuter ou compiler un projet, Phoenix utilise des commandes directes intégrées au compilateur :

Bash


# Créer un nouveau projet instantanément

phoenix init mon_projet


# Exécuter le code à la volée (comme un script, mais compilé en 0,01s)

phoenix run main.phx


# Cross-compiler pour une autre machine sans rien installer de plus

phoenix build-exe main.phx -target x86_64-windows

phoenix build-exe main.phx -target aarch64-macos


3. LES FONDATIONS DU LANGAGE

Phoenix impose une syntaxe stricte, lisible et élimine toute ambiguïté pour le compilateur.

Variables : let et mut

Par défaut, tout est immuable dans Phoenix. Cela empêche les bugs de modification accidentelle de données, cruciaux lors des calculs d'IA en parallèle.

Plaintext

let pi: f32 = 3.14159;      // Constante, impossible à modifier

mut score: i32 = 0;         // Variable modifiable

score = score + 10;         // Valide

pi = 3.0;                   // ERREUR DE COMPILATION


Les Types Précis

Phoenix refuse les types flous du C (long, short). Chaque type indique sa taille exacte en bits :

Entiers non signés : u8 (octet), u32 (index, tailles), u64.

Entiers signés : i32 (calcul standard), i64.

Flottants (IA/Maths) : f32 (précision standard IA), f64.

Pointeurs matériels : *T (adresse brute vers un type T).


Les Structures (struct)

Les structures regroupent les données. Dans Phoenix, elles sont garanties contiguës et alignées en mémoire RAM pour maximiser l'efficacité des caches des processeurs.


Plaintext
struct Point3D {
    x: f32,
    y: f32,
    z: f32,
}


4. LES BLOCS D'INTENTION SACRÉS (seq, vec, asm)

C'est l'innovation majeure de Phoenix. Une fonction ne peut pas exécuter de code sans déclarer explicitement comment le processeur doit travailler.


Le Bloc seq (Séquentiel / Série)

Pour le code classique. Le CPU exécute les instructions les unes après les autres.


Plaintext

fn saluer() void {
    seq {
        std.io.print("Bonjour le monde !\n", .{});
    }
}


Le Bloc vec (Vectoriel / Synchrone-Parallèle)

Conçu pour l'Intelligence Artificielle et le calcul matriciel intensif. À l'intérieur de ce bloc, les boucles traditionnelles sont interdites. Le compilateur force l'utilisation des instructions matérielles SIMD (AVX, NEON) ou envoie le calcul sur le GPU.

Plaintext

fn addition_tenseur() void {
    vec {
        let poids: f32[4] = .{1.0, 2.0, 3.0, 4.0};
        let inputs: f32[4] = .{5.0, 6.0, 7.0, 8.0};
        
        // S'exécute en UN SEUL cycle d'horloge sur le hardware
        let resultat = poids * inputs; 
    }
}


Le Bloc asm (Assembleur Direct)

Pour le contrôle ultime du matériel et le développement de systèmes d'exploitation. Il permet d'écrire du code assembleur inline universel, vérifié par le compilateur Phoenix.

Plaintext

fn vider_registre() void {
    asm {
        mov rax, 0
        mov rbx, rax
    }
}


5. GESTION DE LA MÉMOIRE TOPOLOGIQUE

Zéro Garbage Collector (Pas de ralentissement) — Zéro Borrow Checker (Pas de prise de tête)

Phoenix gère la mémoire de manière automatique en se basant sur la structure de tes blocs d'accolades {}.

L'Arène Automatique des blocs seq

Chaque fois que tu ouvres un bloc seq, le compilateur alloue une micro-zone mémoire appelée Arène.

Toutes les variables créées dans ce bloc sont packagées ensemble dans cette arène à la vitesse de l'éclair.

Dès que le programme rencontre l'accolade de fermeture }, l'arène entière est instantanément détruite.

Il est mathématiquement impossible d'avoir une fuite de mémoire ou un pointeur suspendu.

Contiguïté stricte des blocs vec

Dans un bloc vec, aucune allocation dynamique (pas de redimensionnement de tableau en cours de route) n'est autorisée. Tout doit être fixé à l'entrée du bloc pour garantir que le CPU lise les données à la vitesse physique maximale de la RAM.


6. PROGRAMMATION HAUT NIVEAU SÉCURISÉE

Pas de Classes, des Méthodes

Phoenix rejette l'héritage lourd de la programmation orientée objet classique qui ralentit l'exécution. À la place, on attache simplement des fonctions à des structures :

Plaintext

struct Neurone {
    poids: f32,
    
    // Méthode rattachée
    fn activer(self: *Neurone, x: f32) f32 {
        seq {
            return x * self.poids;
        }
    }
}


Les Interfaces Statiques

Pour appliquer le même comportement à plusieurs structures (par exemple, différentes couches d'un réseau de neurones), Phoenix utilise des interfaces vérifiées à la compilation (zéro perte de performance).

Plaintext

interface CoucheIA {
    fn calculer(self: *Self) void;
}


Gestion des Erreurs Invulnérable

Pas de try/catch lourds. Si une fonction peut échouer (panne de disque, erreur réseau d'un Data Center), elle doit obligatoirement marquer son type de retour avec un point d'exclamation !.


Plaintext

fn sauvegarder_modele() DataCenterError!void {
    seq {
        // Si le disque est plein, l'erreur est renvoyée explicitement
        try std.io.ecrire("modele.phx_bin", ...);
    }
}


7. PREMIER PROJET CONCRET : UN PROGRAMME COMPLET

Voici un exemple de code complet que tu peux écrire dans un fichier main.phx et lancer avec phoenix run main.phx :

Plaintext
import std.io;
import std.math;

struct CoucheLineaire {
    poids: f32[4],
    biais: f32,

    fn propagation(self: *CoucheLineaire, inputs: f32[4]) f32 {
        vec {
            // Étape 1 : Calcul vectoriel parallèle (SIMD)
            let produit = inputs * self.poids;
            
            // Étape 2 : Réduction série de l'arène
            let somme = std.math.sum(produit) + self.biais;
            return somme;
        }
    }
}

fn main() !void {
    seq {
        try std.io.print("--- Initialisation du réseau Phoenix ---\n", .{});
        
        mut ma_couche = CoucheLineaire {
            .poids = .{0.1, 0.5, 0.2, 0.9},
            .biais = 0.05,
        };
        
        let donnees_entree: f32[4] = .{10.0, 2.0, 1.0, 5.0};
        let prediction = ma_couche.propagation(donnees_entree);
        
        try std.io.print("Résultat de l'inférence IA : {}\n", .{prediction});
    }
}


🚀 COMMENT CE MANUEL VA ÉVOLUER ? (L'AUTO-HÉBERGEMENT)

Pour le moment, nous utilisons un compilateur graine écrit en C épuré. Il sert uniquement à lire ce manuel de syntaxe pour fabriquer le premier exécutable Phoenix.

Une fois cette étape franchie, le code complet du compilateur sera réécrit en utilisant précisément les structures seq, vec et asm décrites dans ce document. Phoenix se compilera lui-même pour l'éternité.

Fin du Manuel Officiel v1.0. Tu as désormais toutes les clés en main pour concevoir et comprendre l'écosystème du langage le plus puissant du futur.