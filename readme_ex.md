
voir appli codé en phx : 

* Phoenix Code Ide

https://github.com/van-ngoc/phoenix-code-ide.git


Le Workﬂow complet (Le "Build Loop") Pour automatiser entièrement le cycle, voici la séquence à exécuter dans votre terminal :

1. Rendre le script exécutable

chmod +x check_deps.sh

2. Vérifier et installer les dépendances

./check_deps.sh

3. Compiler le projet (Mode Production)

phxc build main.phx --target x86_64-linux-gnu --prod --output phoenix-code-ide-21

4. Lancer l'application

./phoenix-code-ide-21


=========


* Phoenix Browser

https://github.com/van-ngoc/phx_browser.git

