# Fenêtres GTK 3 et vues WebKit2GTK 4.1

Les modules Phoenix utilisent les liaisons Linux de `src/desktop.c`. Les
bibliothèques sont chargées à la demande. Les programmes sans interface
graphique n'ont pas besoin de GTK ou de WebKit. Pour afficher une page, prévoir
`libgtk-3.so.0`, `libgdk-3.so.0`, `libglib-2.0.so.0` et
`libwebkit2gtk-4.1.so.0` avec leurs dépendances.

Depuis la racine du dépôt, utiliser le compilateur reconstruit localement.

```sh
sh install.sh --local --rebuild --build-only
./build/phxc examples/gtk_webkit.phx -o /tmp/phoenix-web
/tmp/phoenix-web
```

Le programme charge une page HTML locale. Pour ouvrir une URL, appeler
`Engine.WebKit2.loadUri(browser, uri)` à la place de `loadHtml`.

| Module | API disponible |
|---|---|
| Engine.Gtk | init, window, add, show, resize, alive, destroy, run |
| Engine.Gdk | displayName, width, height |
| Engine.GdkX11 | isX11, xid |
| Engine.GLib | pending, iterate, sleepMs |
| Engine.WebKit2 | create, loadUri, loadHtml, title, uri, loading, stop, reload |
| Engine.DL | dlopen, dlsym, valid, dlclose |

Utiliser les fonctions graphiques depuis le thread principal. Les créations
renvoient un identifiant opaque ou 0 en cas d'échec. Une fenêtre accepte
une vue WebKit comme enfant unique. Après `show`, Gdk lit les dimensions
de la fenêtre native. `xid` renvoie 0 si le widget n'est pas réalisé ou si
le backend actif ne prend pas en charge X11.

`Gtk.run(win)` traite les événements jusqu'à la fermeture. Pour intégrer une
boucle existante, utiliser `GLib.iterate(0)` sans attendre ou `GLib.iterate(1)`
pour attendre un événement. Les chargements WebKit sont asynchrones. Le titre
et l'URI peuvent être vides au début. La destruction du parent invalide
aussi sa vue. La VM libère les objets restants à la fin de l'exécution.

`DL.dlopen` ouvre une bibliothèque de confiance. `DL.dlsym` permet de vérifier
la présence d'un symbole. Son identifiant est invalidé par `DL.dlclose`.
Les appels C emploient des signatures définies dans la VM. L'appel arbitraire
d'une adresse native n'est pas exposé.

```sh
sh tests/desktop.sh
# Avec xvfb-run et xauth pour tester X11 et le chargement HTML
sh tests/desktop.sh --x11
```

## X11 et régions Cairo

La compilation du pont nécessite les en-têtes Xlib (`libx11-dev` sur Debian).
Les opérations de région chargent `libcairo.so.2` et fonctionnent sans écran.
Pour X11, lancer le programme avec `GDK_BACKEND=x11` sur un affichage X11 ou
XWayland disponible. Les fonctions X11 renvoient 0 sous Wayland natif.

- `Engine.X11.refreshClients()` relit `_NET_CLIENT_LIST` sur la racine et
  renvoie le nombre de clients. `clientAt(i)` lit cette copie, à partir de 0.
  Un gestionnaire de fenêtres sans cette propriété donne une liste vide.
- `root()`, `parent(xid)` et `reparent(xid, target, x, y)` utilisent des XID.
  Obtenir celui d'un widget avec `Engine.GdkX11.xid(win)` après `Gtk.show`.
  Un changement de parent réussi renvoie 1. Pour une fenêtre intégrée, restaurer
  son parent initial avant de détruire la fenêtre hôte.
- `watch(xid)` active les notifications de structure. `unwatch(xid)` arrête
  le suivi. `Engine.GLib.iterate(0)` traite les événements sans attendre.
  Vider ensuite la file avec `Engine.X11.poll()` jusqu'à 0. La file conserve
  les 256 dernières notifications. La destruction retire le suivi du XID.

| Type retourné par poll | Champs lisibles avant le prochain poll |
|---|---|
| configureNotify() = 22 | eventWindow(), eventX(), eventY(), eventWidth(), eventHeight() |
| reparentNotify() = 21 | eventWindow(), eventParent(), eventX(), eventY() |
| destroyNotify() = 17 | eventWindow() |

`Engine.Cairo.region()` crée une région vide. Utiliser `unionRect`,
`subtractRect`, `contains` et `isEmpty` pour la construire et la vérifier.
`Engine.Gdk.shapeCombineRegion(win, r, dx, dy)` applique la région au widget
réalisé et correspond à `gdk_window_shape_combine_region`. GDK conserve une
copie et applique la forme au cycle de rendu suivant. Libérer la région avec
`Engine.Cairo.destroy(r)`. Pour retrouver la forme rectangulaire, appeler
`Engine.Gdk.resetShape(win)`.

```sh
./build/phxc examples/x11_cairo.phx -o /tmp/phoenix-shape
GDK_BACKEND=x11 /tmp/phoenix-shape
sh tests/x11_cairo.sh
# Test isolé avec Xvfb, xauth et les en-têtes Xext
sh tests/x11_cairo.sh --x11
```
