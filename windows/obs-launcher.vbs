' OBS Studio launcher.
'
' OBS 33 shows the "OBS Studio did not properly shut down / Run in Safe Mode?"
' dialog when the previous session ended abnormally. It is driven by sentinel
' files in %APPDATA%\obs-studio\.sentinel (run_<uuid>): OBS creates one at
' start and removes it on a clean exit.
'
' This launcher removes leftover sentinel files and then starts OBS normally,
' so the dialog never appears. Crash logs (%APPDATA%\obs-studio\crashes) and
' the crash message box itself are not affected.
'
' The OBS location is detected at run time (registry first, then the usual
' Program Files locations), so the same file works on other machines.

Option Explicit

Dim shell, fso, obsDir, obsExe, sentinelDir, file, base, candidates, i

Set shell = CreateObject("WScript.Shell")
Set fso = CreateObject("Scripting.FileSystemObject")

obsDir = ""
obsExe = ""

' 1) Default value of HKLM\SOFTWARE\OBS Studio (written by the OBS installer).
On Error Resume Next
obsDir = shell.RegRead("HKLM\SOFTWARE\OBS Studio\")
On Error GoTo 0
If obsDir <> "" Then
    base = fso.BuildPath(fso.BuildPath(fso.BuildPath(obsDir, "bin"), "64bit"), "obs64.exe")
    If fso.FileExists(base) Then obsExe = base
End If

' 2) Per-user registry (portable / per-user installs).
If obsExe = "" Then
    obsDir = ""
    On Error Resume Next
    obsDir = shell.RegRead("HKCU\SOFTWARE\OBS Studio\")
    On Error GoTo 0
    If obsDir <> "" Then
        base = fso.BuildPath(fso.BuildPath(fso.BuildPath(obsDir, "bin"), "64bit"), "obs64.exe")
        If fso.FileExists(base) Then obsExe = base
    End If
End If

' 3) Usual install locations.
If obsExe = "" Then
    candidates = Array(shell.ExpandEnvironmentStrings("%ProgramFiles%"), _
                       shell.ExpandEnvironmentStrings("%ProgramFiles(x86)%"), _
                       shell.ExpandEnvironmentStrings("%LOCALAPPDATA%") & "\Programs", _
                       "C:\Program Files", "D:\Program Files")
    For i = 0 To UBound(candidates)
        base = fso.BuildPath(fso.BuildPath(fso.BuildPath(candidates(i), "obs-studio"), "bin"), "64bit\obs64.exe")
        If fso.FileExists(base) Then
            obsExe = base
            Exit For
        End If
    Next
End If

If obsExe = "" Then
    MsgBox "OBS Studio не найден." & vbCrLf & vbCrLf & _
           "Установите OBS Studio или запустите его обычным ярлыком.", _
           vbExclamation, "Folder Player: запуск OBS"
    WScript.Quit 1
End If

obsDir = fso.GetParentFolderName(obsExe)

' Remove sentinel files left behind by a crashed / killed session, so OBS does
' not offer Safe Mode on this start.
sentinelDir = shell.ExpandEnvironmentStrings("%APPDATA%") & "\obs-studio\.sentinel"
If fso.FolderExists(sentinelDir) Then
    For Each file In fso.GetFolder(sentinelDir).Files
        If LCase(Left(file.Name, 4)) = "run_" Then
            On Error Resume Next
            file.Delete True
            On Error GoTo 0
        End If
    Next
End If

shell.Run "cmd /c start """" /d """ & obsDir & """ """ & obsExe & """", 0, False
