<#
    Build-BootKey.ps1  —  construit l'ISO WinPE "Password Reset BootKey".

    PREREQUIS (voir README.md) :
      - Windows ADK + WinPE add-on installes
      - .NET SDK (pour compiler l'appli WPF)
      - tools\chntpw.exe present (binaire Windows x64)

    LANCEMENT :
      Ouvrir "Deployment and Imaging Tools Environment" EN ADMINISTRATEUR,
      puis :  powershell -ExecutionPolicy Bypass -File Build-BootKey.ps1
#>

[CmdletBinding()]
param(
    [string]$Root      = "",                                             # racine du projet (auto si vide)
    [string]$Work      = "C:\WinPE_PassReset",                            # workspace WinPE
    [string]$IsoOut    = "C:\WinPE_PassReset\PassReset.iso",
    [string]$Arch      = "amd64"
)

$ErrorActionPreference = "Stop"
function Step($m){ Write-Output "`n=== $m ===" }

# Resout la racine du projet (robuste meme si $PSScriptRoot est vide) --------
if ([string]::IsNullOrEmpty($Root)) {
    $scriptDir = $PSScriptRoot
    if ([string]::IsNullOrEmpty($scriptDir)) { $scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Definition }
    $Root = Split-Path -Parent $scriptDir
}
Write-Output "Racine projet : $Root"

# 0) Verifs ------------------------------------------------------------------
$copype = Get-Command copype.cmd -ErrorAction SilentlyContinue
if (-not $copype) { throw "copype introuvable. Lance ce script depuis 'Deployment and Imaging Tools Environment' (ADK)." }
$WinPeRoot = $env:WinPERoot ; if (-not $WinPeRoot) { $WinPeRoot = "${env:ProgramFiles(x86)}\Windows Kits\10\Assessment and Deployment Kit\Windows Preinstallation Environment" }
$OCs = Join-Path $WinPeRoot "$Arch\WinPE_OCs"
if (-not (Test-Path $OCs)) { throw "WinPE_OCs introuvable ($OCs). Installe le WinPE add-on de l'ADK." }

# IMPORTANT : utiliser le DISM de l'ADK (pas celui de System32), sinon /Add-Package -> Erreur 87.
$dism = "${env:ProgramFiles(x86)}\Windows Kits\10\Assessment and Deployment Kit\Deployment Tools\$Arch\DISM\dism.exe"
if (-not (Test-Path $dism)) { throw "DISM de l'ADK introuvable ($dism)." }
Write-Output "DISM ADK : $dism"

# Moteur de reset : natif en C# dans l'appli (aucun binaire externe requis).

# 1) Verifier les artefacts natifs (moteur C++ + interface HTA) ---------------
Step "Verification des artefacts natifs"
$natGui = Join-Path $Root "native\passreset_gui.exe"
$natExe = Join-Path $Root "native\passreset.exe"
if (-not (Test-Path $natGui)) { throw "native\passreset_gui.exe manquant (compile passreset_gui.cpp)." }

# 2) Creer le workspace WinPE -------------------------------------------------
Step "Creation du workspace WinPE ($Work)"
if (Test-Path $Work) { Remove-Item $Work -Recurse -Force }
& copype.cmd $Arch $Work

$wim   = Join-Path $Work "media\sources\boot.wim"
$mount = Join-Path $Work "mount"
New-Item -ItemType Directory -Force -Path $mount | Out-Null

Step "Montage de boot.wim"
& $dism /Mount-Image /ImageFile:"$wim" /Index:1 /MountDir:"$mount"

# 3) Ajouter les composants .NET / WPF / PowerShell --------------------------
Step "Ajout des composants optionnels (.NET, WMI, PowerShell, polices)"
# GUI Win32 native : AUCUN composant optionnel requis (user32/gdi32 sont dans le WinPE de base).
# On n'ajoute donc rien -> on evite le DISM /Add-Package (casse sur cet hote : ADK 28000 vs OS 26300).
$pkgs = @()
foreach ($p in $pkgs) {
    $cab = Join-Path $OCs "$p.cab"
    if (Test-Path $cab) {
        & $dism /Image:"$mount" /Add-Package /PackagePath:"$cab"
        $lang = Join-Path $OCs "en-us\$($p)_en-us.cab"
        if (Test-Path $lang) { & $dism /Image:"$mount" /Add-Package /PackagePath:"$lang" }
    } else { Write-Warning "Composant absent (ignore) : $cab" }
}

# 4) Injecter le moteur natif + l'interface HTA ------------------------------
Step "Injection du moteur natif + HTA"
$dst = Join-Path $mount "Program Files\PassReset"
New-Item -ItemType Directory -Force -Path $dst | Out-Null
Copy-Item $natGui $dst -Force
if (Test-Path $natExe) { Copy-Item $natExe $dst -Force }

Step "Installation de winpeshl.ini (lance notre appli au demarrage)"
Copy-Item (Join-Path $Root "pe\winpeshl.ini") (Join-Path $mount "Windows\System32\winpeshl.ini") -Force

# 5) Demonter (commit) + fabriquer l'ISO -------------------------------------
Step "Demontage (commit) de boot.wim"
& $dism /Unmount-Image /MountDir:"$mount" /Commit

Step "Fabrication de l'ISO -> $IsoOut"
& MakeWinPEMedia.cmd /ISO $Work $IsoOut

Write-Output "`nTERMINE. ISO prete : $IsoOut"
Write-Output "Copie cette ISO sur ta cle Ventoy (glisser-deposer) et boote dessus."
