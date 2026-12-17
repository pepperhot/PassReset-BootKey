# Guide — Modifier l'interface (GUI) et recompiler

Tout le visuel de la clé bootable est dans **UN seul fichier** :
`C:\Users\Lucas\PassReset-BootKey\native\passreset_gui.cpp`

Ce guide explique : (1) les prérequis, (2) où se trouve chaque élément visuel,
(3) comment le modifier (avec extraits à copier), (4) comment recompiler,
(5) comment tester vite, (6) comment refaire l'ISO et la redéployer sur Ventoy,
(7) le dépannage.

---

## 1. Prérequis (déjà installés sur ta machine)

- **Compilateur** : g++ de MSYS2 (`C:\msys64\ucrt64\bin\g++.exe`, déjà dans le PATH).
- **Pour refaire l'ISO** : Windows ADK + WinPE add-on (déjà installés).
- **Éditeur** : n'importe lequel (VS Code, Bloc-notes…). Le fichier est en UTF-8.

> 💡 Pour juste changer le look, tu n'as besoin **que de g++** : tu recompiles le
> `.exe` et tu le testes en double-cliquant. Tu ne refais l'ISO qu'à la fin.

---

## 2. Cycle de travail (vue d'ensemble)

```
éditer passreset_gui.cpp  →  recompiler (g++)  →  double-cliquer passreset_gui.exe (test rapide)
      ↑_________________________ répéter jusqu'à ce que le look te plaise _________________________|
                                            ↓
                    refaire l'ISO (ADK, admin)  →  copier sur la clé Ventoy (D:)
```

---

## 3. Où se trouve chaque élément (carte du fichier)

### 3.1 Les couleurs du thème — LE plus important
Une seule ligne, vers le début :
```cpp
static const COLORREF BG=RGB(2,10,4), PANEL=RGB(0,8,2), GREEN=RGB(0,255,65), DIM=RGB(0,160,70), REDC=RGB(255,70,50);
```
- `BG`    = fond général de la fenêtre
- `PANEL` = fond des zones (liste, journal)
- `GREEN` = **couleur d'accent principale** (textes, bordures de boutons) — garde le nom mais mets la couleur que tu veux
- `DIM`   = variante atténuée (peu utilisée, réservée)
- `REDC`  = couleur « danger » (boutons destructifs : MDP à blanc, Shutdown)

`RGB(r,v,b)` : 3 valeurs de 0 à 255 (Rouge, Vert, Bleu).

**Palettes prêtes** (remplace toute la ligne par UNE de celles-ci) :
```cpp
// Vert matrix (actuel)
static const COLORREF BG=RGB(2,10,4), PANEL=RGB(0,8,2), GREEN=RGB(0,255,65), DIM=RGB(0,160,70), REDC=RGB(255,70,50);
// Ambre rétro (CRT)
static const COLORREF BG=RGB(10,6,0), PANEL=RGB(14,9,0), GREEN=RGB(255,176,0), DIM=RGB(180,120,0), REDC=RGB(255,80,40);
// Rouge alerte
static const COLORREF BG=RGB(12,0,0), PANEL=RGB(16,2,2), GREEN=RGB(255,45,45), DIM=RGB(170,30,30), REDC=RGB(255,210,0);
// Cyberpunk (cyan/magenta)
static const COLORREF BG=RGB(8,2,16), PANEL=RGB(12,4,22), GREEN=RGB(0,230,255), DIM=RGB(120,90,200), REDC=RGB(255,60,170);
// Bleu glace
static const COLORREF BG=RGB(2,8,16), PANEL=RGB(4,12,22), GREEN=RGB(80,200,255), DIM=RGB(60,140,190), REDC=RGB(255,90,90);
```

### 3.2 La police et les tailles
Dans `WinMain` (bas du fichier) :
```cpp
hMono=CreateFontW(-15,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,FIXED_PITCH,L"Consolas");
hBig =CreateFontW(-22,0,0,0,FW_BOLD,  0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,FIXED_PITCH,L"Consolas");
```
- `-15` / `-22` = **hauteur en pixels** (plus le nombre est grand en valeur absolue, plus c'est gros).
- `FW_NORMAL` / `FW_BOLD` = graisse.
- `L"Consolas"` = nom de la police. Essaie `L"Cascadia Mono"`, `L"Lucida Console"`, `L"Courier New"`.
- `hMono` = police de tout le texte ; `hBig` = le gros titre.

### 3.3 Le crâne ASCII
Bloc `static const wchar_t* SKULL=` (juste avant `accentFor`) :
```cpp
static const wchar_t* SKULL=
L"        ______\r\n"
L"     .-'      '-.\r\n"
...
```
Règles : chaque ligne finit par `\r\n`, et un backslash `\` dans ton dessin doit être
**doublé** `\\`. Tu peux coller n'importe quel ASCII art. Si tu l'agrandis, augmente la
hauteur de son cadre (voir 3.5, la 1ʳᵉ ligne de `WM_CREATE`).

### 3.4 Le titre et le bandeau
Dans `case WM_CREATE:`, en haut :
```cpp
mk(L"STATIC",L"root@bootkey:~#  PASSWORD RESET BOOTKEY", SS_LEFT,250,16,700,26,hwnd,0,hBig);
mk(L"STATIC",L"[ ACCES SYSTEME // OUTIL DE MAINTENANCE // USAGE AUTORISE UNIQUEMENT ]", SS_LEFT,252,46,760,20,hwnd,0,hMono);
```
Change simplement le texte entre `L"..."`.

### 3.5 Position/taille de CHAQUE élément
La fonction d'aide `mk(...)` crée un contrôle. Ses arguments :
```
mk( classe, texte, style, X, Y, LARGEUR, HAUTEUR, parent, id, police )
```
`X,Y` = coin haut-gauche en pixels (0,0 = haut-gauche de la fenêtre). Voici la carte
actuelle (modifie les 4 nombres X,Y,LARGEUR,HAUTEUR pour déplacer/redimensionner) :

| Élément | Ligne (repère) | X, Y, L, H |
|---|---|---|
| Crâne | `mk(L"STATIC",SKULL,...` | 14, 8, 230, 150 |
| Titre | `"...PASSWORD RESET BOOTKEY"` | 250, 16, 700, 26 |
| Bandeau | `"[ ACCES SYSTEME...]"` | 252, 46, 760, 20 |
| Label « CIBLE » | `"[1] CIBLE WINDOWS"` | 14, 168, 300, 18 |
| Combo cibles | `hWins=mk(L"COMBOBOX"...` | 14, 188, 430, 240 |
| Bouton SCAN | `"[ SCAN ]"` | 452, 186, 120, 26 |
| Label « COMPTES » | `"[2] COMPTES..."` | 14, 222, 420, 18 |
| **Liste des comptes** | `hUsers=mk(L"LISTBOX"...` | 14, 242, 560, 230 |
| Boutons action | BLANK / UNLOCK / ALL | 14/200/386, 500 |
| Boutons modules | KEY / SYSINFO / ADMIN | 14/200/386, 560 |
| **Journal** | `hLog=mk(L"EDIT"...` | 620, 188, 390, 402 |
| Barre d'état | `hStatus=mk(...)` | 14, 600, 560, 18 |
| CMD / REBOOT / OFF | bas droite | 620/740/870, 598 |

> Pour **agrandir la liste des comptes** : augmente sa HAUTEUR (230 → 300) et
> descends les labels/boutons en dessous (ajoute la même valeur à leur Y).

### 3.6 Le style des boutons (couleur + forme)
- **Quelle couleur pour quel bouton** : fonction `accentFor` :
  ```cpp
  static COLORREF accentFor(int id){ if(id==ID_BLANK||id==ID_OFF) return REDC; return GREEN; }
  ```
  → ici seuls MDP-à-blanc et Shutdown sont rouges. Ajoute des `id==ID_XXX` pour colorer d'autres boutons différemment.
- **Forme/dessin** : bloc `case WM_DRAWITEM:`. Pour des coins **arrondis**, remplace
  `Rectangle(dc,...)` par `RoundRect(dc,rc.left,rc.top,rc.right,rc.bottom,10,10)`.
  Pour une bordure plus épaisse : `CreatePen(PS_SOLID,1,acc)` → mets `2` au lieu de `1`.

### 3.7 Couleur du texte dans la liste / le journal
Blocs `WM_CTLCOLORLISTBOX` / `WM_CTLCOLOREDIT` (texte = `GREEN`, fond = `PANEL`) et
`WM_CTLCOLORSTATIC` (labels). Change `GREEN`/`PANEL` là si tu veux dissocier ces couleurs
du reste.

### 3.8 Taille de la fenêtre
Dans `WinMain` :
```cpp
CreateWindowExW(...,1040,680,0,0,hi,0);
ShowWindow(w,SW_SHOWMAXIMIZED);
```
`1040,680` = taille par défaut ; `SW_SHOWMAXIMIZED` = plein écran au lancement
(remplace par `SW_SHOW` pour une fenêtre non maximisée).

---

## 4. Recompiler le .exe

Ouvre **PowerShell** (ou le terminal) et lance :
```powershell
cd C:\Users\Lucas\PassReset-BootKey\native
g++ -O2 -static -static-libgcc -static-libstdc++ -mwindows passreset_gui.cpp -o passreset_gui.exe -lgdi32 -luser32
```
- Pas de message d'erreur = c'est bon (un warning `ID_CMD` est **normal**, ignore-le).
- Ça régénère `passreset_gui.exe` dans le dossier `native`.

---

## 5. Tester vite (sans refaire l'ISO)

**Double-clique `passreset_gui.exe`** : la fenêtre s'ouvre directement sur Windows.
- Le visuel (couleurs, police, crâne, boutons) s'affiche exactement comme dans WinPE.
- La liste des comptes sera vide (le SAM de Windows est verrouillé quand Windows tourne) —
  c'est normal, ce test sert **uniquement à valider le look**.
Répète éditer → recompiler → double-cliquer jusqu'à être satisfait.

---

## 6. Refaire l'ISO et redéployer sur Ventoy

Une fois le look validé :

1. Ouvre **« Deployment and Imaging Tools Environment »** (menu Démarrer, dossier ADK)
   **en tant qu'administrateur** (clic droit → Exécuter en administrateur).
2. Lance :
   ```
   powershell -ExecutionPolicy Bypass -File "C:\Users\Lucas\PassReset-BootKey\build\Build-BootKey.ps1" -Work "C:\WinPE_GUI" -IsoOut "C:\WinPE_GUI\PassReset.iso"
   ```
   (le script reprend automatiquement le `passreset_gui.exe` recompilé).
3. Quand c'est fini (`TERMINE. ISO prete`), copie l'ISO sur la clé Ventoy :
   ```powershell
   Copy-Item C:\WinPE_GUI\PassReset.iso D:\PassReset.iso -Force
   ```
   (vérifie que **D:** est bien ta clé Ventoy, label « Ventoy »).

---

## 7. Dépannage

| Problème | Cause / solution |
|---|---|
| `g++: command not found` | Ouvre un terminal **MSYS2 UCRT64**, ou ajoute `C:\msys64\ucrt64\bin` au PATH. |
| Warning `ID_CMD redefined` | Normal (collision de nom sans effet). Ignore. |
| Caractères accentués bizarres dans l'exe | Enregistre `passreset_gui.cpp` en **UTF-8**. |
| La fenêtre ne s'ouvre pas | Vérifie que tu as compilé avec `-mwindows`. |
| L'ISO plante au boot (BSOD) | N'ajoute PAS de composants .NET/HTA (DISM casse sur cette machine) ; reste en GUI Win32 pure. |
| Build ISO : « Erreur 87 » | Un montage DISM fantôme traîne → `dism /Get-MountedImageInfo` puis `dism /Unmount-Image /MountDir:<...> /Discard` + `dism /Cleanup-Mountpoints`. |

---

## 8. Récap des fichiers

| Fichier | Rôle |
|---|---|
| `native/passreset_gui.cpp` | **la GUI** (ce que tu modifies) + moteur SAM intégré |
| `native/passreset.exe` / `passreset.cpp` | moteur en version ligne de commande (optionnel) |
| `build/Build-BootKey.ps1` | fabrique l'ISO WinPE |
| `C:\WinPE_GUI\PassReset.iso` | l'ISO générée (à copier sur Ventoy) |
| `D:\PassReset.iso` | l'ISO sur ta clé Ventoy |
