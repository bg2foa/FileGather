param(
    [switch]$SkipTests
)

$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

# Locate LLVM-MinGW (UCRT) toolchain (supports both x86_64 and i686 static builds)
$LlvmBin = $env:LLVM_MINGW_BIN
if (-not $LlvmBin -or -not (Test-Path "$LlvmBin\x86_64-w64-mingw32-clang++.exe")) {
    $found = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Recurse -Filter "x86_64-w64-mingw32-clang++.exe" -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty DirectoryName
    if ($found) { $LlvmBin = $found }
}
if (-not $LlvmBin -or -not (Test-Path "$LlvmBin\x86_64-w64-mingw32-clang++.exe")) {
    throw "LLVM-MinGW toolchain not found. Set LLVM_MINGW_BIN or install MartinStorsjo.LLVM-MinGW.UCRT."
}

$ClangX64    = "$LlvmBin\x86_64-w64-mingw32-clang++.exe"
$WindresX64  = "$LlvmBin\x86_64-w64-mingw32-windres.exe"
$ClangX86    = "$LlvmBin\i686-w64-mingw32-clang++.exe"
$WindresX86  = "$LlvmBin\i686-w64-mingw32-windres.exe"
$LlvmReadobj = "$LlvmBin\llvm-readobj.exe"

$TmpBuild = Join-Path $env:TEMP ("FileGatherBuild_" + $PID)
New-Item -ItemType Directory -Force -Path $TmpBuild, "build\x64", "build\x86" | Out-Null

$CoreSrcs = @("src\core\gather.cpp", "src\core\portable_device.cpp")
$AppSrcsCommon = @(
    "src\main.cpp",
    "src\cli\cli.cpp",
    "src\gui\icons.cpp",
    "src\gui\i18n.cpp",
    "src\gui\i18n_zh_en_ru.cpp",
    "src\gui\i18n_eu.cpp",
    "src\gui\i18n_cjk.cpp",
    "src\gui\dialogs.cpp",
    "src\gui\app.cpp",
    "src\shell\context_menu.cpp"
) + $CoreSrcs

$CommonDefs  = @("-DUNICODE", "-D_UNICODE", "-DWIN32_LEAN_AND_MEAN", "-DNOMINMAX", "-D_WIN32_WINNT=0x0A00")
$CommonFlags = @("-std=c++17", "-O2", "-flto", "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra")
$CoreLibs    = @("-lshell32", "-lole32", "-loleaut32", "-luuid")

try {
    # 1. Build & run core unit + E2E test suite
    if (-not $SkipTests) {
        Write-Host "[1/4] Building & running core unit + E2E test suite..." -ForegroundColor Cyan
        & $ClangX64 -std=c++17 -O2 -Wall -Wextra @CommonDefs -Isrc tests\test_core.cpp @CoreSrcs `
            src\gui\i18n.cpp src\gui\i18n_zh_en_ru.cpp src\gui\i18n_eu.cpp src\gui\i18n_cjk.cpp `
            -o "$TmpBuild\test_core.exe" -static @CoreLibs
        if ($LASTEXITCODE -ne 0) { throw "Test build failed." }
        & "$TmpBuild\test_core.exe"
        if ($LASTEXITCODE -ne 0) { throw "Unit tests failed." }
    }

    # 2. Build native LZMS payload packer helper
    Write-Host "[2/4] Building native LZMS payload packer..." -ForegroundColor Cyan
    & $ClangX64 -std=c++17 -O2 src\tools\pack_payload.cpp -o "$TmpBuild\pack_payload.exe" -static
    if ($LASTEXITCODE -ne 0) { throw "pack_payload build failed." }

    # 3. Build x64 & x86 Portable + Installer artifacts into version\0.2.2
    function Build-Arch {
        param(
            [string]$Arch,
            [string]$Cxx,
            [string]$Windres
        )

        $ArchTmp = Join-Path $TmpBuild $Arch
        $OutDir = "build\$Arch"
        New-Item -ItemType Directory -Force -Path $ArchTmp, $OutDir | Out-Null

        $PortableExe = "FileGather-$Arch.exe"
        $SetupExe    = "FileGather-Setup-$Arch.exe"
        $ArchDef     = if ($Arch -eq "x64") { "-DFG_ARCH_X64" } else { "-DFG_ARCH_X86" }

        Write-Host "[3/4] Building $Arch $PortableExe and $SetupExe..." -ForegroundColor Cyan

        # A. Portable single-file standalone executable: FileGather-<arch>.exe
        & $Windres -I src\res -DFG_PORTABLE $ArchDef src\res\filegather.rc -O coff -o "$ArchTmp\fg_portable_res.o"
        if ($LASTEXITCODE -ne 0) { throw "$Arch portable filegather.rc failed." }

        & $Cxx @CommonFlags @CommonDefs -DFG_PORTABLE -Isrc @AppSrcsCommon "$ArchTmp\fg_portable_res.o" `
            -o "$OutDir\$PortableExe" -municode -mwindows -static -s "-Wl,--gc-sections" `
            @CoreLibs -lcomctl32 -luxtheme -lgdiplus -lgdi32 -lcomdlg32
        if ($LASTEXITCODE -ne 0) { throw "$Arch $PortableExe build failed." }

        # B. Installed application executable (embedded inside Setup): FileGather.exe
        & $Windres -I src\res src\res\filegather.rc -O coff -o "$ArchTmp\fg_inst_res.o"
        if ($LASTEXITCODE -ne 0) { throw "$Arch installed filegather.rc failed." }

        & $Cxx @CommonFlags @CommonDefs -Isrc @AppSrcsCommon "$ArchTmp\fg_inst_res.o" `
            -o "$OutDir\FileGather.exe" -municode -mwindows -static -s "-Wl,--gc-sections" `
            @CoreLibs -lcomctl32 -luxtheme -lgdiplus -lgdi32 -lcomdlg32
        if ($LASTEXITCODE -ne 0) { throw "$Arch installed FileGather.exe build failed." }

        # C. Uninstaller executable (embedded inside Setup): Uninstall.exe
        & $Windres -I src\res -DFG_SETUP_MANIFEST_ONLY src\res\filegather.rc -O coff -o "$ArchTmp\uninstall_res.o"
        if ($LASTEXITCODE -ne 0) { throw "$Arch uninstall resource failed." }

        & $Cxx @CommonFlags @CommonDefs -Isrc src\setup\uninstall.cpp "$ArchTmp\uninstall_res.o" `
            -o "$OutDir\Uninstall.exe" -municode -mwindows -static -s "-Wl,--gc-sections" `
            -lshell32 -lole32 -luuid
        if ($LASTEXITCODE -ne 0) { throw "$Arch Uninstall.exe build failed." }

        # D. Pack FileGather.exe + Uninstall.exe into single LZMS payload package
        & "$TmpBuild\pack_payload.exe" "$OutDir\setup_payload.pkg" `
            "FileGather.exe" "$OutDir\FileGather.exe" `
            "Uninstall.exe" "$OutDir\Uninstall.exe"
        if ($LASTEXITCODE -ne 0) { throw "$Arch payload pack failed." }

        # E. Compile Setup resource & link self-extracting installer: FileGather-Setup-<arch>.exe
        $ResDir = Join-Path $Root "src\res"
        Push-Location $OutDir
        try {
            & $Windres -I "..\..\src\res" "..\..\src\res\setup.rc" -O coff -o "setup_res.o"
            if ($LASTEXITCODE -ne 0) { throw "$Arch setup.rc failed." }
        } finally {
            Pop-Location
        }

        & $Cxx @CommonFlags @CommonDefs -Isrc src\setup\setup.cpp "$OutDir\setup_res.o" `
            -o "$OutDir\$SetupExe" -municode -mwindows -static -s "-Wl,--gc-sections" `
            -lshell32 -lole32 -luuid -lcomctl32 -luxtheme
        if ($LASTEXITCODE -ne 0) { throw "$Arch $SetupExe build failed." }

        Remove-Item -Force -ErrorAction SilentlyContinue `
            "$OutDir\FileGather.exe", "$OutDir\Uninstall.exe", `
            "$ArchTmp\fg_portable_res.o", "$ArchTmp\fg_inst_res.o", `
            "$ArchTmp\uninstall_res.o", "$OutDir\setup_res.o", "$OutDir\setup_payload.pkg"
    }

    Build-Arch -Arch "x64" -Cxx $ClangX64 -Windres $WindresX64
    Build-Arch -Arch "x86" -Cxx $ClangX86 -Windres $WindresX86

    Write-Host "[4/4] Build artifacts summary:" -ForegroundColor Green
    $Artifacts = @(
        "build\x64\FileGather-x64.exe",
        "build\x64\FileGather-Setup-x64.exe",
        "build\x86\FileGather-x86.exe",
        "build\x86\FileGather-Setup-x86.exe"
    )
    foreach ($f in $Artifacts) {
        $item = Get-Item $f
        $kb = [math]::Round($item.Length / 1KB, 1)
        Write-Host ("  {0,-36} {1,8} KB" -f $f, $kb)
    }

    Write-Host "`nPE Machine Verification:" -ForegroundColor Cyan
    foreach ($f in $Artifacts) {
        $hdr = & $LlvmReadobj --file-headers $f | Select-String "Machine:"
        Write-Host "  $f -> $($hdr.Line.Trim())"
    }
} finally {
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $TmpBuild
}
