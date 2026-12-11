; CATAPULT 1.0.0 Windows installer (NSIS)
; Installs the CLAP and VST3 builds into the standard system plugin folders.

Unicode True
RequestExecutionLevel admin

!include "MUI2.nsh"
!include "x64.nsh"

!define APPNAME "CATAPULT"
!define APPVERSION "1.0.0"
!define PUBLISHER "SEKITEI"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}"

Name "${APPNAME} ${APPVERSION}"
OutFile "CATAPULT-${APPVERSION}-Setup.exe"
InstallDir "$PROGRAMFILES64\Common Files"
ShowInstDetails show
ShowUninstDetails show

VIProductVersion "1.0.0.0"
VIAddVersionKey "ProductName" "${APPNAME}"
VIAddVersionKey "ProductVersion" "${APPVERSION}"
VIAddVersionKey "CompanyName" "${PUBLISHER}"
VIAddVersionKey "FileDescription" "CATAPULT CP-110 one-knob build-up effect installer"
VIAddVersionKey "FileVersion" "${APPVERSION}"
VIAddVersionKey "LegalCopyright" "Copyright (c) 2026 SEKITEI"

!define MUI_ICON "catapult.ico"
!define MUI_UNICON "catapult.ico"
!define MUI_ABORTWARNING

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "license.txt"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "CATAPULT requires 64-bit Windows."
    Abort
  ${EndIf}
FunctionEnd

Section "CLAP plugin" SecClap
  SetOutPath "$PROGRAMFILES64\Common Files\CLAP"
  File "..\dist\windows\CATAPULT.clap"
  File "..\dist\windows\WebView2Loader.dll"
SectionEnd

Section "VST3 plugin" SecVst3
  SetOutPath "$PROGRAMFILES64\Common Files\VST3\CATAPULT.vst3\Contents\x86_64-win"
  File "..\dist\windows\CATAPULT.vst3\Contents\x86_64-win\CATAPULT.vst3"
  File "..\dist\windows\CATAPULT.vst3\Contents\x86_64-win\WebView2Loader.dll"
SectionEnd

Section "-Uninstaller"
  WriteUninstaller "$PROGRAMFILES64\Common Files\CATAPULT-uninstall.exe"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayName" "${APPNAME} ${APPVERSION}"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayVersion" "${APPVERSION}"
  WriteRegStr HKLM "${UNINSTKEY}" "Publisher" "${PUBLISHER}"
  WriteRegStr HKLM "${UNINSTKEY}" "UninstallString" '"$PROGRAMFILES64\Common Files\CATAPULT-uninstall.exe"'
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayIcon" "$PROGRAMFILES64\Common Files\CLAP\CATAPULT.clap"
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  Delete "$PROGRAMFILES64\Common Files\CLAP\CATAPULT.clap"
  Delete "$PROGRAMFILES64\Common Files\CLAP\WebView2Loader.dll"
  Delete "$PROGRAMFILES64\Common Files\VST3\CATAPULT.vst3\Contents\x86_64-win\CATAPULT.vst3"
  Delete "$PROGRAMFILES64\Common Files\VST3\CATAPULT.vst3\Contents\x86_64-win\WebView2Loader.dll"
  RMDir "$PROGRAMFILES64\Common Files\VST3\CATAPULT.vst3\Contents\x86_64-win"
  RMDir "$PROGRAMFILES64\Common Files\VST3\CATAPULT.vst3\Contents"
  RMDir "$PROGRAMFILES64\Common Files\VST3\CATAPULT.vst3"
  Delete "$PROGRAMFILES64\Common Files\CATAPULT-uninstall.exe"
  DeleteRegKey HKLM "${UNINSTKEY}"
SectionEnd

LangString DESC_SecClap ${LANG_ENGLISH} "Installs CATAPULT.clap to Program Files\Common Files\CLAP (with WebView2Loader.dll)."
LangString DESC_SecVst3 ${LANG_ENGLISH} "Installs CATAPULT.vst3 to Program Files\Common Files\VST3."

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecClap} $(DESC_SecClap)
  !insertmacro MUI_DESCRIPTION_TEXT ${SecVst3} $(DESC_SecVst3)
!insertmacro MUI_FUNCTION_DESCRIPTION_END
