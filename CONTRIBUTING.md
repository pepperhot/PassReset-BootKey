# Contribuer à Password Reset BootKey

Merci de vouloir contribuer ! 🎯 L'objectif : faire de ce projet **LA référence
open-source** du reset / de la maintenance Windows hors-ligne, **100 % native**.

## Principes

- **Natif, zéro dépendance** : C/C++ **Win32** uniquement (`user32`/`gdi32`/`kernel32`).
  Pas de .NET, HTA ou mshta : ces composants ne peuvent pas toujours être ajoutés à
  WinPE (`DISM /Add-Package` échoue selon les versions ADK/OS). Le Win32 pur, lui,
  marche partout dans le WinPE de base → **plug & play**.
- **Un module = une fonction claire**, pilotable depuis la GUI **et/ou** la CLI.
- **Non destructif par défaut** : confirmation avant toute écriture.
- **Éthique** : usage **autorisé uniquement** (machines dont on est propriétaire ou
  avec autorisation). Aucune contribution visant un usage malveillant.

## Environnement

- Compilateur : **g++** (MSYS2 `ucrt64`).
- Fabrication de l'ISO : **Windows ADK** + **WinPE add-on**.
- La structure du code et la recompilation sont détaillées dans [`GUIDE-GUI.md`](GUIDE-GUI.md).

## Compiler et tester

```bash
cd native
g++ -O2 -static -static-libgcc -static-libstdc++ -mwindows passreset_gui.cpp -o passreset_gui.exe -lgdi32 -luser32
```

- **Test rapide du rendu** : double-clique `passreset_gui.exe` (la fenêtre s'ouvre sur Windows).
- **Test d'un vrai reset** : VM avec un disque Windows, ou une ruche SAM exportée
  (`reg save HKLM\SAM fichier`). ⚠️ **Ne jamais committer** de ruche, SAM, clé produit,
  ISO ou VHD (voir `.gitignore`).

## Ajouter un module

1. Écris la logique native dans `native/` — réutilise le parseur de ruche `Hive`.
2. Expose-la :
   - un **bouton** dans `native/passreset_gui.cpp` (voir `GUIDE-GUI.md`), et/ou
   - une **commande** dans `native/passreset.cpp` (CLI, sortie JSON).
3. Teste (exe en local, puis ISO en VM).

## Proposer une Pull Request

1. **Fork** puis branche : `git checkout -b feat/mon-module`.
2. Commits clairs ; pas de binaire volumineux ni de donnée sensible.
3. Ouvre la PR en décrivant : **quoi**, **pourquoi**, **comment tu l'as testé**.

## Roadmap — modules recherchés

| Module | Idée |
|---|---|
| 🧲 Image / clone de disque | `wimlib`, `dd`, DISM |
| 🗂️ Récupération de fichiers | TestDisk / PhotoRec (natif ou wrapper) |
| 🧩 Partitions | `diskpart` |
| 🛠️ Réparation Windows / BCD | `bootrec`, `bcdedit` |
| 👑 Promotion administrateur | édition de l'appartenance au groupe (valeur `C`) |
| 🌐 i18n + thèmes | multilingue, palettes visuelles supplémentaires |

Des idées en dehors de cette liste ? Ouvre une **issue** pour en discuter avant de coder.
