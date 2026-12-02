# Dispositif d’Informations Horaire

Le **Dispositif d’Informations Horaire** (DIH) est un module destiné à
afficher l’emploi du temps de la salle de l’ESEO devant laquelle il est
placé. Le projet s’appelait auparavant *WhatHereWhen*.

Firmware en C pour un ESP32-WROOM-32D avec un écran e-paper 4,2", un lecteur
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
  rafraîchis toutes les 5 min. L’écran n’est redessiné que si ce qu’il
  affiche change.
- La salle se choisit sur le module : on passe un **badge administrateur**,
  puis on choisit bâtiment → étage → salle avec les boutons. Le choix est
  enregistré en flash et survit aux coupures de courant.
- Si le réseau tombe, le dernier planning reste affiché avec la mention
  *Hors ligne*.

## Matériel

| Composant | Signal | GPIO |
| --- | --- | --- |
| Écran e-paper GDEW042T2 (SPI2/HSPI) | MOSI / CLK / CS | 13 / 14 / 15 |
| | DC / RST / BUSY | 32 / 27 / 33 |
| RC522 (SPI3/VSPI) | MISO / MOSI / SCK / SDA | 19 / 23 / 18 / 5 |
| | RST | non utilisé (reset logiciel) ; à régler dans menuconfig s’il est câblé |
| Boutons (vers GND, pull-ups internes) | Haut / Bas / Valider / Retour | 26 / 25 / 17 / 16 |

Toutes les broches se changent dans `idf.py menuconfig`.

## Installer l’environnement

Tous les outils (ESP-IDF, compilateurs, `idf.py`, esptool, GDB, OpenOCD,
clangd, `gh`…)
viennent du *dev shell* défini dans `flake.nix`. Leurs versions sont figées
par `flake.lock` : tout le monde compile avec exactement les mêmes outils, et
rien n’est installé dans le système ni dans `~/.espressif`. Il suffit
d’installer Nix et direnv une fois.

Systèmes pris en charge : Linux (x86_64 et ARM), macOS sur Apple Silicon,
et Windows via WSL2. Les Mac Intel ne sont plus pris en charge par nixpkgs.

### 1. Installer Nix et activer les flakes

**Linux, macOS, WSL2** : installeur officiel, en mode multi-utilisateur.

```bash
sh <(curl --proto '=https' --tlsv1.2 -L https://nixos.org/nix/install) --daemon
```

Ouvrir un nouveau terminal, puis activer les flakes (encore marqués
« expérimentaux », mais utilisés partout) :

```bash
mkdir -p ~/.config/nix
echo "experimental-features = nix-command flakes" >> ~/.config/nix/nix.conf
```

**NixOS** : dans `configuration.nix`, puis `sudo nixos-rebuild switch` :

```nix
nix.settings.experimental-features = [ "nix-command" "flakes" ];
```

**Windows** : installer WSL2 (`wsl --install` dans PowerShell en
administrateur, Ubuntu par défaut), puis suivre les étapes Linux *dans* WSL.
Pour que WSL voie la carte en USB, installer
[usbipd-win](https://github.com/dorssel/usbipd-win), puis à chaque
branchement, dans PowerShell en administrateur :

```powershell
usbipd list                    # repérer le BUSID du CP210x / CH340
usbipd bind --busid 1-4        # une seule fois par périphérique
usbipd attach --wsl --busid 1-4
```

Vérifier : `nix flake --help` doit afficher l’aide sans erreur.

### 2. Installer direnv

direnv charge automatiquement le dev shell quand on entre dans le dossier
(dans le terminal et dans VS Code). nix-direnv le garde en cache, donc
l’entrée dans le dossier est instantanée après la première fois.

**Linux, macOS, WSL2** :

```bash
nix profile install nixpkgs#direnv nixpkgs#nix-direnv
mkdir -p ~/.config/direnv
echo 'source $HOME/.nix-profile/share/nix-direnv/direnvrc' >> ~/.config/direnv/direnvrc
```

puis ajouter le hook à la fin de `~/.bashrc` ou `~/.zshrc` (selon le shell),
et ouvrir un nouveau terminal :

```bash
eval "$(direnv hook bash)"   # ou : eval "$(direnv hook zsh)"
```

**NixOS** : `programs.direnv.enable = true;` dans `configuration.nix`
(nix-direnv est inclus).

### 3. Accès au port série

- **Linux / WSL2** : être dans le groupe `dialout`, puis se déconnecter et se
  reconnecter : `sudo usermod -aG dialout $USER`.
- **NixOS** : `users.users.<votre-nom>.extraGroups = [ "dialout" ];`.
- **macOS** : rien à faire ; le port s’appelle `/dev/cu.usbserial-…`.

### 4. Cloner le projet et entrer dans l’environnement

```bash
git clone https://github.com/TechieOllie/Dispositif-d-Informations-Horaire.git
cd Dispositif-d-Informations-Horaire
direnv allow
```

La première fois, Nix télécharge ESP-IDF et les chaînes de compilation
(environ 2 Go) : quelques minutes, avec le message *direnv is taking a while*.
C’est normal. Ensuite, entrer dans le dossier charge l’environnement
instantanément. Sans direnv, `nix develop` ouvre le même environnement.

Vérifier : `idf.py --version` affiche `ESP-IDF v5.5.2`.

### 5. Configurer le module

```bash
cp sdkconfig.defaults.local.example sdkconfig.defaults.local
```

Y renseigner le réseau Wi-Fi et les UID des badges administrateur. Ce fichier
est ignoré par git : les mots de passe ne finissent pas dans le dépôt.

Les fichiers `sdkconfig.defaults*` ne sont lus qu’à la création de
`sdkconfig` : après les avoir modifiés, lancer `idf.py fullclean` (ou
supprimer `sdkconfig`).

### 6. Compiler et flasher

```bash
idf.py build flash monitor
```

On quitte le moniteur avec `Ctrl+]`. Pour les badges : passer un badge, le
journal affiche `rfid: card 06 35 23 D4 ...` ; ajouter cet UID à
`CONFIG_DIH_ADMIN_UIDS`. Tant que la liste est vide, **n’importe quel**
badge ouvre le menu (un avertissement s’affiche au démarrage).

## VS Code

1. **Installer VS Code** : sur NixOS, `pkgs.vscode` ; ailleurs, depuis
   [code.visualstudio.com](https://code.visualstudio.com). Sous Windows,
   installer l’extension *WSL* et ouvrir le dossier depuis WSL (`code .` dans
   le terminal WSL).
2. **Ouvrir le dossier** (`code .`) et accepter les **extensions
   recommandées** (`.vscode/extensions.json`) :
   - **direnv** (`mkhl.direnv`) : charge `.envrc` dans VS Code. Accepter quand
     il demande d’autoriser `.envrc`. Il redémarre ensuite les autres
     extensions (`direnv.restart.automatic`), pour qu’elles voient ESP-IDF,
     les compilateurs, GDB et OpenOCD du flake.
   - **ESP-IDF** (`espressif.esp-idf-extension`) : compiler, flasher, moniteur
     série, menuconfig, débogage JTAG et core dumps, depuis la barre d’état en
     bas ou `Ctrl+Shift+P` → *ESP-IDF: …*. Elle utilise l’ESP-IDF du dev
     shell, trouvé grâce à direnv. **Ne jamais lancer son installateur** (*Open ESP-IDF Installation Manager*, EIM) : il
     installerait un deuxième ESP-IDF dans `~/.espressif`.
   - **clangd** (`llvm-vs-code-extensions.vscode-clangd`) : autocomplétion,
     navigation et erreurs en direct. Si l’extension propose de
     **télécharger clangd, refuser** : celui du dev shell est utilisé (le
     binaire téléchargé ne fonctionne pas sous NixOS).
3. **Compiler une fois** (*ESP-IDF: Build Your Project* ou `Ctrl+Shift+B`) : clangd lit
   `build/compile_commands.json`, qui n’existe qu’après une compilation. Si
   des erreurs `unknown target` ou d’en-têtes introuvables restent affichées,
   `Ctrl+Shift+P` → *clangd: Restart language server*.

À **ne pas** installer :

- **C/C++ de Microsoft** (`ms-vscode.cpptools`) : son IntelliSense entre en
  conflit avec clangd (il est désactivé dans `.vscode/settings.json` si
  l’extension est déjà là). Le débogueur de l’extension ESP-IDF n’en a pas
  besoin.
- **Serial Monitor** : ses modules natifs ne se chargent pas avec le VS Code
  de nixpkgs. Le moniteur de l’extension ESP-IDF le remplace.

Si l’extension ESP-IDF affiche *No ESP-IDF Setups found* : vérifier que la
barre d’état de direnv indique l’environnement chargé, puis `Ctrl+Shift+P` →
*Developer: Restart Extension Host*. L’extension enregistre elle-même le
chemin d’ESP-IDF dans `idf.currentSetup` (`.vscode/settings.json`) ; ce
chemin change quand on met le flake à jour, ce n’est pas un problème.

Les mêmes actions existent aussi en tâches (*Terminal → Run Task*), utiles
sans l’extension ESP-IDF :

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

La carte est reliée au PC par son USB, qui est aussi le port série (UART0 à
115200 bauds) : c’est par là qu’on flashe et qu’on lit le journal
(`ESP_LOGI`…).

- **Dans VS Code** : `Ctrl+Shift+P` → *ESP-IDF: Select Port to Use*, puis
  *ESP-IDF: Monitor Device* (les deux ont aussi un bouton dans la barre
  d’état). Le moniteur s’ouvre dans un terminal ; `Ctrl+]` pour quitter.
- **En ligne de commande** : `idf.py monitor`, ou `idf.py flash monitor`
  pour flasher puis suivre.
- **Le moniteur d’ESP-IDF** colore le journal et, après un plantage,
  traduit les adresses du *backtrace* en fichier:ligne. `Ctrl+T` puis `Ctrl+H`
  affiche ses raccourcis (redémarrer la carte, mettre en pause…).
- **`tio`** (aussi dans le dev shell) est un terminal série brut, pratique
  pour une autre carte ou un adaptateur USB-série :
  `tio -b 115200 /dev/ttyUSB0` (`Ctrl+T` puis `Q` pour quitter).

Noms des ports : `/dev/ttyUSB0` (puce CP210x ou CH340) ou `/dev/ttyACM0` sous
Linux, `/dev/cu.usbserial-…` sous macOS. Si la liste de ports de l’extension
reste vide (son module natif `serialport` peut ne pas se charger avec le
VS Code de nixpkgs), indiquer le port dans ses **paramètres utilisateur** :
`"idf.port": "/dev/ttyUSB0"`. Les commandes `idf.py`, elles, trouvent le port
toutes seules.

## Débogage

### Sans matériel en plus : core dump

Quand le firmware plante, il **enregistre un core dump** (l’état de toutes
les tâches au moment du plantage) dans la partition `coredump` de la flash,
puis redémarre. Plus tard, carte branchée en USB :

```bash
idf.py coredump-info    # tâche fautive, backtrace en fichier:ligne, registres
idf.py coredump-debug   # le même plantage ouvert dans GDB : bt, info locals, print…
```

(tâches *Core dump: …* dans VS Code). Pratique pour un module qui a planté
dans le couloir : on le rebranche sur un PC et on lit ce qui s’est passé.

**Sur l’établi**, on peut préférer que la carte s’arrête au plantage et
attende GDB : `idf.py menuconfig` → *Component config → ESP System Settings →
Panic handler behaviour* → *GDBStub on panic*. `idf.py monitor` (ou
*ESP-IDF: Launch IDF Monitor for Core Dump Mode/GDB Stub Mode*) ouvre alors
GDB tout seul sur le plantage, par le même câble USB. Ne pas laisser ce
réglage sur un module installé : il resterait bloqué au lieu de redémarrer.

### Pas à pas : JTAG avec une ESP-Prog

Pour poser des points d’arrêt, avancer pas à pas et lire les variables
pendant que le programme tourne, il faut une sonde JTAG externe :
l’ESP32 classique n’en a pas d’intégrée. La plus simple est l’**ESP-Prog**
d’Espressif.

> ⚠️ **Conflit de broches** : le JTAG de l’ESP32 utilise toujours les
> **GPIO 12, 13, 14 et 15**, et l’écran e-paper utilise déjà les **GPIO 13,
> 14 et 15**. Le débogage JTAG ne marche donc **qu’écran débranché**, ou sur
> une future version du PCB qui déplace l’écran sur d’autres broches. À
> savoir avant d’acheter une ESP-Prog.

Câblage (connecteur JTAG de l’ESP-Prog → ESP32) : TMS → GPIO14, TCK → GPIO13,
TDO → GPIO15, TDI → GPIO12, GND → GND.

1. **Linux** : autoriser l’accès à la sonde (règles udev d’OpenOCD).
   - NixOS : `services.udev.packages = [ pkgs.openocd ];`
   - autres distributions, depuis le dev shell :
     `sudo cp "$OPENOCD_SCRIPTS/../contrib/60-openocd.rules" /etc/udev/rules.d/`
     puis `sudo udevadm control --reload` et rebrancher la sonde.
2. **Flasher** le programme (*ESP-IDF: Flash Your Project* ou `idf.py flash`).
3. **Lancer le débogage** : `F5`, configuration *Debug (JTAG, ESP-Prog)*
   (`.vscode/launch.json`). L’extension démarre OpenOCD avec
   `board/esp32-wrover-kit-3.3v.cfg` (interface FT2232 de l’ESP-Prog + cible
   ESP32) et y attache GDB.

Sans VS Code : `idf.py openocd` dans un terminal, puis `idf.py gdb` dans un
autre.

## Au quotidien

| | |
| --- | --- |
| Compiler | `idf.py build` |
| Flasher et suivre le journal | `idf.py flash monitor` |
| Réglages | `idf.py menuconfig` → *Dispositif d’Informations Horaire*, *E-paper display* |
| Plusieurs cartes branchées | ajouter `-p /dev/ttyUSB0` |
| Lire le dernier plantage | `idf.py coredump-info` |
| Mettre à jour ESP-IDF | `nix flake update`, puis `idf.py fullclean build`, tester sur la carte et committer `flake.lock` |

Après chaque changement de version d’ESP-IDF (mise à jour du flake), lancer
`idf.py fullclean` : sinon CMake garde l’ancien chemin d’ESP-IDF en cache et
la compilation échoue (*does not match the source … used to generate
cache*).

Sur le module :

| Écran | Haut / Bas | Valider | Retour |
| --- | --- | --- | --- |
| Planning | – | rafraîchir maintenant | – |
| Menu (après un badge admin) | se déplacer | niveau suivant / choisir la salle | niveau précédent, puis quitter |

Le menu se ferme aussi tout seul après 2 minutes sans action.

## Travailler en équipe : issues, branches, pull requests

On ne pousse jamais directement sur `main`. Chaque changement suit le même
chemin : **issue → branche → pull request → relecture → merge**. Ainsi,
chaque modification est rattachée à la tâche qui l’explique, et `main`
compile toujours.

### 1. Une issue par tâche

Bug, fonctionnalité, documentation : on crée d’abord une issue
(*Issues → New issue*, ou `gh issue create`). Un titre court, et dans la
description ce qu’il faut faire et comment vérifier que c’est fait. On
s’assigne l’issue avant de commencer, pour éviter de travailler à deux sur la
même chose.

### 2. Créer la branche depuis l’issue

Créer la branche **depuis l’issue** la relie automatiquement : elle apparaît
dans la section *Development* de l’issue, et la pull request y sera liée
aussi.

- **Sur GitHub** : page de l’issue → colonne de droite *Development* →
  *Create a branch*. Garder le nom proposé, de la forme `<numéro>-<titre>`
  (par exemple `12-afficher-salle-libre`) et la base `main`. Puis, en local :

  ```bash
  git fetch origin
  git switch 12-afficher-salle-libre
  ```

- **En ligne de commande** (même résultat) :

  ```bash
  gh issue develop 12 --checkout
  ```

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
`sdkconfig.defaults.local`, `build/` et les dumps de flash sont ignorés par
git : ils ne doivent jamais être ajoutés à la main (ils peuvent contenir des
mots de passe Wi-Fi).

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
gh pr create --base main --fill
```

ou, sur GitHub, le bouton *Compare & pull request* qui apparaît après le
push. Dans la description :

- **`Closes #12`** : l’issue se fermera automatiquement au merge (`Fixes` et
  `Resolves` marchent aussi).
- ce qui a changé et **comment l’avoir testé** (sur la carte ou non).
- une photo de l’écran si l’affichage change.

On peut ouvrir la PR tôt en brouillon (`gh pr create --draft`) pour montrer
l’avancement, puis la passer en *Ready for review*.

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
| `main/rooms.c` | Noms des salles et leurs identifiants dans l’API |
| `main/ui.c` | Mise en page des écrans |
| `main/wifi.c`, `rfid.c`, `buttons.c`, `settings.c`, `timekeeping.c` | Un périphérique ou un service chacun |
| `components/epaper/` | Pilote de l’écran GDEW042T2 (porté de CalEPD) et petite couche de dessin avec une police 5×7 |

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
 "UnixTimeStamp": 1796204898,
 "LesCours": [{"Debut": "2026-12-02T08:00:00", "Fin": "2026-12-02T09:00:00",
               "Libelle": "Web - Cours magistral Groupe 2",
               "Professeurs": "BELLIARD Claire", "Groupes": "E3e-Angers B",
               "CodeType": "COU"}]}
```

Le module règle son horloge sur `UnixTimeStamp` : pas besoin de NTP.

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
- **Rafraîchissement toutes les 5 min** ; avant, toutes les 5 h
  (`pdMS_TO_TICKS(18000000)` à 100 Hz, alors que le commentaire disait 30 s).
- **Des champs manquants dans le JSON** ne font plus planter le module.
- **Le Wi-Fi se reconnecte** tout seul après une coupure.
- **Table des partitions** à l’adresse standard 0x8000 (elle était à
  0x10000). Flasher avec `idf.py flash`, qui écrit le bootloader
  correspondant.

## Remarques

- **Le Wi-Fi de l’ESEO** est peut-être en WPA2-Entreprise. Ce firmware ne
  gère que le WPA2-Personnel (SSID + mot de passe), comme l’ancien.
- **Le pilote d’écran** a été porté en C sans avoir été testé sur la carte :
  si l’écran reste blanc, chercher `epaper: ... still busy` dans le journal.
