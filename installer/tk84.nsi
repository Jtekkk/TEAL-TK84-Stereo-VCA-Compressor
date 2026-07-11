; TEAL TK84 Stereo VCA Compressor — Windows x64 installer
; Build (from repo root, after the mingw cross-build):
;   makensis -DARTEFACTS=build-win/TK84_artefacts/Release \
;            -DOUTFILE=dist/TEAL-TK84-Setup-1.0.0.exe installer/tk84.nsi

!ifndef ARTEFACTS
  !define ARTEFACTS "build-win/TK84_artefacts/Release"
!endif
!ifndef OUTFILE
  !define OUTFILE "TEAL-TK84-Setup.exe"
!endif

!define PRODUCT "TEAL TK84 Stereo VCA Compressor"
!define VERSION "1.0.0"
!define COMPANY "Tekk Engineering Audio Labs"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\TEAL-TK84"

Unicode true
Name "${PRODUCT}"
OutFile "${OUTFILE}"
BrandingText "${COMPANY}"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
InstallDir "$PROGRAMFILES64\TEAL\TK84"

!include "MUI2.nsh"
!include "x64.nsh"

!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${PRODUCT}"
VIAddVersionKey "CompanyName" "${COMPANY}"
VIAddVersionKey "FileVersion" "${VERSION}.0"
VIAddVersionKey "ProductVersion" "${VERSION}.0"
VIAddVersionKey "FileDescription" "${PRODUCT} installer"
VIAddVersionKey "LegalCopyright" "(c) 2026 ${COMPANY}"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "The TEAL TK84 is 64-bit only and requires 64-bit Windows 10 (21H2) or later."
    Abort
  ${EndIf}
  SetRegView 64
FunctionEnd

Section "TK84 VST3 plug-in (required)" SEC_VST3
  SectionIn RO
  SetOutPath "$COMMONFILES64\VST3\TEAL TK84.vst3"
  File /r "${ARTEFACTS}\VST3\TEAL TK84.vst3\*.*"
SectionEnd

Section "TK84 Standalone application" SEC_APP
  SetOutPath "$INSTDIR"
  File "${ARTEFACTS}\Standalone\TEAL TK84.exe"
  CreateDirectory "$SMPROGRAMS\TEAL"
  CreateShortCut "$SMPROGRAMS\TEAL\TEAL TK84.lnk" "$INSTDIR\TEAL TK84.exe"
SectionEnd

Section "-Uninstaller"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall-TK84.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${PRODUCT}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "${COMPANY}"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" "$\"$INSTDIR\Uninstall-TK84.exe$\""
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
SectionEnd

LangString DESC_VST3 ${LANG_ENGLISH} "Installs the VST3 plug-in to the system VST3 folder (Common Files\VST3)."
LangString DESC_APP  ${LANG_ENGLISH} "Installs the standalone TK84 application with a Start Menu shortcut."
!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_VST3} $(DESC_VST3)
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_APP} $(DESC_APP)
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  SetRegView 64
  RMDir /r "$COMMONFILES64\VST3\TEAL TK84.vst3"
  Delete "$INSTDIR\TEAL TK84.exe"
  Delete "$INSTDIR\Uninstall-TK84.exe"
  RMDir "$INSTDIR"
  RMDir "$PROGRAMFILES64\TEAL"
  Delete "$SMPROGRAMS\TEAL\TEAL TK84.lnk"
  RMDir "$SMPROGRAMS\TEAL"
  DeleteRegKey HKLM "${UNINST_KEY}"
SectionEnd
