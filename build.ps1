#requires -Version 5.1
<#
  Windows build for OrbisPlaytime.

  Prerequisites:
    * OpenOrbis PS4 Toolchain (set OO_PS4_TOOLCHAIN or unpack next to repo)
    * LLVM 18+ (clang.exe, ld.lld.exe, llvm-strip.exe); set LLVM_BIN if needed

  Example:
    $env:OO_PS4_TOOLCHAIN = "C:\ps4\PS4Toolchain"
    $env:LLVM_BIN = "C:\LLVM\bin"
    .\build.ps1
#>
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

function Find-Tool([string]$name, [string[]]$candidates) {
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($c in $candidates) { if ($c -and (Test-Path $c)) { return $c } }
    throw "Cannot find $name. Set LLVM_BIN."
}

$TC = $env:OO_PS4_TOOLCHAIN
if (-not $TC) {
    $local = Join-Path (Split-Path $Root -Parent) "ps4-playtime-work\toolchain\OpenOrbis\PS4Toolchain"
    if (Test-Path $local) { $TC = (Resolve-Path $local).Path }
}
if (-not $TC -or -not (Test-Path "$TC\link.x")) {
    throw "OO_PS4_TOOLCHAIN is not set to an OpenOrbis toolchain."
}
$env:OO_PS4_TOOLCHAIN = $TC

$LLVM = $env:LLVM_BIN
if (-not $LLVM) {
    $local = Join-Path (Split-Path $Root -Parent) "ps4-playtime-work\llvm\bin"
    if (Test-Path $local) { $LLVM = (Resolve-Path $local).Path }
}
if (-not $LLVM) { $LLVM = "" }
$clang = Find-Tool "clang.exe" @((Join-Path $LLVM "clang.exe"))
$ld    = Find-Tool "ld.lld.exe" @((Join-Path $LLVM "ld.lld.exe"))
$strip = Find-Tool "llvm-strip.exe" @((Join-Path $LLVM "llvm-strip.exe"))
$tools = "$TC\bin\windows"
$env:DOTNET_ROLL_FORWARD = "Major"

$CFLAGS = @(
    "--target=x86_64-pc-freebsd12-elf", "-fPIC", "-funwind-tables", "-Os", "-mstackrealign",
    "-fno-exceptions", "-fno-rtti", "-ffunction-sections", "-fdata-sections",
    "-fvisibility=hidden", "-isysroot", $TC, "-isystem", "$TC\include"
)
$INC = @("-Ishared", "-Iplugin\source", "-Isdk\include", "-Isdk\libjbc")

function Invoke-Checked([string]$exe, [string[]]$arguments) {
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "Command failed ($LASTEXITCODE): $exe $arguments" }
}

function Compile([string]$src, [string]$obj, [string[]]$extra) {
    $dir = Split-Path -Parent $obj
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    Invoke-Checked $clang ($CFLAGS + $extra + @("-c", "-o", $obj, $src))
}

New-Item -ItemType Directory -Force -Path build\plugin, build\viewer, build\pkg, dist | Out-Null
Get-ChildItem build\plugin, build\viewer -File -ErrorAction SilentlyContinue | Remove-Item -Force

$pluginSrc = @(
    "shared\pt_crc.c", "shared\pt_platform.c", "shared\pt_sfo.c", "shared\pt_storage.c",
    "plugin\source\pt_config.c", "plugin\source\pt_session.c", "plugin\source\main.c",
    "sdk\source\GoldHEN.c", "sdk\source\Syscall.c", "sdk\crt\crtprx.c"
)
$pluginObj = @()
foreach ($src in $pluginSrc) {
    $obj = "build\plugin\$([IO.Path]::GetFileNameWithoutExtension($src)).o"
    Compile $src $obj $INC
    $pluginObj += (Resolve-Path $obj).Path
}

Invoke-Checked $ld (@(
    "-m", "elf_x86_64", "-pie", "--script", "$TC\link.x", "-e", "_init",
    "--eh-frame-hdr", "--gc-sections", "--export-dynamic", "-L$TC\lib",
    "-lSceLibcInternal", "-lkernel", "-lSceSystemService",
    "-o", "build\plugin\playtime_tracker.elf"
) + $pluginObj)
Invoke-Checked $strip @("--strip-debug", "build\plugin\playtime_tracker.elf")
Invoke-Checked "$tools\create-fself.exe" @(
    "-in=build\plugin\playtime_tracker.elf", "-out=build\plugin\playtime_tracker.oelf",
    "--lib=build\plugin\playtime_tracker.prx", "--paid", "0x3800000000000011"
)

$viewSrc = @(
    "shared\pt_crc.c", "shared\pt_platform.c", "shared\pt_sfo.c", "shared\pt_storage.c",
    "shared\pt_recover.c", "shared\pt_appdb.c", "sdk\libjbc\jailbreak.c",
    "sdk\libjbc\kernelrw.c", "sdk\libjbc\utils.c", "viewer\source\gfx.c",
    "viewer\source\install.c", "viewer\source\ui.c", "viewer\source\main.c"
)
$viewObj = @()
foreach ($src in $viewSrc) {
    $obj = "build\viewer\$([IO.Path]::GetFileNameWithoutExtension($src)).o"
    Compile $src $obj ($INC + @("-Iviewer\source"))
    $viewObj += (Resolve-Path $obj).Path
}

Invoke-Checked $ld (@(
    "-m", "elf_x86_64", "-pie", "--script", "$TC\link.x", "--eh-frame-hdr",
    "--gc-sections", "-L$TC\lib", "-lc", "-lkernel", "-lSceVideoOut", "-lScePad",
    "-lSceUserService", "-o", "build\viewer\orbisplaytime.elf", "$TC\lib\crt1.o"
) + $viewObj)
Invoke-Checked $strip @("--strip-debug", "build\viewer\orbisplaytime.elf")
Invoke-Checked "$tools\create-fself.exe" @(
    "-in=build\viewer\orbisplaytime.elf", "-out=build\viewer\orbisplaytime.oelf",
    "--eboot=build\viewer\eboot.bin", "--paid", "0x3800000000000011"
)

# Package layout
$contentId = "IV0000-PLYT00001_00-PLAYTIME00000000"
Remove-Item build\pkg\* -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path build\pkg\sce_sys\about, build\pkg\sce_module, build\pkg\assets | Out-Null
Copy-Item build\viewer\eboot.bin build\pkg\eboot.bin
Copy-Item viewer\sce_sys\icon0.png build\pkg\sce_sys\icon0.png
Copy-Item viewer\sce_sys\about\right.sprx build\pkg\sce_sys\about\right.sprx
Copy-Item viewer\sce_module\libc.prx build\pkg\sce_module\libc.prx
Copy-Item viewer\sce_module\libSceFios2.prx build\pkg\sce_module\libSceFios2.prx
Copy-Item build\plugin\playtime_tracker.prx build\pkg\assets\playtime_tracker.prx

Push-Location build\pkg
try {
    $sfo = "sce_sys\param.sfo"
    Remove-Item $sfo -ErrorAction SilentlyContinue
    Invoke-Checked "$tools\PkgTool.Core.exe" @("sfo_new", $sfo)
    $entries = @(
        @("APP_TYPE", "Integer", "4", "1"),
        @("APP_VER", "Utf8", "8", "1.00"),
        @("ATTRIBUTE", "Integer", "4", "0"),
        @("CATEGORY", "Utf8", "4", "gd"),
        @("CONTENT_ID", "Utf8", "48", $contentId),
        @("DOWNLOAD_DATA_SIZE", "Integer", "4", "0"),
        @("SYSTEM_VER", "Integer", "4", "0"),
        @("TITLE", "Utf8", "128", "OrbisPlaytime"),
        @("TITLE_ID", "Utf8", "12", "PLYT00001"),
        @("VERSION", "Utf8", "8", "1.00")
    )
    foreach ($e in $entries) {
        Invoke-Checked "$tools\PkgTool.Core.exe" @(
            "sfo_setentry", $sfo, $e[0], "--type", $e[1], "--maxsize", $e[2], "--value", $e[3]
        )
    }
    Invoke-Checked "$tools\create-gp4.exe" @(
        "-out", "pkg.gp4", "--content-id=$contentId", "--files",
        "eboot.bin sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png sce_module/libc.prx sce_module/libSceFios2.prx assets/playtime_tracker.prx"
    )
    Invoke-Checked "$tools\PkgTool.Core.exe" @("pkg_build", "pkg.gp4", ".")
    Copy-Item "$contentId.pkg" "$Root\dist\$contentId.pkg" -Force
    Copy-Item "$contentId.pkg" "$Root\dist\OrbisPlaytime.pkg" -Force
}
finally {
    Pop-Location
}

$prx = Get-Item build\plugin\playtime_tracker.prx
if ($prx.Length -gt 102400) {
    throw "PRX is $($prx.Length) bytes, over the 100 KiB hard limit."
}

Write-Host ""
Write-Host ("PRX: {0:N0} bytes ({1:N1} KiB), hard limit 102,400 bytes" -f $prx.Length, ($prx.Length / 1024.0))
Write-Host "Built:"
Get-ChildItem build\plugin\playtime_tracker.prx, build\viewer\eboot.bin, dist\*.pkg |
    Select-Object Name, Length | Format-Table -AutoSize

