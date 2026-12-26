Unicode True
Target amd64-unicode
!include "MUI2.nsh"
!include "x64.nsh"
!include "WinVer.nsh"
!include "FileFunc.nsh"
Name "Nacre Studio"
OutFile "${SORTIE}/Nacre-Studio-Installation.exe"
InstallDir "$LOCALAPPDATA\Programs\Nacre Studio"
RequestExecutionLevel user
SetCompressor /SOLID lzma
BrandingText "Nacre Studio ${VERSION}, moteur libre d'OBS 33"
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "Nacre Studio"
VIAddVersionKey "FileDescription" "Installation de Nacre Studio"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "GPL v2 ou ulterieure"
!define MUI_ICON "images/nacre-studio.ico"
!define MUI_UNICON "images/nacre-studio.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "Installer Nacre Studio"
!define MUI_WELCOMEPAGE_TEXT "Streame et enregistre tes parties, simplement.$\r$\n$\r$\nNacre Studio est séparé de Nacre : tu peux garder les deux. OBS, s'il est installé, n'est pas modifié.$\r$\n$\r$\nVersion d'essai, tes réglages sont gardés : fais d'abord un petit enregistrement avant un vrai direct."
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\64bit\NacreStudio.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Lancer Nacre Studio"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${SORTIE}/LICENCE.txt"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "French"
!define UN "Software\Microsoft\Windows\CurrentVersion\Uninstall\NacreStudio"
; Après une mise à jour demandée depuis Nacre Studio : on le rouvre tout seul.
Function .onInstSuccess
  ${GetParameters} $R0
  ClearErrors
  ${GetOptions} $R0 "/RELANCE" $R1
  IfErrors +2
  Exec '"$INSTDIR\bin\64bit\NacreStudio.exe" --relance'
FunctionEnd
Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Nacre Studio a besoin de Windows 64 bits." /SD IDOK
    Abort
  ${EndIf}
  IfFileExists "$SYSDIR\vcruntime140_1.dll" 0 manque
  IfFileExists "$SYSDIR\msvcp140.dll" ok manque
  manque:
  MessageBox MB_ICONEXCLAMATION|MB_YESNO "Il manque un composant gratuit de Microsoft (Visual C++), utilisé par le moteur vidéo.$\r$\n$\r$\nOuvrir la page officielle de Microsoft pour l'installer ? Relance ensuite cette installation." /SD IDNO IDNO ok
  ExecShell "open" "https://learn.microsoft.com/fr-fr/cpp/windows/latest-supported-vc-redist"
  Abort
  ok:
FunctionEnd
!macro ferme
  FindWindow $0 "" "Nacre Studio"
  nsExec::Exec 'taskkill /IM NacreStudio.exe'
  Pop $0
  nsExec::Exec 'taskkill /F /IM NacreStudio.exe'
  Pop $0
  Sleep 700
!macroend
Section "Nacre Studio" A
  SectionIn RO
  IfFileExists "$INSTDIR\bin\64bit\NacreStudio.exe" 0 +2
  MessageBox MB_OK|MB_ICONINFORMATION "Si Nacre Studio est ouvert, ferme-le avant de continuer." /SD IDOK
  !insertmacro ferme
  SetOutPath "$INSTDIR"
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\core"
  RMDir /r "$INSTDIR\data"
  File /r "${PAQUET}/bin"
  File /r "${PAQUET}/core"
  File /r "${PAQUET}/data"
  File "${SORTIE}/LICENCE.txt"
  File "${SORTIE}/LISEZMOI.txt"
  File "LICENCE-VISAGE.txt"
  SetOutPath "$INSTDIR\code-source"
  File "${SORTIE}/Nacre-Studio-code-source.zip"
  SetOutPath "$INSTDIR\bin\64bit"
  CreateShortcut "$SMPROGRAMS\Nacre Studio.lnk" "$INSTDIR\bin\64bit\NacreStudio.exe"
  WriteUninstaller "$INSTDIR\Desinstaller.exe"
  WriteRegStr HKCU "${UN}" "DisplayName" "Nacre Studio"
  WriteRegStr HKCU "${UN}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UN}" "Publisher" "Nacre"
  WriteRegStr HKCU "${UN}" "DisplayIcon" "$INSTDIR\bin\64bit\NacreStudio.exe"
  WriteRegStr HKCU "${UN}" "UninstallString" '"$INSTDIR\Desinstaller.exe"'
  WriteRegDWORD HKCU "${UN}" "NoModify" 1
  WriteRegDWORD HKCU "${UN}" "NoRepair" 1
SectionEnd
Section "Raccourci sur le bureau" C
  SetOutPath "$INSTDIR\bin\64bit"
  CreateShortcut "$DESKTOP\Nacre Studio.lnk" "$INSTDIR\bin\64bit\NacreStudio.exe"
SectionEnd
Section "Uninstall"
  !insertmacro ferme
  Delete "$SMPROGRAMS\Nacre Studio.lnk"
  Delete "$DESKTOP\Nacre Studio.lnk"
  SetOutPath "$TEMP"
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\core"
  RMDir /r "$INSTDIR\data"
  RMDir /r "$INSTDIR\code-source"
  Delete "$INSTDIR\LICENCE.txt"
  Delete "$INSTDIR\LISEZMOI.txt"
  Delete "$INSTDIR\LICENCE-VISAGE.txt"
  Delete "$INSTDIR\Desinstaller.exe"
  RMDir "$INSTDIR"
  ; Caméra pour TikTok : retirée seulement si c'est la nôtre, pas celle d'OBS.
  SetRegView 64
  ReadRegStr $1 HKLM "SOFTWARE\Classes\CLSID\{A3FCE0F5-3493-419F-958A-ABA1250EC20B}\InprocServer32" ""
  StrCmp $1 "$LOCALAPPDATA\Nacre Studio\camera\obs-virtualcam-module64.dll" 0 +2
  ExecShellWait "runas" "$SYSDIR\cmd.exe" '/c ""$WINDIR\System32\regsvr32.exe" /u /s "$LOCALAPPDATA\Nacre Studio\camera\obs-virtualcam-module64.dll" & "$WINDIR\SysWOW64\regsvr32.exe" /u /s "$LOCALAPPDATA\Nacre Studio\camera\obs-virtualcam-module32.dll""' SW_HIDE
  SetRegView 32
  ; Réglages et clés effacés. Les vidéos restent.
  RMDir /r "$APPDATA\Nacre Studio"
  RMDir /r "$LOCALAPPDATA\Nacre Studio"
  DeleteRegKey HKCU "${UN}"
SectionEnd
