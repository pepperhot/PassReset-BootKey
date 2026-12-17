Place ici : chntpw.exe  (binaire Windows x64)

chntpw = "Offline NT Password & Registry Editor" (open source, GPL).
C'est le moteur qui :
  - lit la ruche SAM/SYSTEM hors-ligne,
  - derive le bootkey/HBootKey (SysKey),
  - met le mot de passe a blanc, deverrouille/active le compte, promeut admin.

Il est piloté par l'appli WPF via la ligne de commande :
  chntpw -l SAM                 (lister les comptes)
  chntpw -u "<user>" SAM        (menu d'edition : 1=blank, 2=unlock, 3=admin, q, puis y)

Sources / binaires : projet "chntpw" (pogostick.net / paquets Linux 'chntpw').
Pour Windows x64, utilise une build x64 (les builds 32 bits ne tourneront pas dans un WinPE 64 bits pur).

NOTE: on récupérera/compilera ce binaire à l'étape d'install des prérequis.
