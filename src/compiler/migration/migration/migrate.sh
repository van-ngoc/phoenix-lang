
#!/bin/bash
# Script de migration vers PHX native
echo "Migration Phoenix OS vers architecture PHX..."
# Création de la nouvelle structure
mkdir -p src/compiler src/runtime src/lib include
# Déplacement et renommage des fichiers logiques
mv src/lexer.c src/compiler/lexer.phx
mv src/parser.c src/compiler/parser.phx
# ... (répétez pour chaque module)
echo "Migration terminée. Mise à jour des en-têtes ABI..."
# Remplacement des .h par .phx dans le code
sed -i 's/\.h/\.phx/g' src/compiler/*.phx
echo "Architecture prête pour le bootstrap natif."