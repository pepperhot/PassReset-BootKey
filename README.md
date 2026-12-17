# Password Reset BootKey

Clé USB bootable **maison** pour réinitialiser / déverrouiller les comptes Windows,
avec une **interface graphique native** (Win32/C++), bootée via **Ventoy**.

Reconstruit à partir du reverse-engineering de Lazesoft (RecoverySuiteDll) :
on reproduit son schéma (WinPE + appli lancée par `winpeshl.ini` + moteur SAM),
mais **100% natif, sans .NET ni dépendance**.

```
Ventoy (USB)  ─boote→  PassReset.iso (WinPE de base)
                          └─ winpeshl.ini lance →  passreset_gui.exe  (GUI Win32 native + moteur SAM intégré)
```

## Pourquoi ce choix d'architecture

Sur cette machine, **DISM ne peut pas ajouter de composants WinPE** (ADK 10.1.28000
vs OS 10.0.26300 → `/Add-Package` échoue en 0x80070057). Impossible donc d'embarquer
.NET (WinForms) ou mshta (HTA). La **GUI Win32 pure** n'utilise que `user32`/`gdi32`,
**déjà présents dans le WinPE de base** → aucun composant à ajouter, ça marche.

## Fichiers

| Chemin | Rôle |
|---|---|
| `native/passreset_gui.cpp` | 🎯 **GUI Win32 native + moteur SAM** (l'appli de la clé) |
| `native/passreset.cpp` | moteur SAM en version **CLI** (`scan`/`list`/`blank`/`unlock`) |
| `pe/winpeshl.ini` | lance la GUI au démarrage (+ `cmd` de secours) |
| `build/Build-BootKey.ps1` | fabrique l'ISO WinPE (base, sans composant) |

## Le moteur SAM (ce qu'il fait, issu du reverse)

- **Mettre à blanc** : met les longueurs de hash LM/NT à **0** dans la valeur `V`
  (Windows considère le mot de passe vide — pas besoin de la crypto AES).
- **Déverrouiller / activer** : efface `ACB_DISABLED` + `ACB_AUTOLOCK` dans la valeur `F`.
- Parseur de ruche registre (`regf`) maison, validé sur une vraie ruche SAM.

## Compiler les exes (MSYS2 / g++ ucrt64)

```
cd native
g++ -O2 -static -static-libgcc -static-libstdc++ -mwindows passreset_gui.cpp -o passreset_gui.exe -lgdi32 -luser32
g++ -O2 -static -static-libgcc -static-libstdc++ passreset.cpp -o passreset.exe
```

## Fabriquer l'ISO

Dans **« Deployment and Imaging Tools Environment »** (ADK), **en admin** :
```
powershell -ExecutionPolicy Bypass -File build\Build-BootKey.ps1 -Work C:\WinPE_GUI -IsoOut C:\WinPE_GUI\PassReset.iso
```
Résultat : `C:\WinPE_GUI\PassReset.iso`.

## Déployer sur Ventoy

1. Clé USB **vierge** (⚠️ **pas E:** = ta clé Lazesoft). Installer **Ventoy** dessus (Ventoy2Disk).
2. **Glisser** `PassReset.iso` sur la clé Ventoy.
3. Booter la machine cible → menu Ventoy → `PassReset.iso` → ton interface.

## Notes / limites

- Reset = mot de passe **à blanc** (ne « retrouve » pas l'ancien). Comptes **Microsoft
  en ligne** : seul le profil local est touché.
- **BitLocker** : déverrouiller le volume (clé de récupération) avant d'éditer la ruche.
- **Démarrage rapide / hibernation** : faire un **arrêt complet** de la cible, sinon la
  ruche éditée peut être écrasée au boot (replay des .LOG).
- Testé : boot WinPE + affichage GUI OK (VirtualBox, contrôleur **VBoxVGA**) ; moteur
  SAM validé sur une vraie ruche. Pour tester un reset complet : VM avec un disque
  Windows, ou vrai matériel.
- Agis uniquement sur **tes** machines / comptes.

## Pistes d'extension (même interface)

Clé produit (`DigitalProductId`), image/clone (`wimlib`/`dd`), partitions (`diskpart`),
récupération (TestDisk/PhotoRec), réparation Windows/BCD (`bootrec`/`bcdedit`).
