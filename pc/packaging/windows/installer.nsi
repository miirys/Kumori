; Makes the installer: makensis -DVERSION=0.1.0 -DFILES=folder -DOUT=file.exe installer.nsi
; It installs for the person running it, so Windows asks for no permission.
Unicode true
SetCompressor /SOLID lzma
ManifestDPIAware true

!include MUI2.nsh
!include FileFunc.nsh
!include LogicLib.nsh

!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Kumori"

Name "Kumori"
OutFile "${OUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\Kumori"
InstallDirRegKey HKCU "${KEY}" "InstallLocation"
BrandingText " "

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "Kumori"
VIAddVersionKey "FileDescription" "Kumori Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" ""

!define MUI_ICON "kumori.ico"
!define MUI_UNICON "kumori.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\kumori.exe"
!define MUI_FINISHPAGE_SHOWREADME ""
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Add a shortcut to the desktop"
!define MUI_FINISHPAGE_SHOWREADME_FUNCTION desktopShortcut
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; Its files can't be replaced while it runs.
!macro waitUntilClosed un
Function ${un}waitUntilClosed
    again:
    System::Call 'kernel32::OpenMutexW(i 0x100000, i 0, w "app.kumori.Kumori") p .r0'
    ${If} $0 P<> 0
        System::Call 'kernel32::CloseHandle(p r0)'
        MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Kumori is open. Close it, then choose Retry." /SD IDCANCEL IDRETRY again
        Abort
    ${EndIf}
FunctionEnd
!macroend
!insertmacro waitUntilClosed ""
!insertmacro waitUntilClosed "un."

; Only what an earlier version put there. The folder may have been chosen by hand and hold more.
!macro removeFiles
    Delete "$INSTDIR\*.dll"
    Delete "$INSTDIR\kumori.exe"
    Delete "$INSTDIR\kumori-presence.exe"
    Delete "$INSTDIR\qt.conf"
    RMDir /r "$INSTDIR\plugins"
    RMDir /r "$INSTDIR\qml"
    RMDir /r "$INSTDIR\licenses"
!macroend

Function .onInit
    ReadRegDWORD $0 HKLM "SOFTWARE\Microsoft\Windows NT\CurrentVersion" "CurrentMajorVersionNumber"
    ${If} $0 < 10
        MessageBox MB_OK|MB_ICONSTOP "Kumori needs Windows 10 or newer." /SD IDOK
        Abort
    ${EndIf}
FunctionEnd

Section
    Call waitUntilClosed
    ${If} ${FileExists} "$INSTDIR\kumori.exe"
        !insertmacro removeFiles
    ${EndIf}
    SetOutPath "$INSTDIR"
    File /r "${FILES}\*"
    WriteUninstaller "$INSTDIR\uninstall.exe"
    CreateShortcut "$SMPROGRAMS\Kumori.lnk" "$INSTDIR\kumori.exe"
    WriteRegStr HKCU "${KEY}" "DisplayName" "Kumori"
    WriteRegStr HKCU "${KEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${KEY}" "DisplayIcon" "$INSTDIR\kumori.exe"
    WriteRegStr HKCU "${KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
    WriteRegStr HKCU "${KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
    WriteRegDWORD HKCU "${KEY}" "NoModify" 1
    WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    WriteRegDWORD HKCU "${KEY}" "EstimatedSize" $0
SectionEnd

Function desktopShortcut
    CreateShortcut "$DESKTOP\Kumori.lnk" "$INSTDIR\kumori.exe"
FunctionEnd

Section "Uninstall"
    Call un.waitUntilClosed
    !insertmacro removeFiles
    Delete "$INSTDIR\uninstall.exe"
    RMDir "$INSTDIR"
    Delete "$SMPROGRAMS\Kumori.lnk"
    Delete "$DESKTOP\Kumori.lnk"
    DeleteRegKey HKCU "${KEY}"
SectionEnd
