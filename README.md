# Dispositif d’Informations Horaire

Le **Dispositif d’Informations Horaire** (DIH) est un module destiné à
afficher l’emploi du temps de la salle de l’ESEO devant laquelle il est
placé. Le projet s’appelait auparavant *WhatHereWhen*.

Firmware en C pour un ESP32-S3-WROOM-1 avec un écran e-paper 4,2", un lecteur
RFID RC522 et quatre boutons. Il reprend le projet
[AgenDynamics](https://github.com/Ben11rabe/AgenDynamics) de l’équipe
précédente (même matériel, même API de planning), réécrit en ESP-IDF pur :
voir [Projet d’origine](#projet-dorigine--agendynamics).

**Sommaire**

- [Ce que fait le firmware](#ce-que-fait-le-firmware)
- [Matériel](#matériel)
- [Installer l’environnement](#installer-lenvironnement)
- [VS Code](#vs-code) ([raccourcis clavier](#raccourcis-clavier))
- [Port série (UART)](#port-série-uart)
- [Débogage](#débogage)
- [Au quotidien](#au-quotidien)
- [Travailler en équipe : issues, branches, pull requests](#travailler-en-équipe--issues-branches-pull-requests)
- [Organisation du code](#organisation-du-code)
- [L’API de planning](#lapi-de-planning)
- [Projet d’origine : AgenDynamics](#projet-dorigine--agendynamics)
- [Différences avec l’ancien firmware](#différences-avec-lancien-firmware)
- [Remarques](#remarques)

## Ce que fait le firmware

- Affiche le **cours en cours** (ou *SALLE LIBRE* jusqu’au prochain) et le
  **cours suivant** de la salle, depuis l’API de planning de l’ESEO,
  rechargés toutes les heures pendant les heures de cours (8 h–18 h en
  semaine, réglable). Entre deux téléchargements, le module dort et se
  réveille sans Wi-Fi quand un cours commence ou se termine. La nuit et le
  week-end, il ne télécharge rien jusqu’aux prochaines heures de cours (une
  fois par 24 h au plus). L’écran n’est redessiné que si ce qu’il affiche
  change.
- Tant qu’aucune salle n’est choisie, ou si on maintient le bouton, le module
  crée son propre **réseau Wi-Fi de configuration** : on scanne le QR code
  affiché, et la page où choisir la salle s’ouvre. Le choix est enregistré en
  flash et survit aux coupures de courant.
- Si le réseau tombe, le dernier planning reste affiché avec la mention
  *Hors ligne*. Sans planning enregistré, le module réessaie après 1, 2, 5, 15
  puis 30 min, pour ne pas vider la batterie.
- Pendant sa courte période connectée au Wi-Fi, le module expose une route
  HTTP de diagnostic en lecture seule : `GET /health`. Elle répond
  `{"status":"ok"}` et n’est plus accessible quand le module se rendort.

## Matériel

| Composant | Signal | GPIO |
| --- | --- | --- |
| Écran e-paper GDEW042T2 (SPI2/FSPI) | MOSI / CLK / CS | 11 / 12 / 10 |
| | DC / RST / BUSY | 9 / 8 / 7 |
| RC522 (SPI3) | MISO / MOSI / SCK / SDA | 18 / 17 / 16 / 15 |
| | RST | non utilisé (reset logiciel) ; à régler dans menuconfig s’il est câblé |
| Bouton de configuration (poussoir vers GND, pull-up interne) | | 4 |
| Interrupteur marche/arrêt | sur le **+** de l’alimentation, avant le régulateur | – |

L’interrupteur coupe l’alimentation et n’occupe aucune broche ; il ne coupe
pas celle qui arrive par le câble USB. La salle choisie est conservée.

Toutes les broches se changent dans `idf.py menuconfig`.

Broches à **ne pas utiliser** sur l’ESP32-S3-WROOM-1 :

- **GPIO 26 à 32** : reliées à la flash ; **33 à 37** aussi sur les modules à
  PSRAM octale (variantes R8) ; les GPIO 22 à 25 n’existent pas. Le câblage
  de l’ancienne carte ESP32 (DC 32, BUSY 33, RST 27, boutons 25/26) ne se
  reprend donc pas tel quel.
- **GPIO 19 / 20** : USB natif (journal, flash et JTAG sans sonde).
- **GPIO 43 / 44** : UART0 (journal et flash par le convertisseur USB-série).
- **GPIO 0, 3, 45, 46** : broches de démarrage (*strapping*).

L’écran utilise les broches IO_MUX du bus FSPI (10/11/12), et le bouton
une des GPIO 0–21 : seules celles-ci peuvent réveiller le S3 du Deep-sleep.

### Couper l’alimentation de l’écran (prochain PCB)

Le firmware sait couper l’alimentation de l’écran entre deux
rafraîchissements, mais il faut un interrupteur sur la carte :

- un P-MOSFET ou un *load switch* sur le VCC de l’écran, commandé par une
  GPIO libre (par exemple la **GPIO 14**) ;
- une résistance qui le garde **ouvert** quand la GPIO est flottante
  (démarrage, flash) : vers le 3,3 V pour un P-MOSFET.

Puis, dans `idf.py menuconfig` → *E-paper display* : régler *Display VCC power
control GPIO*, et cocher *active-low* pour un P-MOSFET. **Laisser -1 sur une
carte sans interrupteur** : sinon l’écran, toujours alimenté, serait maintenu
hors de sa veille et consommerait plus.

## Installer l’environnement

Tout l’environnement de développement (ESP-IDF 5.5.2, compilateurs,
`idf.py`, esptool, GDB, OpenOCD, clangd) est dans un
**conteneur de développement** : l’image officielle d’Espressif
`espressif/idf:v5.5.2`, complétée par `.devcontainer/Dockerfile`. VS Code
ouvre le projet *dans* ce conteneur, avec l’extension ESP-IDF installée
dedans. Sur sa machine, il ne faut que **Docker**, **VS Code** et
l’extension **Dev Containers** : tout le monde compile avec exactement les
mêmes outils, et rien d’autre n’est installé.

L’image est figée par son empreinte (`sha256`) dans le `Dockerfile` : le
tag `v5.5.2` peut être reconstruit par Espressif, l’empreinte non.

### 1. Installer Docker

- **NixOS** : dans `configuration.nix`, puis `sudo nixos-rebuild switch` et
  se reconnecter :

  ```nix
  virtualisation.docker.enable = true;
  users.users.<votre-nom>.extraGroups = [ "docker" "dialout" ];
  ```

- **Autres Linux** : Docker Engine depuis les paquets de la distribution
  (ou [docs.docker.com/engine/install](https://docs.docker.com/engine/install/)),
  puis `sudo usermod -aG docker,dialout $USER` et se reconnecter.
- **Windows** : [Docker Desktop](https://www.docker.com/products/docker-desktop/)
  avec le moteur WSL2. Cloner le dépôt **dans WSL** (pas sur `C:`), sinon la
  compilation est très lente. Pour la carte en USB, voir
  [Port série](#port-série-uart).
- **macOS** : [Docker Desktop](https://www.docker.com/products/docker-desktop/).
  Docker sur Mac ne voit pas les ports USB : voir
  [Port série](#port-série-uart).

Vérifier : `docker run --rm hello-world` affiche *Hello from Docker!*.

### 2. Installer VS Code et Dev Containers

Installer [VS Code](https://code.visualstudio.com) (sur NixOS :
`pkgs.vscode`) et l’extension **Dev Containers**
(`ms-vscode-remote.remote-containers`), que le dépôt recommande à
l’ouverture.

**Windows** : ajouter aussi l’extension **WSL** (`ms-vscode-remote.remote-wsl`)
et ouvrir le projet depuis WSL : `code .` dans le terminal WSL, dans le
dossier cloné, puis *Reopen in Container* comme ci-dessous.

### 3. Cloner et ouvrir dans le conteneur

```bash
git clone https://github.com/TechieOllie/Dispositif-d-Informations-Horaire.git
code Dispositif-d-Informations-Horaire
```

VS Code propose **Reopen in Container** (sinon `Ctrl+Shift+P` → *Dev
Containers: Reopen in Container*). La première fois, il télécharge l’image
(environ 4,3 Go) et la complète : quelques minutes. Ensuite, la fenêtre
s’ouvre en quelques secondes. Le coin en bas à gauche affiche *Dev
Container: Dispositif d’Informations Horaire*, et le terminal de VS Code est
dans le conteneur.

Vérifier, dans ce terminal : `idf.py --version` affiche `ESP-IDF v5.5.2`.

Linux hors NixOS et Debian/Ubuntu : si le port série est refusé
(*Permission denied*), le groupe qui possède les ports sur la machine n’a
pas le numéro attendu. Le lire avec `getent group dialout` (le 3ᵉ champ),
lancer VS Code avec `DIALOUT_GID=<ce numéro> code .`, puis *Dev Containers:
Rebuild Container*.

### 4. Configurer le module

Rien à renseigner pour le Wi-Fi : par défaut, le module se connecte au réseau
ouvert `IoT`.

Pour tester sur un autre réseau (2,4 GHz), renseigner *Test network SSID* et
*Test network password* dans `idf.py menuconfig` → *Dispositif d’Informations
Horaire*, puis recompiler et flasher. Vider le SSID pour revenir à `IoT`. Ces
valeurs restent dans `sdkconfig`, ignoré par git, mais sont en clair dans le
firmware.

Pour choisir la salle, au premier démarrage :

1. scanner le QR code de l’écran avec l’appareil photo du téléphone, ou
   rejoindre le réseau `DIH-XXXX` avec le mot de passe affiché (il change à
   chaque démarrage) ;
2. la page de configuration s’ouvre, ou une notification la propose ; sinon,
   rester connecté malgré l’absence d’Internet et ouvrir
   `http://192.168.4.1` ;
3. choisir la salle et valider : le module redémarre et affiche son planning.

Pour changer de salle ensuite, **maintenir le bouton 2 s**. Sans choix au bout
de 10 min (réglable), le module revient à sa salle actuelle ; s’il n’en a pas,
il s’endort jusqu’à un appui sur le bouton ou un redémarrage.

Sans bouton câblé, effacer les réglages avec
`parttool.py --port /dev/ttyACM0 erase_partition --partition-name nvs`, puis
redémarrer le module.

`sdkconfig.defaults` n’est lu qu’à la création de `sdkconfig` : après l’avoir
modifié, lancer `idf.py fullclean` (ou supprimer `sdkconfig`).

En venant d’une copie compilée pour l’ancien ESP32, changer de cible une
fois : `idf.py set-target esp32s3` (recrée `sdkconfig` et vide `build/`).

### 5. Compiler et flasher

`Ctrl+E` puis `D` (*ESP-IDF: Build, Flash and Start a Monitor on Your
Device*), ou dans le terminal du conteneur :

```bash
idf.py build flash monitor
```

On quitte le moniteur avec `Ctrl+]`. Pour les badges : passer un badge, le
journal affiche `rfid: card 06 35 23 D4 ...` ; ajouter cet UID à
`CONFIG_DIH_ADMIN_UIDS`. Tant que la liste est vide, **n’importe quel**
badge ouvre le menu (un avertissement s’affiche au démarrage).

## VS Code

Une fois le projet ouvert dans le conteneur, ces extensions y sont
installées automatiquement (`.devcontainer/devcontainer.json`) :

- **ESP-IDF** (`espressif.esp-idf-extension`) : compiler, flasher, moniteur
  série, menuconfig, débogage JTAG et core dumps, depuis la barre d’état en
  bas ou `Ctrl+Shift+P` → *ESP-IDF: …*. Elle utilise l’ESP-IDF de l’image.
  **Ne jamais lancer son installateur** (*Open ESP-IDF Installation
  Manager*, EIM) : il installerait un deuxième ESP-IDF.
- **clangd** (`llvm-vs-code-extensions.vscode-clangd`) : autocomplétion,
  navigation et erreurs en direct. clangd est dans l’image : c’est celui
  d’Espressif (`esp-clang`), le seul qui connaît l’architecture Xtensa de
  l’ESP32-S3 ; un clangd standard échoue sur chaque fichier. Refuser si
  l’extension propose d’en télécharger un.

**Compiler une fois** (`Ctrl+E` `B` ou `Ctrl+Shift+B`) : clangd lit
`build/compile_commands.json`, qui n’existe qu’après une compilation. Si
des erreurs d’en-têtes introuvables restent affichées, `Ctrl+Shift+P` →
*clangd: Restart language server*.

À **ne pas** installer : **C/C++ de Microsoft** (`ms-vscode.cpptools`), dont
l’IntelliSense entre en conflit avec clangd (il est désactivé dans
`.vscode/settings.json` si l’extension est déjà là). Le débogueur de
l’extension ESP-IDF n’en a pas besoin.

Si l’extension ESP-IDF affiche *No ESP-IDF Setups found* : `Ctrl+Shift+P` →
*Dev Containers: Rebuild Container*. L’extension enregistre elle-même le
chemin d’ESP-IDF dans `idf.currentSetup` (`.vscode/settings.json`).

Les mêmes actions existent aussi en tâches (*Terminal → Run Task*) :

| Tâche | Commande |
| --- | --- |
| Build (`Ctrl+Shift+B`) | `idf.py build` |
| Flash | `idf.py flash` |
| Flash and monitor | `idf.py flash monitor` |
| Monitor | `idf.py monitor` |
| Core dump: show last crash | `idf.py coredump-info` |
| Core dump: open in GDB | `idf.py coredump-debug` |
| Menuconfig | `idf.py menuconfig` |
| Full clean | `idf.py fullclean` |

### Raccourcis clavier

L’extension ESP-IDF fournit ses raccourcis sous forme d’**accords** : on
appuie sur `Ctrl+E` (`Cmd+I` sur macOS), on relâche, puis on tape la lettre.
`Ctrl+E` n’ouvre donc plus la recherche de fichiers : utiliser `Ctrl+P`.

| Action | Linux / Windows | macOS |
| --- | --- | --- |
| **Compiler, flasher et ouvrir le moniteur** | `Ctrl+E` `D` | `Cmd+I` `D` |
| Compiler | `Ctrl+E` `B` (ou `Ctrl+Shift+B`, tâche *Build*) | `Cmd+I` `B` |
| Flasher | `Ctrl+E` `F` | `Cmd+I` `F` |
| Moniteur série | `Ctrl+E` `M` | `Cmd+I` `M` |
| Choisir le port série | `Ctrl+E` `P` | `Cmd+I` `P` |
| Menuconfig (éditeur graphique) | `Ctrl+E` `G` | `Cmd+I` `G` |
| Menuconfig classique (terminal) | `Ctrl+E` `Ctrl+G` | `Cmd+I` `Cmd+G` |
| Full clean | `Ctrl+E` `X` | `Cmd+I` `X` |
| Effacer toute la flash | `Ctrl+E` `R` | `Cmd+I` `R` |
| Taille du firmware (RAM, flash) | `Ctrl+E` `S` | `Cmd+I` `S` |
| Terminal avec l’environnement ESP-IDF | `Ctrl+E` `T` | `Cmd+I` `T` |
| Chercher dans la doc ESP-IDF | `Ctrl+E` `Q` | `Cmd+I` `Q` |
| Dernier plantage (core dump) ¹ | `Ctrl+E` `C` | `Cmd+I` `C` |
| Dernier plantage dans GDB ¹ | `Ctrl+E` `Shift+C` | `Cmd+I` `Shift+C` |

¹ Pas fournis par l’extension : à ajouter une fois dans ses raccourcis
**utilisateur**, car VS Code ne lit jamais les raccourcis d’un projet.
`Ctrl+Shift+P` → *Preferences: Open Keyboard Shortcuts (JSON)*, puis coller
les entrées de `.vscode/keybindings.example.json` entre ses `[ ]`.

Débogage JTAG (raccourcis standard de VS Code) :

| Action | Touche |
| --- | --- |
| Démarrer le débogage (OpenOCD + GDB) | `F5` |
| Point d’arrêt sur la ligne | `F9` |
| Pas à pas (sans entrer / en entrant / sortir) | `F10` / `F11` / `Shift+F11` |
| Continuer | `F5` |
| Redémarrer / arrêter | `Ctrl+Shift+F5` / `Shift+F5` |

`Ctrl+Shift+P` puis *ESP-IDF* liste toutes les autres commandes de
l’extension.

## Port série (UART)

L’ESP32-S3 a deux ports série, et le journal (`ESP_LOGI`…) sort sur les deux :

- **l’USB intégré** (USB-Serial/JTAG, GPIO 19/20, `/dev/ttyACM0`) : c’est par
  là qu’on **flashe**. Il disparaît à chaque Deep-sleep (le module ne reste
  éveillé que quelques secondes à chaque réveil : appuyer sur **RST** pour
  le réveiller) et le journal s’y arrête quand le Wi-Fi s’éteint, avant
  l’écran : il manque la fin de chaque réveil ;
- **l’UART0** (GPIO 43/44, 115200 bauds, `/dev/ttyUSB0`), par un adaptateur
  USB-série : c’est là qu’on lit le **journal complet**, jusqu’à
  `refreshed in … ms` et `sleeping … s`.

### Câbler l’adaptateur USB-série (CH340, CP2102…)

| Adaptateur | ESP32-S3 |
| --- | --- |
| RX | GPIO 43 (TX de l’ESP32-S3) |
| TX | GPIO 44 (RX de l’ESP32-S3) |
| GND | GND |

- **RX et TX se croisent** : le RX de l’adaptateur va sur le TX de l’ESP32-S3.
  Câblés RX→RX / TX→TX, on ne reçoit rien du tout.
- Logique **3,3 V** : mettre le cavalier 5V/3V3 de l’adaptateur sur 3V3 :
  les GPIO 43/44 ne supportent pas 5 V.
- **Alimentation** : si la carte a son câble USB branché, ne relier **ni VCC
  ni 5V** de l’adaptateur, seulement RX, TX et GND. Pour alimenter la carte par
  l’adaptateur seul, relier son **5V** à la broche **5V** de la carte (son
  régulateur fait le 3,3 V). Jamais son **VCC** ni son 3V3 : c’est le
  petit régulateur interne du CH340/CH341 (quelques dizaines de mA), et la
  carte redémarre dès que le Wi-Fi émet (pics de 300 à 500 mA). Jamais non
  plus le 5V de l’adaptateur **et** le câble USB de la carte en même temps.
- Sans fils EN/IO0, l’adaptateur ne redémarre pas la carte tout seul : pour
  flasher par lui, voir [plus bas](#flasher-par-ladaptateur).

Pour lire le journal avec [tio](https://github.com/tio/tio) (`Ctrl+T` `Q`
pour quitter), puis appuyer sur **RST** :

```bash
tio -b 115200 /dev/serial/by-id/usb-1a86_USB2.0-Serial-if00-port0   # CH340
```

Le chemin `/dev/serial/by-id/…` reste le même quel que soit l’ordre de
branchement ; `ls /dev/serial/by-id/` donne celui de votre adaptateur.
`idf.py -p /dev/ttyUSB0 monitor` marche aussi, avec les fichier:ligne des
plantages.

### Flasher par l’adaptateur

L’USB intégré reste le plus simple (la carte se redémarre toute seule). Sans
lui, par exemple quand l’adaptateur alimente la carte :

1. **Fermer `tio`** ou le moniteur : un seul programme à la fois sur le port.
2. **Mode téléchargement** : maintenir **BOOT**, appuyer puis relâcher
   **RST**, relâcher **BOOT**. La carte attend alors d’être flashée, et ne
   s’endort pas.
3. **Flasher** :

   ```bash
   idf.py -p /dev/ttyUSB0 flash
   ```

   ou, directement avec esptool :

   ```bash
   cd build
   python -m esptool --chip esp32s3 -p /dev/ttyUSB0 -b 460800 \
     --before no_reset --after no_reset write_flash @flash_args
   ```

   (`-b 115200` en cas d’erreurs de transfert.)
4. **Appuyer sur RST** pour lancer le programme, puis rouvrir le moniteur.

*No serial data received* : la carte n’est pas en mode téléchargement
(refaire l’étape 2), le port est encore ouvert ailleurs, ou le TX de
l’adaptateur n’est pas sur la GPIO 44.

### Moniteurs

- **Dans VS Code** : `Ctrl+E` `P` (*ESP-IDF: Select Port to Use*), puis
  `Ctrl+E` `M` (*ESP-IDF: Monitor Device*). Le moniteur s’ouvre dans un
  terminal ; `Ctrl+]` pour quitter.
- **Dans le terminal du conteneur** : `idf.py monitor`, ou
  `idf.py flash monitor` pour flasher puis suivre.
- **Le moniteur d’ESP-IDF** colore le journal et, après un plantage,
  traduit les adresses du *backtrace* en fichier:ligne. `Ctrl+T` puis `Ctrl+H`
  affiche ses raccourcis (redémarrer la carte, mettre en pause…).
- **Pour un autre appareil série** (adaptateur USB-série…), un terminal
  brut : `python -m serial.tools.miniterm /dev/ttyUSB0 115200` (`Ctrl+]`
  pour quitter).

### Accès aux ports depuis le conteneur

**Linux** : rien à faire. Le conteneur voit le `/dev` de la machine, même
pour une carte branchée après son démarrage.

**Windows** : la carte doit d’abord être confiée à WSL avec
[usbipd-win](https://github.com/dorssel/usbipd-win). Dans PowerShell en
administrateur, à chaque branchement :

```powershell
usbipd list                    # repérer les BUSID : « USB JTAG/serial debug unit » (l’ESP32-S3) et le CH340 / CP210x
                               # bind + attach pour chacun des deux
usbipd bind --busid 1-4        # une seule fois par périphérique
usbipd attach --wsl --busid 1-4
```

**macOS** : Docker ne peut pas passer l’USB au conteneur. On fait suivre le
port par le réseau avec le serveur RFC2217 d’esptool, lancé **sur le Mac**
(en dehors de VS Code) :

```bash
pipx install esptool            # une seule fois (ou : brew install esptool)
ls /dev/cu.usbserial-*          # repérer le port de la carte
esp_rfc2217_server -v -p 4000 /dev/cu.usbserial-0001
```

Laisser tourner, puis dans le conteneur utiliser ce port :

```bash
idf.py -p 'rfc2217://host.docker.internal:4000?ign_set_control' flash monitor
```

Pour l’extension, mettre la même adresse dans ses paramètres
**utilisateur** (`Ctrl+,`, onglet *User*) :
`"idf.port": "rfc2217://host.docker.internal:4000?ign_set_control"`.

## Débogage

### Sans matériel en plus : core dump

Quand le firmware plante, il **enregistre un core dump** (l’état de toutes
les tâches au moment du plantage) dans la partition `coredump` de la flash,
puis redémarre. Plus tard, carte branchée en USB :

```bash
idf.py coredump-info    # tâche fautive, backtrace en fichier:ligne, registres
idf.py coredump-debug   # le même plantage ouvert dans GDB : bt, info locals, print…
```

(`Ctrl+E` `C` et `Ctrl+E` `Shift+C`, ou tâches *Core dump: …*). Pratique pour
un module qui a planté dans le couloir : on le rebranche sur un PC et on lit
ce qui s’est passé.

**Sur l’établi**, on peut préférer que la carte s’arrête au plantage et
attende GDB : `idf.py menuconfig` → *Component config → ESP System Settings →
Panic handler behaviour* → *GDBStub on panic*. `idf.py monitor` (ou
*ESP-IDF: Launch IDF Monitor for Core Dump Mode/GDB Stub Mode*) ouvre alors
GDB tout seul sur le plantage, par le même câble USB. Ne pas laisser ce
réglage sur un module installé : il resterait bloqué au lieu de redémarrer.

### Pas à pas : JTAG par l’USB intégré

Pour poser des points d’arrêt, avancer pas à pas et lire les variables
pendant que le programme tourne, l’ESP32-S3 n’a besoin d’**aucune sonde** :
son USB-Serial/JTAG intégré (GPIO 19 et 20, le port *USB* d’une DevKitC-1)
fait aussi JTAG. Aucune broche n’est partagée avec l’écran. Sous Linux et
Windows uniquement : le conteneur ne voit pas l’USB sur Mac.

1. **Sur la machine** (pas dans le conteneur), autoriser l’accès au port JTAG
   avec les règles udev d’OpenOCD :
   - NixOS : `services.udev.packages = [ pkgs.openocd ];`
   - autres Linux : le fichier est fourni dans le projet,
     `sudo cp .devcontainer/60-openocd.rules /etc/udev/rules.d/`, puis
     `sudo udevadm control --reload` et rebrancher la carte.
2. **Flasher** le programme (`Ctrl+E` `F`).
3. **Lancer le débogage** : `F5`, configuration *Debug (JTAG, USB)*
   (`.vscode/launch.json`). L’extension démarre OpenOCD avec
   `board/esp32s3-builtin.cfg` et y attache GDB.

> ⚠️ Le Deep-sleep coupe l’USB intégré : la session JTAG (et le port
> `/dev/ttyACM0`) disparaît à chaque mise en veille. Pour déboguer, poser un
> point d’arrêt avant `esp_deep_sleep_start()` dans `main/app.c`, ou suivre
> le journal par le port *UART*.

Sans l’extension : `idf.py openocd` dans un terminal du conteneur, puis
`idf.py gdb` dans un autre.

## Au quotidien

| | |
| --- | --- |
| Compiler, flasher, suivre le journal | `Ctrl+E` `D`, ou `idf.py build flash monitor` |
| Réglages | `Ctrl+E` `G`, ou `idf.py menuconfig` → *Dispositif d’Informations Horaire*, *E-paper display* |
| Plusieurs cartes branchées | `Ctrl+E` `P`, ou ajouter `-p /dev/ttyUSB0` |
| Lire le dernier plantage | `Ctrl+E` `C`, ou `idf.py coredump-info` |
| Après une modification de `.devcontainer/` | `Ctrl+Shift+P` → *Dev Containers: Rebuild Container* |
| Mettre à jour ESP-IDF | changer l’image dans `.devcontainer/Dockerfile` (tag et empreinte), *Rebuild Container*, puis `idf.py fullclean build`, tester sur la carte et committer |

Après chaque changement de version d’ESP-IDF, lancer `idf.py fullclean` :
sinon CMake garde l’ancien chemin d’ESP-IDF en cache et la compilation
échoue (*does not match the source … used to generate cache*).

Sur le module :

| Bouton de configuration, module endormi | |
| --- | --- |
| Appui court | rafraîchir maintenant |
| Maintenu 2 s | choisir la salle |

## Travailler en équipe : issues, branches, pull requests

On ne pousse jamais directement sur `main`. Chaque changement suit le même
chemin : **issue → branche → pull request → relecture → merge**. Ainsi,
chaque modification est rattachée à la tâche qui l’explique, et `main`
compile toujours.

### 1. Une issue par tâche

Bug, fonctionnalité, documentation : on crée d’abord une issue
(*Issues → New issue*). Un titre court, et dans la
description ce qu’il faut faire et comment vérifier que c’est fait. On
s’assigne l’issue avant de commencer, pour éviter de travailler à deux sur la
même chose.

### 2. Créer la branche depuis l’issue

Créer la branche **depuis l’issue** la relie automatiquement : elle apparaît
dans la section *Development* de l’issue, et la pull request y sera liée
aussi.

Sur GitHub : page de l’issue → colonne de droite *Development* →
*Create a branch*. Garder le nom proposé, de la forme `<numéro>-<titre>`
(par exemple `12-afficher-salle-libre`) et la base `main`. Puis, dans le
terminal du conteneur :

```bash
git fetch origin
git switch 12-afficher-salle-libre
```

`git push` et `git pull` fonctionnent dans le conteneur sans rien
configurer : Dev Containers lui transmet les identifiants Git de la machine.

Une branche = une issue. Pour une autre tâche, on crée une autre issue et une
autre branche, toujours à partir de `main` à jour.

### 3. Travailler et committer

```bash
git status                     # vérifier ce qui va partir
git add main/ui.c
git commit -m "Afficher « salle libre » entre deux cours"
```

Des commits petits et un message qui dit *ce que* fait le changement. On
compile (`idf.py build`) avant de committer. `sdkconfig`,
`build/` et les dumps de flash sont ignorés par git : ils ne doivent jamais
être ajoutés à la main (les dumps contiennent un mot de passe Wi-Fi).

### 4. Rester à jour avec `main`

Si `main` a avancé pendant qu’on travaillait :

```bash
git fetch origin
git rebase origin/main         # rejoue nos commits par-dessus main
# en cas de conflit : corriger les fichiers, git add, git rebase --continue
git push --force-with-lease    # nécessaire après un rebase de branche déjà poussée
```

`--force-with-lease` (et jamais `--force`) refuse d’écraser des commits
qu’un coéquipier aurait poussés entre-temps sur la branche. Si on préfère
éviter le rebase : `git merge origin/main`, puis un `git push` normal.

### 5. Ouvrir la pull request

```bash
git push -u origin HEAD
```

puis, sur GitHub, le bouton *Compare & pull request* qui apparaît en haut du
dépôt après le push (ou *Pull requests → New pull request*, base `main`).
Dans la description :

- **`Closes #12`** : l’issue se fermera automatiquement au merge (`Fixes` et
  `Resolves` marchent aussi).
- ce qui a changé et **comment l’avoir testé** (sur la carte ou non).
- une photo de l’écran si l’affichage change.

On peut ouvrir la PR tôt en brouillon (flèche à côté de *Create pull
request* → *Create draft pull request*) pour montrer l’avancement, puis la
passer en *Ready for review*.

### 6. Relecture

Au moins un coéquipier relit la PR (*Files changed*), commente et approuve.
Pour corriger, on continue de committer et de pousser sur **la même
branche** : la PR se met à jour toute seule. On ne merge pas sa propre PR
sans relecture.

### 7. Merge et nettoyage

Une fois la PR approuvée : *Squash and merge* (un seul commit propre sur
`main`), puis *Delete branch*. En local :

```bash
git switch main
git pull
git branch -d 12-afficher-salle-libre
```

Pour empêcher techniquement les pushs directs sur `main` : *Settings →
Branches → Add branch ruleset*, cibler `main`, cocher *Require a pull request
before merging*.

## Organisation du code

| Chemin | |
| --- | --- |
| `main/app.c` | Machine à états : écrans, menu, rythme des rafraîchissements. Une seule tâche gère l’écran. |
| `main/planning.c` | Requête HTTP, lecture du JSON, choix du cours en cours / suivant |
| `main/schedule.c` | Quand se réveiller : téléchargements, débuts et fins de cours, nouveaux essais |
| `main/rooms.c` | Noms des salles et leurs identifiants dans l’API |
| `main/ui.c` | Mise en page des écrans |
| `main/setup.c`, `captive_dns.c` | Choix de la salle : point d’accès Wi-Fi, page web et son ouverture automatique |
| `main/button.c` | Bouton de configuration, réveil du Deep-sleep |
| `main/wifi.c`, `rfid.c`, `buttons.c`, `settings.c`, `timekeeping.c` | Un périphérique ou un service chacun |
| `components/epaper/` | Pilote de l’écran GDEW042T2 (porté de CalEPD) et petite couche de dessin avec une police 5×7 |
| `.devcontainer/` | Environnement de développement : image ESP-IDF figée, utilisateur, accès USB, extensions VS Code ; règles udev d’OpenOCD pour la machine |

Le pilote du RC522 est
[abobija/rc522](https://components.espressif.com/components/abobija/rc522),
téléchargé par le gestionnaire de composants d’ESP-IDF
(`main/idf_component.yml`, versions figées dans `dependencies.lock`).

## L’API de planning

`GET http://reverse-proxy.eseo.fr/API-SP/API/planning/salles/<id>`

Le serveur choisit **XML ou JSON selon l’en-tête `Accept`** : un navigateur
reçoit du XML (`<EventList>`), le firmware envoie
`Accept: application/json`. Les deux contiennent les mêmes champs :

```json
{"Salle": "D002 - JEANNETEAU (350)", "Code": "OK", "Erreur": "",
 "Date": "2026-12-02T08:08:18.123+01:00", "UnixTimeStamp": 1796204898,
 "LesCours": [{"Debut": "2026-12-02T08:00:00", "Fin": "2026-12-02T09:00:00",
               "Libelle": "Web - Cours magistral Groupe 2",
               "Professeurs": "BELLIARD Claire", "Groupes": "E3e-Angers B",
               "CodeType": "COU"}]}
```

Le module règle son horloge sur `Date` : pas besoin de NTP. `UnixTimeStamp`
est faux : c’est l’heure locale comptée comme si c’était l’UTC (1 h d’avance
en hiver, 2 h en été).

## Projet d’origine : AgenDynamics

Le dispositif reprend le travail de l’équipe précédente, dont le dépôt est
**[Ben11rabe/AgenDynamics](https://github.com/Ben11rabe/AgenDynamics)**. On
y trouve :

- **leur firmware** : PlatformIO, ESP-IDF 5.4 et C++, avec les bibliothèques
  CalEPD et Adafruit-GFX pour l’écran ;
- **le matériel** : schémas et PCB (captures dans le dépôt), photos du
  montage, tableaux de câblage ;
- **leurs notes sur l’écran 6"** (dalle ED060SC4 de Kindle 2, interface
  parallèle), prévu pour la suite mais jamais testé faute de PCB ;
- leur README, qui décrit les objectifs : lisibilité, coût inférieur à 30 €
  par module, accès maintenance par badge NFC.

Ce qui en a été gardé : le **matériel et le câblage** (mêmes broches), l’**API
de planning**, la **liste des salles** avec leurs identifiants, et le
**parcours du menu** (badge → bâtiment → étage → salle). Le firmware, lui, a
été réécrit (voir la section suivante).

Le firmware qui tournait sur les modules livrés (version `23bc8d3-dirty`,
compilée le 15 janvier 2026) contenait des modifications jamais committées :
il ne correspond pas exactement au code d’AgenDynamics. Il a été analysé à
partir d’un dump de la flash avant d’avoir accès au dépôt. Les dumps
(`dump*.bin`) ne sont pas versionnés, car ils contiennent un mot de passe
Wi-Fi.

Ce dépôt-ci s’appelait `TechieOllie/WhatHereWhen` : les anciennes URL
redirigent vers `TechieOllie/Dispositif-d-Informations-Horaire`. Le sigle
DIH ne sert plus que de préfixe court dans le code (réglages
`CONFIG_DIH_*`, firmware `build/dih.bin`).

## Différences avec l’ancien firmware

- **Langage** : C, sans bibliothèque C++. CalEPD et Adafruit-GFX sont
  remplacés par `components/epaper`.
- **La salle choisie est enregistrée** en NVS ; avant, elle était perdue à
  chaque redémarrage.
- **Les badges admin sont vérifiés** ; avant, n’importe quel badge ouvrait
  le menu.
- **Le cours en cours est choisi d’après l’heure** ; avant, la première
  entrée de l’API était toujours affichée comme cours actuel.
- **La liste des salles est filtrée** par bâtiment et étage ; avant, elle
  faisait défiler les 85 salles.
- **Téléchargement toutes les heures** ; avant, toutes les 5 h
  (`pdMS_TO_TICKS(18000000)` à 100 Hz, alors que le commentaire disait 30 s).
- **Des champs manquants dans le JSON** ne font plus planter le module.
- **Le Wi-Fi se reconnecte** tout seul après une coupure.
- **Table des partitions** à l’adresse standard 0x8000 (elle était à
  0x10000). Flasher avec `idf.py flash`, qui écrit le bootloader
  correspondant.

## Remarques

- **Le Wi-Fi** est le réseau ouvert `IoT` de l’ESEO (sans mot de passe), sauf
  si un réseau de test est renseigné dans menuconfig.
- **Le pilote d’écran** a été porté en C sans avoir été testé sur la carte :
  si l’écran reste blanc, chercher `epaper: ... still busy` dans le journal.
