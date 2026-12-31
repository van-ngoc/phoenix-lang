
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


Phoenix Browser (phx_browser)

Navigateur web léger écrit en phoenix-lang (.phx), conçu autour d'une architecture zéro-GC déterministe et 

d'un ensemble complet de pages système locales (phx://).

. Compilation et tests

chmod +x install.sh

./install.sh

chmod +x build.sh package.sh verify_release.sh release.sh


./build.sh


. Lancement :

./build/phx_browser


=========================


* Phoenix-wireguard


        https://github.com/van-ngoc/phoenix-wireguard.git

    Paquets système recommandés :

        sudo apt-get update && sudo apt-get install -y wireguard-tools iproute2 libglfw3 libgl1 libssl3 zenity curl

Installation automatique (Recommandée)

        chmod +x install.sh uninstall.sh
    
        ./install.sh

    Installer :

        sudo install -m 0755 build/phoenix-wireguard /usr/local/bin/phoenix-wireguard

    Lancer :

        phoenix-wireguard



====================


* Phoenix-openvpn

        https://github.com/van-ngoc/phoenix-openvpn.git


        sudo apt update
  
        sudo apt install -y apt-transport-https curl
  
        sudo mkdir -p /etc/apt/keyrings
  
        curl -fsSL https://packages.openvpn.net/packages-repo.gpg | sudo tee /etc/apt/keyrings/openvpn.asc > /dev/null
  
        echo "deb [signed-by=/etc/apt/keyrings/openvpn.asc] https://packages.openvpn.net/openvpn3/debian trixie main" | sudo tee /etc/apt/sources.list.d/openvpn-packages.list
  
        sudo apt update
  
        sudo apt install -y openvpn3
        
        openvpn3 version
        
        
        
        ===========
        
        ./install.sh
        
        
        lancer :
        
        phoenix-openvpn

=============

