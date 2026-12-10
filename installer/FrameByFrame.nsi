; FrameByFrame Windows installer (NSIS 3, Modern UI 2)
; Build: makensis -DSRCDIR=<folder with FrameByFrame.exe + DLLs + assets> installer/FrameByFrame.nsi
Unicode true
SetCompressor /SOLID lzma

!define APPNAME "FrameByFrame"
!define APPDESC "FrameByFrame Video Editor"
!define VERSION "4.5.0"
!define PUBLISHER "FrameByFrame"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}"
!ifndef SRCDIR
  !define SRCDIR "..\dist-win\FrameByFrame"
!endif
!ifndef OUTFILE
  !define OUTFILE "FrameByFrame-Setup-${VERSION}.exe"
!endif

!include "MUI2.nsh"
!include "x64.nsh"

Name "${APPDESC}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\${APPNAME}"
InstallDirRegKey HKLM "Software\${APPNAME}" "InstallDir"
RequestExecutionLevel admin
BrandingText "${APPDESC} ${VERSION}"

VIProductVersion "2.2.0.0"
VIAddVersionKey "ProductName" "${APPDESC}"
VIAddVersionKey "FileDescription" "${APPDESC} Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "CompanyName" "${PUBLISHER}"
VIAddVersionKey "LegalCopyright" "${PUBLISHER}"

!define MUI_ICON "..\src\app.ico"
!define MUI_UNICON "..\src\app.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "welcome.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "welcome.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "header.bmp"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "Welcome to ${APPDESC} Setup"
!define MUI_WELCOMEPAGE_TEXT "This will install ${APPDESC} ${VERSION} on your computer.$\r$\n$\r$\nEdit videos with a timeline, text, filters, transitions and music, then export to MP4.$\r$\n$\r$\nClick Next to continue."
!define MUI_FINISHPAGE_RUN "$INSTDIR\FrameByFrame.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Launch ${APPNAME} now"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${APPDESC} needs 64-bit Windows 10 or newer."
    Abort
  ${EndIf}
  SetRegView 64
FunctionEnd

Function un.onInit
  SetRegView 64
FunctionEnd

Section "${APPNAME} (required)" SecMain
  SectionIn RO
  SetOutPath "$INSTDIR"
  File "${SRCDIR}\FrameByFrame.exe"
  File "${SRCDIR}\*.dll"
  File "${SRCDIR}\FFmpeg-LICENSE.txt"
  SetOutPath "$INSTDIR\assets"
  File /r "${SRCDIR}\assets\*.*"
  SetOutPath "$INSTDIR"

  WriteRegStr HKLM "Software\${APPNAME}" "InstallDir" "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  ; Apps & features entry
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayName" "${APPDESC}"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINSTKEY}" "Publisher" "${PUBLISHER}"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\FrameByFrame.exe"
  WriteRegStr HKLM "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKLM "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoRepair" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "EstimatedSize" 160000

  ; Start menu
  CreateDirectory "$SMPROGRAMS\${APPNAME}"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\FrameByFrame.exe" "" "$INSTDIR\FrameByFrame.exe" 0
  CreateShortcut "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

Section "Desktop shortcut" SecDesktop
  CreateShortcut "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\FrameByFrame.exe" "" "$INSTDIR\FrameByFrame.exe" 0
SectionEnd

Section "Open .fbf project files with ${APPNAME}" SecAssoc
  ; .fbf - the FrameByFrame project file, with its own document icon (icon #2 inside the exe)
  WriteRegStr HKCR ".fbf" "" "FrameByFrame.Project"
  WriteRegStr HKCR ".fbf" "Content Type" "application/x-framebyframe-project"
  WriteRegStr HKCR ".fbf\OpenWithProgids" "FrameByFrame.Project" ""
  WriteRegStr HKCR "FrameByFrame.Project" "" "FrameByFrame Project"
  WriteRegStr HKCR "FrameByFrame.Project" "FriendlyTypeName" "FrameByFrame Project"
  WriteRegStr HKCR "FrameByFrame.Project\DefaultIcon" "" "$INSTDIR\FrameByFrame.exe,1"
  WriteRegStr HKCR "FrameByFrame.Project\shell" "" "open"
  WriteRegStr HKCR "FrameByFrame.Project\shell\open" "" "Open in FrameByFrame"
  WriteRegStr HKCR "FrameByFrame.Project\shell\open\command" "" '"$INSTDIR\FrameByFrame.exe" "%1"'
  ; older ReelForge projects (.rfp) open too - they are upgraded to .fbf automatically
  WriteRegStr HKCR ".rfp" "" "FrameByFrame.LegacyProject"
  WriteRegStr HKCR "FrameByFrame.LegacyProject" "" "FrameByFrame Project (old format)"
  WriteRegStr HKCR "FrameByFrame.LegacyProject\DefaultIcon" "" "$INSTDIR\FrameByFrame.exe,1"
  WriteRegStr HKCR "FrameByFrame.LegacyProject\shell\open\command" "" '"$INSTDIR\FrameByFrame.exe" "%1"'
  ; "Open with" entry for video, photo and audio files
  WriteRegStr HKCR "Applications\FrameByFrame.exe\shell\open\command" "" '"$INSTDIR\FrameByFrame.exe" "%1"'
  WriteRegStr HKCR "Applications\FrameByFrame.exe" "FriendlyAppName" "${APPDESC}"
  WriteRegStr HKCR "Applications\FrameByFrame.exe\SupportedTypes" ".fbf" ""
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecMain} "The ${APPNAME} editor and everything it needs to run."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecDesktop} "Put a ${APPNAME} icon on your desktop."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecAssoc} "Give .fbf project files their own icon and open them in ${APPNAME} with a double-click."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  Delete "$INSTDIR\FrameByFrame.exe"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\FFmpeg-LICENSE.txt"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /r "$INSTDIR\assets"
  RMDir "$INSTDIR"
  Delete "$DESKTOP\${APPNAME}.lnk"
  RMDir /r "$SMPROGRAMS\${APPNAME}"
  ReadRegStr $0 HKCR ".fbf" ""
  StrCmp $0 "FrameByFrame.Project" 0 +2
    DeleteRegKey HKCR ".fbf"
  ReadRegStr $0 HKCR ".rfp" ""
  StrCmp $0 "FrameByFrame.LegacyProject" 0 +2
    DeleteRegKey HKCR ".rfp"
  DeleteRegKey HKCR "FrameByFrame.Project"
  DeleteRegKey HKCR "FrameByFrame.LegacyProject"
  DeleteRegKey HKCR "Applications\FrameByFrame.exe"
  DeleteRegKey HKLM "${UNINSTKEY}"
  DeleteRegKey HKLM "Software\${APPNAME}"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
