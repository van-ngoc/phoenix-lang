( mettre en mode Code )

        Phoenix Programming Language


. Nouveau langage de programmation informatique de Bottom-Up

. De asm à cobol , prolog 

. Extension en .phx 

. Compilateur : phxc


* Download du compilateur:

*         le compilateur version 1 est passe la qualification ( voir readme_qualification.md )

*         le compilateur actuel est la version 2

        curl -fsSL https://raw.githubusercontent.com/van-ngoc/phoenix-lang/main/install.sh | sh


* Exemples d'appli codes avec phoenix-lang en .phx

        https://github.com/van-ngoc/phoenix-code-ide.git

        https://github.com/van-ngoc/phx_browser.git

        https://github.com/van-ngoc/phoenix-wireguard.git

        https://github.com/van-ngoc/phoenix-openvpn.git
  

* Compilation :

        phxc hello.phx hello



* exécution

  phxc run hello

        phxc run hello
                [VM] Initialisation de la mémoire machine.
                [VM] Chargement du binaire : hello.bin
                Bienvenue dans Phoenix : le nouveau langage de programmation


  ou avec vm

  phx-vm hello

        phx-vm hello
                [VM] Initialisation de la mémoire machine.
                [VM] Chargement du binaire : hello.bin
                Bienvenue dans Phoenix : le nouveau langage de programmation


   ou en hex

  hexdump -C hello.bin

       hexdump -C hello.bin
  
00000000  41 41 41 41 41 41 41 41  41 41 41 41 41 41 41 41  |AAAAAAAAAAAAAAAA|
*
00000110  41 41 41 41 04 00 00 00  02 00 00 00 0b 00 00 00  |AAAA............|
00000120  00 00 00 00 05 00 00 00  17 00 00 00 42 69 65 6e  |............Bien|
00000130  76 65 6e 75 65 20 64 61  6e 73 20 50 68 6f 65 6e  |venue dans Phoen|
00000140  69 78 00 00 20 00 00 00  00 00 00 00 21 00 00 00  |ix.. .......!...|
00000150  00 00 00 00 72 00 00 00  00 00 00 00 01 00 00 00  |....r...........|
00000160  20 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  | ...p...........|
00000170  3a 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |:...p...........|
00000180  20 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  | ...p...........|
00000190  6c 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |l...p...........|
000001a0  65 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |e...p...........|
000001b0  20 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  | ...p...........|
000001c0  6e 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |n...p...........|
000001d0  6f 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |o...p...........|
000001e0  75 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |u...p...........|
000001f0  76 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |v...p...........|
00000200  65 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |e...p...........|
00000210  61 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |a...p...........|
00000220  75 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |u...p...........|
00000230  20 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  | ...p...........|
00000240  6c 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |l...p...........|
00000250  61 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |a...p...........|
00000260  6e 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |n...p...........|
00000270  67 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |g...p...........|
00000280  61 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |a...p...........|
00000290  67 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |g...p...........|
000002a0  65 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |e...p...........|
000002b0  20 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  | ...p...........|
000002c0  64 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |d...p...........|
000002d0  65 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |e...p...........|
000002e0  20 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  | ...p...........|
000002f0  70 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |p...p...........|
00000300  72 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |r...p...........|
00000310  6f 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |o...p...........|
00000320  67 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |g...p...........|
00000330  72 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |r...p...........|
00000340  61 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |a...p...........|
00000350  6d 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |m...p...........|
*
00000370  61 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |a...p...........|
00000380  74 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |t...p...........|
00000390  69 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |i...p...........|
000003a0  6f 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |o...p...........|
000003b0  6e 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |n...p...........|
000003c0  0a 00 00 00 70 00 00 00  00 00 00 00 01 00 00 00  |....p...........|
000003d0  00 00 00 00 0a 00 00 00  00 00 00 00 0a 00 00 00  |................|
000003e0  00 00 00 00                                       |....|
000003e4
.
*
*
 
Folders :

. Engine/Photos-Images

. Engine/Frontend

. Engine/Backend


*
*

# Exemple de commandes "Industrielles"​

phxc --check app.phx        # Analyse syntaxique et sémantique uniquement​

phxc --dump-ast app.phx     # Génère le graphe de l'arbre​

phxc --lsp                  # Lance le serveur pour VSCode / Vim​

phxc --fix app.phx          # Applique les corrections automatiques suggérées​


*

ex : phxc --dump-ast hello.phx
*
Contenu lu : //hello.phx
fn main() {
    let message : *u32 = "Bienvenue dans Phoenix";
    printf("%s : le nouveau langage de programmation\n", message);
    return 0;
}

Compiling...
--- AST STRUCTURE ---
- [PROGRAM] Nom: program, Val: 0
  - [FUNC] Nom: main, Val: 0
    - [BLOCK] Nom: block, Val: 0
      - [LET] Nom: message, Val: 0
        - [STRING] Nom: Bienvenue dans Phoenix, Val: 0
      - [CALL] Nom: printf, Val: 0
        - [STRING] Nom: %s : le nouveau langage de programmation
, Val: 0
        - [IDENT] Nom: message, Val: 0
      - [RETURN] Nom: return, Val: 0
        - [ARG] Nom: val, Val: 0

---

@asm : Le "Dernier Rempart"

Dans Phoenix, @asm n'est pas là pour écrire tout votre programme (ce serait illisible et non portable). 

Il est là pour atteindre ce que le processeur seul peut faire.

Il agit comme une fenêtre ouverte sur les registres du CPU (RAX, RBX, etc.) depuis votre code .phx.

// Exemple : Appel système brut pour écrire sur la sortie standard​

fn sys.raw_write(fd : int, msg : str) {​
@asm {​
mov rax, 1              // ID du syscall write​
mov rdi, fd             // Premier argument : file descriptor​
mov rsi, msg            // Deuxième argument : buffer​
mov rdx, 64             // Longueur fixe​
syscall                 // Déclenchement de l'interruption CPU​
    }​
}​    


*
*

*




1. Fondations (Le Noyau)
Architecture Bottom-Up : Système auto-hébergé, sans aucune dépendance envers des bibliothèques externes (type libc).

Bootloader Souverain : Passage en mode 64-bit et vérification cryptographique (SIGN) dès la mise sous tension.

Gestion Mémoire : Allocation haute performance via Bitmap et Heap Kernel aligné (8 octets).

Ordonnanceur : Multi-niveaux (Round-Robin/Priorité) permettant une gestion déterministe des tâches IA.

2. Couche de Communication & Persistance
VFS (Virtual File System) : Couche d'abstraction unifiant l'accès disque.

PhoenixFS : Système de fichiers propriétaire avec journalisation circulaire et accès DMA (Zero-Copy) pour les poids des modèles IA.

Protocole Phoenix-DOM : Format binaire d'interface (80 octets/nœud) permettant un rendu GPU ultra-rapide sans parsing textuel lourd.

IPC : Mémoire partagée (SHM) pour des échanges de tenseurs à haute vélocité entre processus.

3. Moteur IA Natif
Inférence souveraine : Intégration native de l'architecture Transformer (Attention, FFN, RMSNorm) optimisée pour le format TurboQuant MUX32.

Indépendance : Support multi-ISA (NVIDIA, AMD, Asie) via une abstraction matérielle (GPU.China.Unified).

4. Sécurité & Build
Protocole SIGN : Intégrité garantie par signature cryptographique (RSA/ECC) pour chaque module du système.

Compiler Daemon : Processus d'auto-compilation intégré, validant l'intégrité de chaque module avant le packaging final.

État de l'Archivage (v0.1)
Version officielle : PHX-V0.1-2026-06-04.

Statut : Constitution figée.

Capacité : Système prêt pour l'implémentation sur matériel cible (bare metal) ou simulation d'exécution.

