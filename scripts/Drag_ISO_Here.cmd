<# :
@echo off
setlocal
set "U7_SCRIPT_PATH=%~f0"
set "U7_SCRIPT_DIR=%~dp0"
set "U7_INPUT_ISO=%~1"
set "U7_EXTRA_ARG=%~2"
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "$c=[System.IO.File]::ReadAllText($env:U7_SCRIPT_PATH); Invoke-Expression $c"
set "RC=%errorlevel%"
if /I not "%U7_EXTRA_ARG%"=="--no-pause" (
    if not "%RC%"=="99" (
        echo.
        pause
    )
)
exit /b %RC%
#>

$ErrorActionPreference = "Stop"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$ScriptDir = $env:U7_SCRIPT_DIR.TrimEnd('\')
$InputIso  = $env:U7_INPUT_ISO
$ExtraArg  = $env:U7_EXTRA_ARG
$SelfTest  = ($ExtraArg -eq "--bootstrap-test") -or ($InputIso -eq "--bootstrap-test")
$ForceDl   = ($env:U7_FORCE_DOWNLOAD -eq "1")

$ToolsDir  = Join-Path $ScriptDir "tools"
$ExePath   = Join-Path $ScriptDir "uefiseven-iso.exe"

# Pinned official vendor download URLs and exact SHA-256 checksums
$U7_URL        = "https://github.com/manatails/uefiseven/releases/download/1.30/UefiSeven_1.30.zip"
$U7_SHA256     = "893c21ea6400cae8376d556625971b319923f41afbb2f720302e6cb07da4e6da"

$WIMLIB_URL    = "https://wimlib.net/downloads/wimlib-1.14.5-windows-x86_64-bin.zip"
$WIMLIB_SHA256 = "2f446d6fa3866582175f1a22a7be198eeee0aec7aba5b4e04ad25c99eae2d265"

$SEVENZR_URL   = "https://www.7-zip.org/a/7zr.exe"
$SEVENZR_SHA   = "256feca8e274e5da655e2a284fabafd9f554365eb164862089dacd4e8276d282"
$SEVENZ_URL    = "https://www.7-zip.org/a/7z2301-x64.exe"
$SEVENZ_SHA    = "26cb6e9f56333682122fafe79dbcdfd51e9f47cc7217dccd29ac6fc33b5598cd"

$OSCD_CAB_URL  = "https://download.microsoft.com/download/8e0c0f5a-abb5-4358-a51b-168eb40b1590/adk/Installers/bbf55224a0290f00676ddc410f004498.cab"
$OSCD_CAB_SHA  = "4f6351fe31ff58aa5ef81e407ef74071b149f0b42e200b4c036398c1068d687b"
$OSCD_CAB_FILE = "fild40c79d789d460e48dc1cbd485d6fc2e"
$OSCD_EXE_SHA  = "d2709f8099ddd202bc41bcb399ecd5638503c6466f416d1a321769af83a70c3a"

function Write-Info([string]$Msg) {
    Write-Host "[INFO] $Msg" -ForegroundColor Cyan
}

function Write-Ok([string]$Msg) {
    Write-Host "[ OK ] $Msg" -ForegroundColor Green
}

function Assert-Sha256([string]$Path, [string]$Expected) {
    $actual = (Get-FileHash -Path $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $Expected.ToLowerInvariant()) {
        Remove-Item -Path $Path -Force -ErrorAction SilentlyContinue
        throw "SHA-256 verification failed for $Path`nExpected: $Expected`nActual:   $actual"
    }
}

function Download-Verified([string]$Url, [string]$Dest, [string]$ExpectedSha256, [string]$Label) {
    $parent = Split-Path -Path $Dest -Parent
    if (!(Test-Path $parent)) {
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
    }
    Write-Info "Downloading $Label from official source..."
    $tmp = "$Dest.part"
    if (Test-Path $tmp) { Remove-Item $tmp -Force }
    $curl = Get-Command "curl.exe" -ErrorAction SilentlyContinue
    if ($curl) {
        & $curl.Source -fsSL --retry 3 --retry-delay 2 $Url -o $tmp
        if ($LASTEXITCODE -ne 0) {
            throw "curl.exe failed downloading $Label ($Url)"
        }
    } else {
        Invoke-WebRequest -Uri $Url -OutFile $tmp -UseBasicParsing
    }
    Assert-Sha256 -Path $tmp -Expected $ExpectedSha256
    Move-Item -Path $tmp -Destination $Dest -Force
    Write-Ok "$Label verified (SHA-256 OK)"
}

function Ensure-UefiSevenZip {
    $dest = Join-Path $ToolsDir "UefiSeven_1.30.zip"
    if ((Test-Path $dest) -and (-not $ForceDl)) {
        Assert-Sha256 -Path $dest -Expected $U7_SHA256
        Write-Ok "Using cached UefiSeven_1.30.zip"
        return $dest
    }
    Download-Verified -Url $U7_URL -Dest $dest -ExpectedSha256 $U7_SHA256 -Label "UefiSeven 1.30"
    return $dest
}

function Ensure-SevenZip {
    $local = Join-Path $ToolsDir "7z\7z.exe"
    if ((Test-Path $local) -and (-not $ForceDl)) {
        Write-Ok "Using cached portable 7z.exe"
        return $local
    }
    if (-not $ForceDl) {
        $cmd = Get-Command "7z.exe" -ErrorAction SilentlyContinue
        if ($cmd) {
            Write-Ok "Using system 7z.exe ($($cmd.Source))"
            return $cmd.Source
        }
        foreach ($cand in @(
            "$env:ProgramFiles\7-Zip\7z.exe",
            "${env:ProgramFiles(x86)}\7-Zip\7z.exe"
        )) {
            if ($cand -and (Test-Path $cand)) {
                Write-Ok "Using installed 7z.exe ($cand)"
                return $cand
            }
        }
    }

    $dir = Join-Path $ToolsDir "7z"
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    $sevenZr = Join-Path $dir "7zr.exe"
    $installer = Join-Path $dir "7z2301-x64.exe"
    Download-Verified -Url $SEVENZR_URL -Dest $sevenZr -ExpectedSha256 $SEVENZR_SHA -Label "7-Zip 7zr.exe"
    Download-Verified -Url $SEVENZ_URL -Dest $installer -ExpectedSha256 $SEVENZ_SHA -Label "7-Zip 23.01 x64"
    & $sevenZr x -y $installer "-o$dir" 7z.exe 7z.dll | Out-Null
    if ($LASTEXITCODE -ne 0 -or !(Test-Path $local)) {
        throw "Failed extracting portable 7z.exe"
    }
    Remove-Item $sevenZr, $installer -Force -ErrorAction SilentlyContinue
    Write-Ok "Portable 7z.exe ready ($local)"
    return $local
}

function Ensure-Wimlib {
    $local = Join-Path $ToolsDir "wimlib\wimlib-imagex.exe"
    if ((Test-Path $local) -and (-not $ForceDl)) {
        Write-Ok "Using cached portable wimlib-imagex.exe"
        return $local
    }
    if (-not $ForceDl) {
        $cmd = Get-Command "wimlib-imagex.exe" -ErrorAction SilentlyContinue
        if ($cmd) {
            Write-Ok "Using system wimlib-imagex.exe ($($cmd.Source))"
            return $cmd.Source
        }
    }

    $dir = Join-Path $ToolsDir "wimlib"
    $zip = Join-Path $ToolsDir "wimlib-1.14.5-windows-x86_64-bin.zip"
    Download-Verified -Url $WIMLIB_URL -Dest $zip -ExpectedSha256 $WIMLIB_SHA256 -Label "wimlib 1.14.5 x64"
    if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
    Expand-Archive -Path $zip -DestinationPath $dir -Force
    Remove-Item $zip -Force -ErrorAction SilentlyContinue
    if (!(Test-Path $local)) {
        throw "wimlib-imagex.exe not found after extraction"
    }
    Write-Ok "Portable wimlib-imagex.exe ready ($local)"
    return $local
}

function Ensure-Oscdimg {
    $local = Join-Path $ToolsDir "oscdimg\oscdimg.exe"
    if ((Test-Path $local) -and (-not $ForceDl)) {
        Assert-Sha256 -Path $local -Expected $OSCD_EXE_SHA
        Write-Ok "Using cached Microsoft oscdimg.exe"
        return $local
    }
    if (-not $ForceDl) {
        $cmd = Get-Command "oscdimg.exe" -ErrorAction SilentlyContinue
        if ($cmd) {
            Write-Ok "Using system oscdimg.exe ($($cmd.Source))"
            return $cmd.Source
        }
        foreach ($cand in @(
            "${env:ProgramFiles(x86)}\Windows Kits\10\Assessment and Deployment Kit\Deployment Tools\amd64\Oscdimg\oscdimg.exe",
            "${env:ProgramFiles(x86)}\Windows Kits\10\Assessment and Deployment Kit\Deployment Tools\x86\Oscdimg\oscdimg.exe",
            "$env:ProgramFiles\Windows Kits\10\Assessment and Deployment Kit\Deployment Tools\amd64\Oscdimg\oscdimg.exe"
        )) {
            if ($cand -and (Test-Path $cand)) {
                Write-Ok "Using installed ADK oscdimg.exe ($cand)"
                return $cand
            }
        }
    }

    $dir = Join-Path $ToolsDir "oscdimg"
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    $cab = Join-Path $dir "oscdimg_adk.cab"
    Download-Verified -Url $OSCD_CAB_URL -Dest $cab -ExpectedSha256 $OSCD_CAB_SHA -Label "Microsoft ADK oscdimg CAB (76 KB)"
    & "$env:SystemRoot\System32\expand.exe" $cab "-F:$OSCD_CAB_FILE" $dir | Out-Null
    $extracted = Join-Path $dir $OSCD_CAB_FILE
    if ($LASTEXITCODE -ne 0 -or !(Test-Path $extracted)) {
        throw "expand.exe failed extracting oscdimg.exe from Microsoft ADK CAB"
    }
    Assert-Sha256 -Path $extracted -Expected $OSCD_EXE_SHA
    Move-Item -Path $extracted -Destination $local -Force
    Remove-Item $cab -Force -ErrorAction SilentlyContinue
    Write-Ok "Microsoft ADK oscdimg.exe ready ($local)"
    return $local
}

function Test-IsAdmin {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    $pr = New-Object Security.Principal.WindowsPrincipal($id)
    return $pr.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Ensure-SignedDriver([string]$RawSysPath, [string]$DriverName) {
    $sig = Get-AuthenticodeSignature -FilePath $RawSysPath
    if ($sig -and $sig.SignerCertificate) {
        Write-Ok "Using pre-signed $DriverName.sys ($($sig.SignerCertificate.Subject))"
        return @{ Sys = $RawSysPath; Cer = $null }
    }

    $sigDir = Join-Path $ToolsDir "drivers_signed"
    New-Item -ItemType Directory -Path $sigDir -Force | Out-Null
    $signedSys = Join-Path $sigDir "$DriverName.sys"
    $cerPath   = Join-Path $sigDir "u7_testsign.cer"

    $cert = Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert -ErrorAction SilentlyContinue |
            Where-Object { $_.Subject -eq "CN=UefiSeven-Next Local Test Signing" } |
            Select-Object -First 1
    if (-not $cert) {
        Write-Info "Creating local self-signed test certificate for UefiSeven-Next drivers..."
        $cert = New-SelfSignedCertificate -Type CodeSigningCert `
            -Subject "CN=UefiSeven-Next Local Test Signing" `
            -CertStoreLocation "Cert:\CurrentUser\My" `
            -NotAfter (Get-Date).AddYears(10)
    }

    Copy-Item -LiteralPath $RawSysPath -Destination $signedSys -Force
    $res = Set-AuthenticodeSignature -FilePath $signedSys -Certificate $cert -HashAlgorithm SHA256
    if (-not $res -or -not $res.SignerCertificate) {
        throw "Failed to test-sign $DriverName.sys locally (Status=$($res.Status))"
    }
    Export-Certificate -Cert $cert -FilePath $cerPath -Force | Out-Null
    Write-Ok "Auto test-signed $DriverName.sys locally for Win7 testsigning ($signedSys)"
    return @{ Sys = $signedSys; Cer = $cerPath }
}

try {
    Write-Host "========================================================================" -ForegroundColor White
    Write-Host " UefiSeven-Next - One-Click Auto ISO Integrator (Hyper-V Gen 2 + UEFI)" -ForegroundColor White
    Write-Host "========================================================================" -ForegroundColor White

    if ($SelfTest) {
        Write-Info "Running bootstrap self-test (downloading & verifying all external tools)..."
        $u7Zip  = Ensure-UefiSevenZip
        $sevenZ = Ensure-SevenZip
        $wimlib = Ensure-Wimlib
        $oscd   = Ensure-Oscdimg
        & $sevenZ i | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "7z.exe execution check failed" }
        & $wimlib --version | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "wimlib-imagex.exe execution check failed" }
        $sig = Get-AuthenticodeSignature $oscd
        if ($sig.Status -ne "Valid") { throw "oscdimg.exe Authenticode signature invalid: $($sig.Status)" }
        Write-Ok "BOOTSTRAP_SELFTEST_PASS"
        exit 0
    }

    if (!(Test-Path $ExePath)) {
        throw "uefiseven-iso.exe not found next to this script: $ExePath"
    }

    if ([string]::IsNullOrWhiteSpace($InputIso)) {
        Write-Info "No ISO dropped onto script; opening file picker..."
        Add-Type -AssemblyName System.Windows.Forms
        $dlg = New-Object System.Windows.Forms.OpenFileDialog
        $dlg.Title = "Select Windows 7 x64 Source ISO"
        $dlg.Filter = "ISO Image (*.iso)|*.iso|All Files (*.*)|*.*"
        if ($dlg.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) {
            Write-Host "Canceled by user." -ForegroundColor Yellow
            exit 0
        }
        $InputIso = $dlg.FileName
    }

    $InputIso = (Resolve-Path -LiteralPath $InputIso).Path
    if (!(Test-Path -LiteralPath $InputIso -PathType Leaf)) {
        throw "Input ISO does not exist: $InputIso"
    }

    $inDir  = Split-Path -Path $InputIso -Parent
    $inStem = [System.IO.Path]::GetFileNameWithoutExtension($InputIso)
    $NextEfi = Join-Path $ScriptDir "UefiSevenNext.efi"
    $NextGop = Join-Path $ScriptDir "u7gop.sys"
    $NextKbd = Join-Path $ScriptDir "u7kbd.sys"
    $UseNext = (Test-Path $NextEfi) -and ($env:U7_CLASSIC -ne "1")

    # Auto-elevate via UAC upfront when u7gop.sys or u7kbd.sys will be registered into WinPE boot.wim SYSTEM hive
    if ($UseNext -and ((Test-Path $NextGop) -or (Test-Path $NextKbd)) -and (-not (Test-IsAdmin))) {
        Write-Info "Administrator privileges are required to register UefiSeven-Next drivers into WinPE boot.wim."
        Write-Info "Requesting UAC elevation..."
        $selfCmd = $env:U7_SCRIPT_PATH
        if ([string]::IsNullOrWhiteSpace($selfCmd)) {
            $selfCmd = Join-Path $ScriptDir "Drag_ISO_Here.cmd"
        }
        $cmdLine = '/c ""' + $selfCmd + '" "' + $InputIso + '"'
        if (-not [string]::IsNullOrWhiteSpace($ExtraArg)) {
            $cmdLine += ' "' + $ExtraArg + '"'
        }
        $cmdLine += '"'
        try {
            if ($ExtraArg -eq "--no-pause") {
                $p = Start-Process -FilePath "$env:SystemRoot\System32\cmd.exe" -ArgumentList $cmdLine -Verb RunAs -Wait -PassThru
                exit $p.ExitCode
            } else {
                Start-Process -FilePath "$env:SystemRoot\System32\cmd.exe" -ArgumentList $cmdLine -Verb RunAs | Out-Null
                exit 99
            }
        }
        catch {
            throw "UAC elevation was canceled or failed. Run as Administrator to integrate u7gop.sys into WinPE (or set U7_CLASSIC=1 for non-admin classic mode)."
        }
    }

    if ($UseNext) {
        $OutIso = Join-Path $inDir "${inStem}_UefiSevenNext.iso"
        $OutMan = Join-Path $inDir "${inStem}_UefiSevenNext.manifest.json"
    } else {
        $OutIso = Join-Path $inDir "${inStem}_UefiSeven.iso"
        $OutMan = Join-Path $inDir "${inStem}_UefiSeven.manifest.json"
    }

    Write-Host "Source ISO : $InputIso"
    Write-Host "Output ISO : $OutIso"
    Write-Host ""

    $sevenZ = Ensure-SevenZip
    $wimlib = Ensure-Wimlib
    $oscd   = Ensure-Oscdimg

    $cliArgs = @(
        "--input", $InputIso,
        "--output", $OutIso,
        "--mode", "full",
        "--ini-preset", "unattended",
        "--7z", $sevenZ,
        "--wimlib", $wimlib,
        "--oscdimg", $oscd,
        "--manifest", $OutMan,
        "--overwrite"
    )

    if ($UseNext) {
        Write-Ok "Using bundled UefiSevenNext.efi (Hyper-V Gen 2 + Pure UEFI Class 3)"
        $cliArgs += @("--uefiseven-efi", $NextEfi)
        $cerStaged = $false
        if (Test-Path $NextGop) {
            $signed = Ensure-SignedDriver -RawSysPath $NextGop -DriverName "u7gop"
            Write-Ok "Staging u7gop.sys (UEFI GOP Linear Framebuffer Video Miniport + BSOD Renderer)"
            $cliArgs += @("--u7gop-sys", $signed.Sys)
            if ($signed.Cer) {
                $cliArgs += @("--u7gop-cer", $signed.Cer)
                $cerStaged = $true
            }
        }
        if (Test-Path $NextKbd) {
            $signedKbd = Ensure-SignedDriver -RawSysPath $NextKbd -DriverName "u7kbd"
            Write-Ok "Staging u7kbd.sys (Hyper-V Gen 2 VMBus Synthetic Keyboard Driver)"
            $cliArgs += @("--u7kbd-sys", $signedKbd.Sys)
            if ($signedKbd.Cer -and (-not $cerStaged)) {
                $cliArgs += @("--u7gop-cer", $signedKbd.Cer)
            }
        }
    } else {
        $u7Zip = Ensure-UefiSevenZip
        $cliArgs += @("--uefiseven-zip", $u7Zip)
    }

    Write-Host ""
    Write-Info "Launching uefiseven-iso.exe..."
    & $ExePath @cliArgs

    if ($LASTEXITCODE -ne 0) {
        throw "uefiseven-iso.exe exited with code $LASTEXITCODE"
    }

    Write-Host ""
    Write-Ok "ALL DONE!"
    Write-Host "Output ISO : $OutIso" -ForegroundColor Green
    Write-Host "Manifest   : $OutMan" -ForegroundColor Green
    exit 0
}
catch {
    Write-Host ""
    Write-Host "[ERROR] $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
