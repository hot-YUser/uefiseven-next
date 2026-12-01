Option Explicit

' =============================================================================
' UefiSevenSetup.vbs (v2) - Stage 2 Pre-Reboot ESP Auto-Patcher for Win7 WinPE
' =============================================================================
' Launched silently by winpeshl.ini inside boot.wim Index 2 (Windows Setup).
' Pure 7-bit ASCII (codepage-safe on every localized Windows 7 WinPE 3.0/3.1).
'
' Why we do NOT rely on HKLM\...\Control\PEFirmwareType:
'   Windows 7 WinPE 3.0/3.1 (Build 7600/7601) does NOT populate PEFirmwareType
'   (that key was introduced in Windows 8 / WinPE 4.0). Instead:
'   1. Launch X:\setup.exe /noreboot so Windows Setup completes Phase 1 cleanly
'      and returns control here before the first reboot.
'   2. Inspect X:\Windows\Panther\setupact.log for Microsoft winsetup.dll's own
'      authoritative "Detected boot environment: BIOS" vs "EFI" marker.
'      - If BIOS is confirmed: exit immediately (0 diskpart calls, clean WinPE reboot).
'      - Otherwise (EFI confirmed or RecEnv recovery): scan GPT EFI System
'        Partitions (GUID c12a7328-f81f-11d2-ba4b-00a0c93ec93b) with strict safety
'        guards (Win7 6.1.* bootmgfw.efi > 200 KB, fresh BCD, not installer media),
'        back up bootmgfw.original.efi, install UefiSeven + UefiSeven.ini, protect
'        \EFI\Boot\bootx64.efi fallback, remove temp drive letter, and exit so
'        winpeshl.exe triggers a clean WinPE reboot into Phase 2.
' =============================================================================

Dim sh, fso, sysDrive, sysRoot, tempDir, u7Dir, logPath
Set sh = CreateObject("WScript.Shell")
Set fso = CreateObject("Scripting.FileSystemObject")

sysDrive = sh.ExpandEnvironmentStrings("%SYSTEMDRIVE%")
If sysDrive = "" Or Left(sysDrive, 1) = "%" Then sysDrive = "X:"
sysRoot = sh.ExpandEnvironmentStrings("%SYSTEMROOT%")
If sysRoot = "" Or Left(sysRoot, 1) = "%" Then sysRoot = sysDrive & "\Windows"

tempDir = sysRoot & "\Temp"
If Not fso.FolderExists(tempDir) Then
    On Error Resume Next
    fso.CreateFolder tempDir
    On Error GoTo 0
End If

u7Dir = sysRoot & "\System32\UefiSeven"
logPath = tempDir & "\UefiSevenSetup.log"

' Safe unit-test mode (never invokes setup.exe or diskpart.exe)
If WScript.Arguments.Count > 0 Then
    If LCase(WScript.Arguments(0)) = "--selftest" Then
        RunSelfTest
        WScript.Quit 0
    End If
End If

Main
WScript.Quit 0

Sub LogMsg(msg)
    On Error Resume Next
    Dim ts
    Set ts = fso.OpenTextFile(logPath, 8, True)
    ts.WriteLine Now & " | " & msg
    ts.Close
    On Error GoTo 0
End Sub

Sub Main()
    LogMsg "=== UefiSevenSetup.vbs v2 starting ==="
    LogMsg "sysDrive=" & sysDrive & ", sysRoot=" & sysRoot

    Dim setupExit
    setupExit = RunSetupWithNoReboot()
    LogMsg "Setup exited with code " & setupExit

    Dim pantherPath, bootEnv
    pantherPath = sysDrive & "\Windows\Panther\setupact.log"
    bootEnv = DetectBootEnvFromPanther(pantherPath)
    LogMsg "Panther boot environment=" & bootEnv & " (exists=" & fso.FileExists(pantherPath) & ")"

    ' Fast-path exit on Legacy BIOS installations: zero diskpart overhead
    If bootEnv = "BIOS" Then
        LogMsg "Legacy BIOS confirmed via Panther setupact.log; skipping ESP patch."
        LogMsg "=== UefiSevenSetup.vbs finished (BIOS) ==="
        Exit Sub
    End If

    ' Verify UefiSeven payload exists in boot.wim
    Dim u7Efi, u7Ini
    u7Efi = u7Dir & "\bootx64.efi"
    u7Ini = u7Dir & "\UefiSeven.ini"
    If Not fso.FileExists(u7Efi) Then
        LogMsg "ERROR: Missing UefiSeven bootx64.efi in " & u7Dir & "; aborting ESP patch."
        Exit Sub
    End If

    Dim checkNow
    checkNow = Now
    LogMsg "Post-setup checkNow=" & checkNow

    ' Pass 1: Patch any GPT ESP whose BCD was written/modified within 15 minutes (900s)
    Dim patchedCount
    patchedCount = ScanAndPatchESPs(u7Efi, u7Ini, checkNow, 900)
    LogMsg "Pass 1 (<=900s) patchedCount=" & patchedCount

    ' Pass 2 fallback: Only if Pass 1 found 0 recent ESPs AND bootEnv is not confirmed BIOS
    ' AND Setup exited cleanly (0 or 3010). Note: Windows 7 Setup moves X:\Windows\Panther\setupact.log
    ' to the target OS drive at end of Phase 1, so bootEnv may be UNKNOWN on normal EFI completion.
    If patchedCount = 0 And bootEnv <> "BIOS" And (setupExit = 0 Or setupExit = 3010) Then
        LogMsg "Pass 1 found 0 recent ESPs despite clean setup exit; running Pass 2 (<=50400s)."
        patchedCount = ScanAndPatchESPs(u7Efi, u7Ini, checkNow, 50400)
        LogMsg "Pass 2 (<=50400s) patchedCount=" & patchedCount
    End If

    LogMsg "=== UefiSevenSetup.vbs finished (patchedCount=" & patchedCount & ") ==="
End Sub

Function RunSetupWithNoReboot()
    RunSetupWithNoReboot = -1
    On Error Resume Next
    sh.Environment("Process")("ORIGINAL_SETUP_WORKINGDIR_ENV_VAR") = sysDrive & "\"
    Dim setupExe
    setupExe = sysDrive & "\setup.exe"
    If Not fso.FileExists(setupExe) Then
        setupExe = sysDrive & "\sources\setup.exe"
    End If
    Dim cmd
    cmd = """" & setupExe & """ /noreboot"
    LogMsg "Executing: " & cmd
    Err.Clear
    RunSetupWithNoReboot = sh.Run(cmd, 1, True)
    If Err.Number <> 0 Then
        LogMsg "ERROR launching setup: " & Err.Number & " " & Err.Description
        RunSetupWithNoReboot = -2
    End If
    On Error GoTo 0
End Function

Function DetectBootEnvFromPanther(pantherPath)
    DetectBootEnvFromPanther = "UNKNOWN"
    On Error Resume Next
    If Not fso.FileExists(pantherPath) Then Exit Function
    If fso.GetFile(pantherPath).Size = 0 Then Exit Function
    Dim ts, line
    Set ts = fso.OpenTextFile(pantherPath, 1, False, 0)
    Do Until ts.AtEndOfStream
        line = ts.ReadLine
        If InStr(1, line, "Detected boot environment: EFI", vbTextCompare) > 0 Then
            DetectBootEnvFromPanther = "EFI"
            Exit Do
        ElseIf InStr(1, line, "Detected boot environment: BIOS", vbTextCompare) > 0 Then
            DetectBootEnvFromPanther = "BIOS"
            Exit Do
        End If
    Loop
    ts.Close
    On Error GoTo 0
End Function

Function RunDiskpart(scriptText)
    RunDiskpart = ""
    On Error Resume Next
    Dim dpIn, dpOut, ts, cmd
    dpIn = tempDir & "\u7_dp_in.txt"
    dpOut = tempDir & "\u7_dp_out.txt"

    Set ts = fso.CreateTextFile(dpIn, True, False)
    ts.Write scriptText
    ts.Close

    If fso.FileExists(dpOut) Then fso.DeleteFile dpOut, True

    cmd = """" & sysRoot & "\System32\cmd.exe"" /c """"" & sysRoot & "\System32\diskpart.exe"" /s """ & dpIn & """ > """ & dpOut & """ 2>&1"""
    sh.Run cmd, 0, True

    If fso.FileExists(dpOut) Then
        If fso.GetFile(dpOut).Size > 0 Then
            Set ts = fso.OpenTextFile(dpOut, 1, False, 0)
            RunDiskpart = ts.ReadAll
            ts.Close
        End If
    End If

    If fso.FileExists(dpIn) Then fso.DeleteFile dpIn, True
    If fso.FileExists(dpOut) Then fso.DeleteFile dpOut, True
    On Error GoTo 0
End Function

Function ParseTableNumbers(dpText)
    Dim arr(), cnt
    cnt = 0
    ReDim arr(-1)

    Dim re, lines, i, line, seenSep, m
    Set re = New RegExp
    re.Pattern = "^\s*[^\d\r\n-]+\s+(\d+)\s+"
    re.IgnoreCase = True

    lines = Split(Replace(dpText, vbCr, ""), vbLf)
    seenSep = False
    For i = 0 To UBound(lines)
        line = lines(i)
        If Not seenSep Then
            If InStr(line, "----") > 0 Then seenSep = True
        Else
            If re.Test(line) Then
                Set m = re.Execute(line)(0)
                ReDim Preserve arr(cnt)
                arr(cnt) = CInt(m.SubMatches(0))
                cnt = cnt + 1
            End If
        End If
    Next
    ParseTableNumbers = arr
End Function

Function ExtractAssignedLetter(detailText)
    ExtractAssignedLetter = ""
    Dim re, lines, i, line, m, cand
    Set re = New RegExp
    re.Pattern = "^\*\s+\S+\s+\d+\s+([A-Za-z])(?:\s|$)"
    re.IgnoreCase = True

    lines = Split(Replace(detailText, vbCr, ""), vbLf)
    For i = 0 To UBound(lines)
        line = Trim(lines(i))
        If Left(line, 1) = "*" Then
            If re.Test(line) Then
                Set m = re.Execute(line)(0)
                cand = UCase(m.SubMatches(0))
                ExtractAssignedLetter = cand
                Exit Function
            End If
        End If
    Next
End Function

Function PickFreeDriveLetter()
    PickFreeDriveLetter = ""
    Dim candidates, i, c
    candidates = Array("W", "V", "U", "T", "S", "R", "Q", "P", "O", "N", "M", "Z", "Y")
    For i = 0 To UBound(candidates)
        c = candidates(i)
        If Not fso.DriveExists(c & ":") Then
            PickFreeDriveLetter = c
            Exit Function
        End If
    Next
End Function

Function IsWin7BootMgr(filePath)
    IsWin7BootMgr = False
    On Error Resume Next
    If Not fso.FileExists(filePath) Then Exit Function
    Dim f, ver
    Set f = fso.GetFile(filePath)
    If f.Size <= 200000 Then Exit Function
    ver = fso.GetFileVersion(filePath)
    If Left(ver, 4) = "6.1." Then
        IsWin7BootMgr = True
    End If
    On Error GoTo 0
End Function

Function ScanAndPatchESPs(u7Efi, u7Ini, checkNow, maxAgeSec)
    ScanAndPatchESPs = 0
    Dim listDiskOut, disks, dIdx, diskNum
    listDiskOut = RunDiskpart("list disk" & vbCrLf & "exit" & vbCrLf)
    disks = ParseTableNumbers(listDiskOut)
    LogMsg "Found " & (UBound(disks) + 1) & " disk(s)."

    For dIdx = 0 To UBound(disks)
        diskNum = disks(dIdx)
        Dim listPartOut, parts, pIdx, partNum
        listPartOut = RunDiskpart("select disk " & diskNum & vbCrLf & "list partition" & vbCrLf & "exit" & vbCrLf)
        parts = ParseTableNumbers(listPartOut)

        For pIdx = 0 To UBound(parts)
            partNum = parts(pIdx)
            Dim detOut
            detOut = RunDiskpart("select disk " & diskNum & vbCrLf & "select partition " & partNum & vbCrLf & "detail partition" & vbCrLf & "exit" & vbCrLf)

            ' Match language-independent GPT EFI System Partition type GUID
            If InStr(1, detOut, "c12a7328-f81f-11d2-ba4b-00a0c93ec93b", vbTextCompare) > 0 Then
                LogMsg "GPT ESP detected: Disk " & diskNum & " Partition " & partNum
                If TryPatchESP(diskNum, partNum, detOut, u7Efi, u7Ini, checkNow, maxAgeSec) Then
                    ScanAndPatchESPs = ScanAndPatchESPs + 1
                End If
            End If
        Next
    Next
End Function

Function TryPatchESP(diskNum, partNum, detOut, u7Efi, u7Ini, checkNow, maxAgeSec)
    TryPatchESP = False
    Dim ltr, assignedTemp, waitIdx, assignOut
    assignedTemp = False
    ltr = ExtractAssignedLetter(detOut)

    ' Confirm extracted letter is actually mounted (protects against 1-char volume label)
    If ltr <> "" Then
        If Not fso.FolderExists(ltr & ":\") Then ltr = ""
    End If

    If ltr = "" Then
        ltr = PickFreeDriveLetter()
        If ltr = "" Then
            LogMsg "ERROR: No free drive letter available for Disk " & diskNum & " Partition " & partNum
            Exit Function
        End If
        assignOut = RunDiskpart("select disk " & diskNum & vbCrLf & "select partition " & partNum & vbCrLf & "assign letter=" & ltr & vbCrLf & "exit" & vbCrLf)
        assignedTemp = True
        For waitIdx = 1 To 16
            If fso.FolderExists(ltr & ":\") Then Exit For
            WScript.Sleep 300
        Next
        If Not fso.FolderExists(ltr & ":\") Then
            LogMsg "ERROR: Failed to mount ESP as " & ltr & ":\ (" & Replace(assignOut, vbCrLf, " ") & ")"
            RunDiskpart "select disk " & diskNum & vbCrLf & "select partition " & partNum & vbCrLf & "remove letter=" & ltr & vbCrLf & "exit" & vbCrLf
            Exit Function
        End If
        LogMsg "Mounted Disk " & diskNum & " Partition " & partNum & " as " & ltr & ":\"
    Else
        LogMsg "ESP already mounted as " & ltr & ":\"
    End If

    On Error Resume Next
    Dim rootPath, msBootDir, bootmgfw, bootmgfwOrig, bcdPath
    rootPath = ltr & ":"
    msBootDir = rootPath & "\EFI\Microsoft\Boot"
    bootmgfw = msBootDir & "\bootmgfw.efi"
    bootmgfwOrig = msBootDir & "\bootmgfw.original.efi"
    bcdPath = msBootDir & "\BCD"

    ' Safety Guard 1: Never touch installer media
    If fso.FileExists(rootPath & "\sources\install.wim") Or _
       fso.FileExists(rootPath & "\sources\boot.wim") Or _
       fso.FileExists(rootPath & "\UefiSeven\bootx64.efi") Then
        LogMsg "Skipping " & rootPath & " (installer media detected)."
    ElseIf Not fso.FileExists(bootmgfw) Or Not fso.FileExists(bcdPath) Then
        LogMsg "Skipping " & rootPath & " (missing bootmgfw.efi or BCD)."
    ElseIf Not IsWin7BootMgr(bootmgfw) Then
        LogMsg "Skipping " & rootPath & " (bootmgfw.efi ver='" & fso.GetFileVersion(bootmgfw) & "', size=" & fso.GetFile(bootmgfw).Size & " is not unpatched Win7 6.1.*)."
    Else
        ' Safety Guard 2: Verify BCD was written/modified recently
        Dim bcdAge
        bcdAge = Abs(DateDiff("s", checkNow, fso.GetFile(bcdPath).DateLastModified))
        LogMsg "Candidate Win7 ESP at " & rootPath & ": bootmgfw ver=" & fso.GetFileVersion(bootmgfw) & ", size=" & fso.GetFile(bootmgfw).Size & ", bcdAge=" & bcdAge & "s"

        If bcdAge <= maxAgeSec Then
            Err.Clear
            ' Backup original Microsoft Win7 bootmgfw.efi first and verify backup before replacing
            fso.CopyFile bootmgfw, bootmgfwOrig, True
            If Err.Number = 0 And fso.FileExists(bootmgfwOrig) And fso.GetFile(bootmgfwOrig).Size > 200000 Then
                fso.CopyFile u7Efi, bootmgfw, True
                If fso.FileExists(u7Ini) Then
                    fso.CopyFile u7Ini, msBootDir & "\UefiSeven.ini", True
                End If
                If Err.Number = 0 Then
                    LogMsg "SUCCESS: Patched " & bootmgfw & " (backup -> bootmgfw.original.efi)"
                    TryPatchESP = True

                    ' Also protect/patch UEFI fallback path \EFI\Boot\bootx64.efi
                    Dim fbDir, fbEfi, fbOrig
                    fbDir = rootPath & "\EFI\Boot"
                    fbEfi = fbDir & "\bootx64.efi"
                    fbOrig = fbDir & "\bootx64.original.efi"
                    If Not fso.FolderExists(fbDir) Then
                        If Not fso.FolderExists(rootPath & "\EFI") Then fso.CreateFolder rootPath & "\EFI"
                        fso.CreateFolder fbDir
                    End If
                    Err.Clear
                    If fso.FileExists(fbEfi) Then
                        If IsWin7BootMgr(fbEfi) Then
                            fso.CopyFile fbEfi, fbOrig, True
                            If Err.Number = 0 And fso.FileExists(fbOrig) And fso.GetFile(fbOrig).Size > 200000 Then
                                fso.CopyFile u7Efi, fbEfi, True
                                If fso.FileExists(u7Ini) Then
                                    fso.CopyFile u7Ini, fbDir & "\UefiSeven.ini", True
                                End If
                                LogMsg "SUCCESS: Patched fallback " & fbEfi
                            End If
                        Else
                            LogMsg "Fallback " & fbEfi & " is non-Win7 or already patched; left untouched."
                        End If
                    Else
                        fso.CopyFile bootmgfwOrig, fbOrig, True
                        fso.CopyFile u7Efi, fbEfi, True
                        If fso.FileExists(u7Ini) Then
                            fso.CopyFile u7Ini, fbDir & "\UefiSeven.ini", True
                        End If
                        LogMsg "SUCCESS: Populated fallback " & fbEfi & " for NVRAM-less UEFI boot."
                    End If

                    ' UefiSeven-Next: deploy u7gop.sys + Gen 2 services ONLY when GOP driver or VMBus is active
                    ' (Leaves bare-metal/VMware FakeVESA systems 100% signed with testsigning OFF!)
                    If fso.FileExists(u7Dir & "\u7gop.sys") Then
                        If IsUefiGopOrHyperVActive() Then
                            DeployUefiSevenNextTargetOS rootPath, bcdPath, u7Dir
                        Else
                            LogMsg "Native/FakeVESA display active; skipping u7gop.sys and testsigning for clean signed boot."
                        End If
                    End If

                    ' Persist audit log to ESP
                    Err.Clear
                    fso.CopyFile logPath, msBootDir & "\UefiSeven_AutoInstall.log", True
                Else
                    LogMsg "ERROR copying UefiSeven to " & msBootDir & ": " & Err.Number & " " & Err.Description
                End If
            Else
                LogMsg "ERROR backing up " & bootmgfw & ": " & Err.Number & " " & Err.Description
            End If
        Else
            LogMsg "Skipping " & rootPath & " (BCD age " & bcdAge & "s > " & maxAgeSec & "s)."
        End If
    End If
    On Error GoTo 0

    If assignedTemp Then
        WScript.Sleep 300
        RunDiskpart "select disk " & diskNum & vbCrLf & "select partition " & partNum & vbCrLf & "remove letter=" & ltr & vbCrLf & "exit" & vbCrLf
        LogMsg "Removed temporary drive letter " & ltr & ":"
    End If
End Function

Function IsUefiGopOrHyperVActive()
    IsUefiGopOrHyperVActive = False
    On Error Resume Next
    Dim v0, v1, hvCnt
    v0 = sh.RegRead("HKLM\HARDWARE\DEVICEMAP\VIDEO\Device\Video0")
    If InStr(1, CStr(v0), "{7A5E1102-2026-4E58-9755-5537474F5034}", vbTextCompare) > 0 Or _
       InStr(1, CStr(v0), "\Services\u7gop\", vbTextCompare) > 0 Then
        IsUefiGopOrHyperVActive = True
        Exit Function
    End If
    v1 = sh.RegRead("HKLM\HARDWARE\DEVICEMAP\VIDEO\Device\Video1")
    If InStr(1, CStr(v1), "{7A5E1102-2026-4E58-9755-5537474F5034}", vbTextCompare) > 0 Or _
       InStr(1, CStr(v1), "\Services\u7gop\", vbTextCompare) > 0 Then
        IsUefiGopOrHyperVActive = True
        Exit Function
    End If
    hvCnt = sh.RegRead("HKLM\SYSTEM\CurrentControlSet\Services\vmbus\Enum\Count")
    If Err.Number = 0 And CLng(hvCnt) > 0 Then
        IsUefiGopOrHyperVActive = True
    End If
    On Error GoTo 0
End Function

Sub DeployUefiSevenNextTargetOS(espRoot, bcdPath, u7Dir)
    On Error Resume Next
    LogMsg "UefiSeven-Next GOP/Gen2 mode active; configuring target OS and BCD..."
    Dim bcdCmd, rc
    bcdCmd = """" & sysRoot & "\System32\bcdedit.exe"" /store """ & bcdPath & """ /set {default} testsigning on"
    rc = sh.Run(bcdCmd, 0, True)
    LogMsg "bcdedit testsigning on rc=" & rc

    Dim d, drvPath, winRoot, sysHive, regExe, vidGuid
    regExe = """" & sysRoot & "\System32\reg.exe"""
    vidGuid = "{7A5E1102-2026-4E58-9755-5537474F5034}"
    For Each d In fso.Drives
        If d.IsReady And d.DriveType = 2 Then
            drvPath = d.DriveLetter & ":"
            If UCase(drvPath) <> UCase(sysDrive) And UCase(drvPath) <> UCase(espRoot) Then
                winRoot = drvPath & "\Windows"
                sysHive = winRoot & "\System32\config\SYSTEM"
                If fso.FileExists(sysHive) And fso.FileExists(winRoot & "\System32\winload.efi") Then
                    LogMsg "Target Windows 7 OS detected at " & winRoot
                    fso.CopyFile u7Dir & "\u7gop.sys", winRoot & "\System32\drivers\u7gop.sys", True
                    If fso.FileExists(u7Dir & "\u7kbd.sys") Then
                        fso.CopyFile u7Dir & "\u7kbd.sys", winRoot & "\System32\drivers\u7kbd.sys", True
                    End If
                    rc = sh.Run(regExe & " load HKLM\U7OFFSYS """ & sysHive & """", 0, True)
                    If rc = 0 Then
                        ' Set Hyper-V VMBus + StorVSC to boot-start (Start=0) if present in target image
                        If sh.Run(regExe & " query HKLM\U7OFFSYS\ControlSet001\Services\vmbus", 0, True) = 0 Then
                            sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\vmbus /v Start /t REG_DWORD /d 0 /f", 0, True
                            ' Disable legacy 16-bpp SynthVid on Gen 2 so u7gop.sys renders 32-bpp True Color cleanly
                            If sh.Run(regExe & " query HKLM\U7OFFSYS\ControlSet001\Services\SynthVid", 0, True) = 0 Then
                                sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\SynthVid /v Start /t REG_DWORD /d 4 /f", 0, True
                            End If
                        End If
                        If sh.Run(regExe & " query HKLM\U7OFFSYS\ControlSet001\Services\storvsc", 0, True) = 0 Then
                            sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\storvsc /v Start /t REG_DWORD /d 0 /f", 0, True
                        End If
                        ' Register u7gop.sys as primary 32-bpp UEFI GOP video miniport (VgaCompatible=0 for desktop!)
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop /v Type /t REG_DWORD /d 1 /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop /v Start /t REG_DWORD /d 0 /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop /v ErrorControl /t REG_DWORD /d 0 /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop /v Group /t REG_SZ /d ""Video Init"" /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop /v ImagePath /t REG_EXPAND_SZ /d \SystemRoot\System32\drivers\u7gop.sys /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop\Device0 /v InstalledDisplayDrivers /t REG_MULTI_SZ /d framebuf /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop\Device0 /v VgaCompatible /t REG_DWORD /d 0 /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop\Device0 /v Attach.ToDesktop /t REG_DWORD /d 1 /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop\Video /v Service /t REG_SZ /d u7gop /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop\Video /v VideoID /t REG_SZ /d " & vidGuid & " /f", 0, True
                        sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7gop\Video /v InstalledDisplayDrivers /t REG_MULTI_SZ /d framebuf /f", 0, True
                        sh.Run regExe & " add ""HKLM\U7OFFSYS\ControlSet001\Control\Video\" & vidGuid & "\0000"" /v InstalledDisplayDrivers /t REG_MULTI_SZ /d framebuf /f", 0, True
                        sh.Run regExe & " add ""HKLM\U7OFFSYS\ControlSet001\Control\Video\" & vidGuid & "\0000"" /v VgaCompatible /t REG_DWORD /d 0 /f", 0, True
                        sh.Run regExe & " add ""HKLM\U7OFFSYS\ControlSet001\Control\Video\" & vidGuid & "\0000"" /v Attach.ToDesktop /t REG_DWORD /d 1 /f", 0, True
                        sh.Run regExe & " add ""HKLM\U7OFFSYS\ControlSet001\Control\Video\" & vidGuid & "\Video"" /v Service /t REG_SZ /d u7gop /f", 0, True
                        If fso.FileExists(u7Dir & "\u7kbd.sys") Then
                            sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7kbd /v Type /t REG_DWORD /d 1 /f", 0, True
                            sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7kbd /v Start /t REG_DWORD /d 0 /f", 0, True
                            sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7kbd /v ErrorControl /t REG_DWORD /d 0 /f", 0, True
                            sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7kbd /v Group /t REG_SZ /d ""Extended Base"" /f", 0, True
                            sh.Run regExe & " add HKLM\U7OFFSYS\ControlSet001\Services\u7kbd /v ImagePath /t REG_EXPAND_SZ /d \SystemRoot\System32\drivers\u7kbd.sys /f", 0, True
                            sh.Run regExe & " add ""HKLM\U7OFFSYS\ControlSet001\Control\CriticalDeviceDatabase\vmbus#{f912ad6d-2b17-48ea-bd65-f927a61c7684}"" /v Service /t REG_SZ /d u7kbd /f", 0, True
                            sh.Run regExe & " add ""HKLM\U7OFFSYS\ControlSet001\Control\CriticalDeviceDatabase\vmbus#{f912ad6d-2b17-48ea-bd65-f927a61c7684}"" /v ClassGUID /t REG_SZ /d {4D36E96B-E325-11CE-BFC1-08002BE10318} /f", 0, True
                        End If
                        sh.Run regExe & " unload HKLM\U7OFFSYS", 0, True
                        LogMsg "SUCCESS: Registered u7gop.sys + u7kbd.sys and Hyper-V Gen 2 boot-start services on " & winRoot
                    Else
                        LogMsg "WARN: Failed to load offline SYSTEM hive " & sysHive & " (rc=" & rc & ")"
                    End If
                End If
            End If
        End If
    Next
    On Error GoTo 0
End Sub

Sub RunSelfTest()
    Dim dpDiskZh, dpPartZh, dpDetNoLtrZh, dpDetWithLtrEn, r1, r2, l1, l2
    Dim zhDisk, zhPart, zhVol
    zhDisk = ChrW(&H78C1) & ChrW(&H789F)
    zhPart = ChrW(&H78C1) & ChrW(&H789F) & ChrW(&H5206) & ChrW(&H5272)
    zhVol = ChrW(&H78C1) & ChrW(&H789F) & ChrW(&H5340)

    dpDiskZh = "  " & zhDisk & " ###  Status         Size     Free     Dyn  Gpt" & vbCrLf & _
               "  --------  -------------  -------  -------  ---  ---" & vbCrLf & _
               "  " & zhDisk & " 0    Online          100 GB      0 B        *" & vbCrLf & _
               "  " & zhDisk & " 1    Online           15 GB      0 B" & vbCrLf
    r1 = ParseTableNumbers(dpDiskZh)
    If UBound(r1) <> 1 Or r1(0) <> 0 Or r1(1) <> 1 Then
        WScript.Echo "FAIL ParseTableNumbers(disk zh-TW)"
        WScript.Quit 1
    End If

    dpPartZh = "  " & zhPart & " ###  Type              Size     Offset" & vbCrLf & _
               "  ------------  ----------------  -------  -------" & vbCrLf & _
               "  " & zhPart & " 1    System             100 MB  1024 KB" & vbCrLf & _
               "  " & zhPart & " 2    Reserved           128 MB   101 MB" & vbCrLf & _
               "  " & zhPart & " 3    Primary             99 GB   229 MB" & vbCrLf
    r2 = ParseTableNumbers(dpPartZh)
    If UBound(r2) <> 2 Or r2(0) <> 1 Or r2(1) <> 2 Or r2(2) <> 3 Then
        WScript.Echo "FAIL ParseTableNumbers(part zh-TW)"
        WScript.Quit 2
    End If

    dpDetNoLtrZh = zhPart & " 1" & vbCrLf & _
                   "Type    : c12a7328-f81f-11d2-ba4b-00a0c93ec93b" & vbCrLf & _
                   "  ----------  ---  -----------  -----" & vbCrLf & _
                   "* " & zhVol & " 2         SYSTEM       FAT32  Partition     100 MB  Healthy      System" & vbCrLf
    l1 = ExtractAssignedLetter(dpDetNoLtrZh)
    If l1 <> "" Then
        WScript.Echo "FAIL ExtractAssignedLetter(no ltr): got '" & l1 & "'"
        WScript.Quit 3
    End If

    dpDetWithLtrEn = "Partition 1" & vbCrLf & _
                     "Type    : c12a7328-f81f-11d2-ba4b-00a0c93ec93b" & vbCrLf & _
                     "  ----------  ---  -----------  -----" & vbCrLf & _
                     "* Volume 2     S   SYSTEM       FAT32  Partition     100 MB  Healthy      System" & vbCrLf
    l2 = ExtractAssignedLetter(dpDetWithLtrEn)
    If l2 <> "S" Then
        WScript.Echo "FAIL ExtractAssignedLetter(with ltr): got '" & l2 & "'"
        WScript.Quit 4
    End If

    ' Test Panther boot environment parser
    Dim tmpEfi, tmpBios, ts
    tmpEfi = tempDir & "\u7_test_efi.log"
    tmpBios = tempDir & "\u7_test_bios.log"
    Set ts = fso.CreateTextFile(tmpEfi, True, False)
    ts.WriteLine "2026-11-26 Info IBS Callback_BootEnvironmentDetect: Detected boot environment: EFI"
    ts.Close
    If DetectBootEnvFromPanther(tmpEfi) <> "EFI" Then
        WScript.Echo "FAIL DetectBootEnvFromPanther(EFI)"
        WScript.Quit 8
    End If
    Set ts = fso.CreateTextFile(tmpBios, True, False)
    ts.WriteLine "2026-11-26 Info IBS Callback_BootEnvironmentDetect: Detected boot environment: BIOS"
    ts.Close
    If DetectBootEnvFromPanther(tmpBios) <> "BIOS" Then
        WScript.Echo "FAIL DetectBootEnvFromPanther(BIOS)"
        WScript.Quit 9
    End If
    fso.DeleteFile tmpEfi, True
    fso.DeleteFile tmpBios, True

    If WScript.Arguments.Count >= 4 Then
        Dim w7Path, u7Path, hostPath
        w7Path = WScript.Arguments(1)
        u7Path = WScript.Arguments(2)
        hostPath = WScript.Arguments(3)
        If Not IsWin7BootMgr(w7Path) Then
            WScript.Echo "FAIL IsWin7BootMgr(Win7) returned False"
            WScript.Quit 5
        End If
        If IsWin7BootMgr(u7Path) Then
            WScript.Echo "FAIL IsWin7BootMgr(UefiSeven) returned True"
            WScript.Quit 6
        End If
        If fso.FileExists(hostPath) Then
            If IsWin7BootMgr(hostPath) Then
                WScript.Echo "FAIL IsWin7BootMgr(Host Win10/11) returned True"
                WScript.Quit 7
            End If
        End If
    End If

    WScript.Echo "SELFTEST_PASS"
End Sub
