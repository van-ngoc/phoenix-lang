

        Phoenix Programming Language


. Nouveau langage de programmation informatique de Bottom-Up

. De asm à cobol , prolog 

. Extension en .phx 

. Compilateur : phxc


* Download du compilateur:

curl -fsSL https://raw.githubusercontent.com/van-ngoc/phoenix-lang/main/install.sh | sh


* compilation :

phxc hello.phx hello



* exécution

  phxc run hello

  ou avec vm

  phx-vm hello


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

