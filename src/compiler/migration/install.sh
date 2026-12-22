
#!/bin/bash
# PHX-CORE-V2 - Script d'installation native
set -e # Arrêt immédiat en cas d'erreur
echo "--- Installation de PHX-CORE-V2 ---"



# 1. Vérification des prérequis
if [ ! -d "src" ]; then
echo "Erreur : Dossier 'src' introuvable. Veuillez lancer ce script à la racine du projet."
exit 1
fi


# 2. Compilation du compilateur racine (Bootstrap)
# Utilise le compilateur actuel pour générer le binaire final 'phxc'
echo "Compilation du compilateur PHX..."
gcc -o phxc src/compiler/main.c src/compiler/parser.c src/compiler/lexer.c src/compiler/linker.c
# 3. Installation des bibliothèques système
echo "Installation des headers et bibliothèques dans /usr/local/include/phx..."
sudo mkdir -p /usr/local/include/phx
sudo cp std/*.phx /usr/local/include/phx/
# 4. Déplacement du binaire
sudo cp phxc /usr/local/bin/
echo "Installation terminée."
# 5. Test de validation
echo "Vérification de l'installation..."
phxc --version && echo "PHX-CORE-V2 est opérationnel."