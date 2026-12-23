; SPDX-License-Identifier: GPL-3.0-or-later
; flickterm's installer: per user (no administrator rights), into
; %LOCALAPPDATA%\Programs\flickterm, with a Start menu entry and an
; uninstaller. Built by build-installer.sh:
;   makensis /DVERSION=0.1.0 /DSOURCE=<staged folder> /DOUTFILE=<setup.exe> installer.nsi
Unicode true
!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"

!ifndef VERSION
  !error "pass /DVERSION=..."
!endif
!ifndef SOURCE
  !error "pass /DSOURCE=<the staged flickterm folder>"
!endif
!ifndef OUTFILE
  !define OUTFILE "flickterm-${VERSION}-windows-x86_64-setup.exe"
!endif

!define APP_ID "flickterm"
!define APP_NAME "Flickterm"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}"

Name "${APP_NAME} ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\${APP_ID}"
InstallDirRegKey HKCU "Software\${APP_ID}" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma
ManifestDPIAware true

!define MUI_ICON "${__FILEDIR__}\flickterm.ico"
!define MUI_UNICON "${__FILEDIR__}\flickterm.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\flickterm.exe"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${SOURCE}\COPYING.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APP_NAME}"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "${APP_NAME} installer"
VIAddVersionKey "LegalCopyright" "GPL-3.0-or-later"

!macro StopRunning
  ; flickterm, and the session bus its gdbus.exe started, running from this
  ; folder's bin\ only: not another program's gdbus.exe, and not this
  ; uninstaller, which runs from the folder itself.
  ; Windows lets go of a program's files only once it has fully exited.
  ; Win32_Process, not Get-Process: this installer is 32-bit, and so is the
  ; PowerShell it starts, which cannot read 64-bit programs' paths.
  nsExec::Exec `powershell -NoProfile -Command "Get-CimInstance Win32_Process | Where-Object { $$_.ExecutablePath -like '$INSTDIR\bin\*' } | ForEach-Object { Stop-Process -Id $$_.ProcessId -Force -ErrorAction SilentlyContinue; Wait-Process -Id $$_.ProcessId -Timeout 10 -ErrorAction SilentlyContinue }"`
  Pop $0
!macroend

!macro RemoveDir DIR
  ; Retried: a file can stay locked for a moment after its program exits.
  StrCpy $1 0
  ${Do}
    RMDir /r "${DIR}"
    ${IfNot} ${FileExists} "${DIR}\*.*"
      ${Break}
    ${EndIf}
    IntOp $1 $1 + 1
    ${If} $1 >= 10
      ${Break}
    ${EndIf}
    Sleep 500
  ${Loop}
!macroend

Section "flickterm"
  !insertmacro StopRunning
  ; A clean folder: files of an older version must not linger next to the new DLLs.
  !insertmacro RemoveDir "$INSTDIR\bin"
  !insertmacro RemoveDir "$INSTDIR\lib"
  !insertmacro RemoveDir "$INSTDIR\share"
  SetOutPath "$INSTDIR"
  File /r "${SOURCE}\*"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  ; A shortcut starts in the last SetOutPath, and so does the finish page's Run:
  ; the home folder, where terminals should open, not the installation.
  SetOutPath "$PROFILE"
  CreateShortcut "$SMPROGRAMS\${APP_NAME}.lnk" "$INSTDIR\bin\flickterm.exe"

  WriteRegStr HKCU "Software\${APP_ID}" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "${APP_NAME}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\bin\flickterm.exe"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "flickterm contributors"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "URLInfoAbout" "https://github.com/mfat/flickterm"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "EstimatedSize" "$0"
SectionEnd

Section "Uninstall"
  !insertmacro StopRunning
  Delete "$SMPROGRAMS\${APP_NAME}.lnk"
  !insertmacro RemoveDir "$INSTDIR\bin"
  !insertmacro RemoveDir "$INSTDIR\lib"
  !insertmacro RemoveDir "$INSTDIR\share"
  Delete "$INSTDIR\COPYING.txt"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINSTALL_KEY}"
  DeleteRegKey HKCU "Software\${APP_ID}"
  ; The login item (Preferences > Behavior > Run in Background), if it was on.
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "io.github.mfat.flickterm"
SectionEnd
