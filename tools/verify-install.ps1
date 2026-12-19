<#
.SYNOPSIS
  End-to-end install and consumer verification for quirewise-heif.

.DESCRIPTION
  Builds and installs the public Quirewise AV1 and Quirewise HEVC dependencies
  into an isolated prefix (or reuses an installed dependency prefix), then
  builds quirewise-heif in static-only and shared-only configurations, installs
  each into its own clean prefix, checks SHA256SUMS generation/verification and
  tamper rejection, and builds and runs a minimal consumer that uses only the
  installed public header and CMake package.  The consumer is run in static and
  shared modes; the shared run is repeated without the dependency DLL directory
  to prove the real dynamic dependency.  Nothing outside the work directory is
  written.

  Paths are supplied through parameters; no local source-tree layout is assumed.

.PARAMETER WorkDir
  Scratch directory for builds, install prefixes and logs. Default: a
  "quirewise-heif-install-check" directory under the system temporary
  directory.

.PARAMETER Av1Dir
  Source directory of the Quirewise AV1 dependency (required unless -DepsPrefix
  is given).

.PARAMETER HevcDir
  Source directory of the Quirewise HEVC dependency (required unless
  -DepsPrefix is given).

.PARAMETER DepsPrefix
  Already-installed dependency prefix containing the QuirewiseAv1 and
  quirewise-hevc CMake packages. When given, the dependency build steps are
  skipped.

.PARAMETER CCompiler
  C compiler passed to CMake (default: gcc; pass "" to use the CMake default).

.PARAMETER Generator
  CMake generator (default: Ninja; pass "" to use the CMake default).

.PARAMETER Python
  Python interpreter used for tools/sha256sums.py (default: python).

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify-install.ps1 `
      -WorkDir <work-dir> `
      -Av1Dir <av1-source-dir> -HevcDir <hevc-source-dir>

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify-install.ps1 `
      -WorkDir <work-dir> -DepsPrefix <deps-prefix>
#>
[CmdletBinding()]
param(
    [string]$WorkDir = "",
    [string]$Av1Dir = "",
    [string]$HevcDir = "",
    [string]$DepsPrefix = "",
    [string]$CCompiler = "gcc",
    [string]$Generator = "Ninja",
    [string]$Python = "python"
)

$ErrorActionPreference = "Stop"
[Console]::InputEncoding = [System.Text.UTF8Encoding]::new($false)
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$env:PYTHONUTF8 = "1"
$env:PYTHONIOENCODING = "utf-8"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if (-not $WorkDir) {
    $WorkDir = Join-Path ([System.IO.Path]::GetTempPath()) "quirewise-heif-install-check"
}
$WorkDir = [System.IO.Path]::GetFullPath($WorkDir)
$LogsDir = Join-Path $WorkDir "logs"
$LogFile = Join-Path $LogsDir "verify-install.log"
New-Item -ItemType Directory -Force -Path $LogsDir | Out-Null
if (Test-Path $LogFile) { Remove-Item -Force $LogFile }

$script:Step = 0
function Write-Log([string]$Message) {
    $line = $Message
    Add-Content -Path $LogFile -Value $line -Encoding UTF8
    Write-Host $line
}

function Invoke-Checked {
    param([string]$Name, [string]$Exe, [string[]]$Arguments, [string]$LogName)
    $script:Step += 1
    $logPath = Join-Path $LogsDir $LogName
    & $Exe @Arguments *> $logPath
    $code = $LASTEXITCODE
    Write-Log ("[{0:d2}] {1}: exit {2} ({3})" -f $script:Step, $Name, $code, $LogName)
    if ($code -ne 0) {
        Write-Host ("FAILED: {0} (exit {1}); see {2}" -f $Name, $code, $logPath)
        throw ("step failed: {0}" -f $Name)
    }
}

function Invoke-ExpectFailure {
    param([string]$Name, [string]$Exe, [string[]]$Arguments, [string]$LogName)
    $script:Step += 1
    $logPath = Join-Path $LogsDir $LogName
    & $Exe @Arguments *> $logPath
    $code = $LASTEXITCODE
    Write-Log ("[{0:d2}] {1}: exit {2} (expected failure; {3})" -f $script:Step, $Name, $code, $LogName)
    if ($code -eq 0) {
        Write-Host ("FAILED: {0} unexpectedly succeeded; see {1}" -f $Name, $logPath)
        throw ("expected failure step succeeded: {0}" -f $Name)
    }
    return $code
}

function Get-CMakeConfigureArgs([string]$Source, [string]$Build, [string]$PrefixPath, [string[]]$Extra) {
    $list = @("-S", $Source, "-B", $Build, "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_PREFIX_PATH=$PrefixPath")
    if ($Generator) { $list += @("-G", $Generator) }
    if ($CCompiler) { $list += "-DCMAKE_C_COMPILER=$CCompiler" }
    if ($Extra) { $list += $Extra }
    return $list
}

function Get-RegularFiles([string]$Root) {
    return @(Get-ChildItem -LiteralPath $Root -Recurse -File | ForEach-Object {
        $_.FullName.Substring($Root.Length + 1).Replace("\", "/")
    })
}

try {
    $DepsBuild = Join-Path $WorkDir "deps-build"
    $BuildStatic = Join-Path $WorkDir "build-static"
    $BuildShared = Join-Path $WorkDir "build-shared"
    $PrefixStatic = Join-Path $WorkDir "prefix-static"
    $PrefixShared = Join-Path $WorkDir "prefix-shared"

    $script:Step += 1
    Write-Log ("[{0:d2}] environment: repo={1}; work={2}; compiler={3}; generator={4}" -f $script:Step, $RepoRoot, $WorkDir, $CCompiler, $Generator)
    Write-Log ("     cmake={0}; python={1}" -f ((Get-Command cmake -ErrorAction SilentlyContinue).Source), ((Get-Command $Python -ErrorAction SilentlyContinue).Source))

    $buildDeps = $true
    $Deps = Join-Path $WorkDir "deps"
    if ($DepsPrefix) {
        $Deps = (Resolve-Path -LiteralPath $DepsPrefix).Path
        $buildDeps = $false
        $depConfigs = @(
            (Join-Path $Deps "lib\cmake\QuirewiseAv1\QuirewiseAv1Config.cmake"),
            (Join-Path $Deps "lib\cmake\quirewise-hevc\quirewise-hevc-config.cmake")
        )
        foreach ($cfg in $depConfigs) {
            if (-not (Test-Path -LiteralPath $cfg)) { throw ("dependency prefix is missing {0}" -f $cfg) }
        }
        Write-Log ("[{0:d2}] using installed dependency prefix: {1}" -f (++$script:Step), $Deps)
    } else {
        if (-not $Av1Dir -or -not $HevcDir) {
            throw "provide -Av1Dir and -HevcDir (source directories of the dependencies), or -DepsPrefix for an installed dependency prefix"
        }
        $Av1Dir = (Resolve-Path -LiteralPath $Av1Dir).Path
        $HevcDir = (Resolve-Path -LiteralPath $HevcDir).Path
        foreach ($dir in @($Av1Dir, $HevcDir)) {
            if (-not (Test-Path -LiteralPath (Join-Path $dir "CMakeLists.txt"))) {
                throw ("dependency source directory has no CMakeLists.txt: {0}" -f $dir)
            }
        }
        Write-Log ("[{0:d2}] dependency sources: AV1={1}; HEVC={2}" -f (++$script:Step), $Av1Dir, $HevcDir)
    }

    foreach ($dir in @($DepsBuild, $PrefixStatic, $PrefixShared, $BuildStatic, $BuildShared)) {
        if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir }
    }
    if ($buildDeps) {
        if (Test-Path -LiteralPath $Deps) { Remove-Item -Recurse -Force -LiteralPath $Deps }
    }

    # ---- dependencies: build and install AV1 + HEVC into one prefix ----
    if ($buildDeps) {
        $av1Build = Join-Path $DepsBuild "av1"
        Invoke-Checked "av1 configure" "cmake" (Get-CMakeConfigureArgs $Av1Dir $av1Build $Deps @("-DBUILD_TESTING=OFF")) "amalg-01-av1-configure.log"
        Invoke-Checked "av1 build" "cmake" @("--build", $av1Build) "amalg-02-av1-build.log"
        Invoke-Checked "av1 install" "cmake" @("--install", $av1Build, "--prefix", $Deps) "amalg-03-av1-install.log"
        $hevcBuild = Join-Path $DepsBuild "hevc"
        Invoke-Checked "hevc configure" "cmake" (Get-CMakeConfigureArgs $HevcDir $hevcBuild $Deps @("-DBUILD_TESTING=OFF")) "amalg-04-hevc-configure.log"
        Invoke-Checked "hevc build" "cmake" @("--build", $hevcBuild) "amalg-05-hevc-build.log"
        Invoke-Checked "hevc install" "cmake" @("--install", $hevcBuild, "--prefix", $Deps) "amalg-06-hevc-install.log"
    }

    # ---- quirewise-heif static-only and shared-only builds ----
    Invoke-Checked "heif static configure" "cmake" (Get-CMakeConfigureArgs $RepoRoot $BuildStatic $Deps @("-DBUILD_TESTING=OFF", "-DQUIREWISE_HEIF_BUILD_EXAMPLES=OFF", "-DQUIREWISE_HEIF_BUILD_SHARED=OFF", "-DQUIREWISE_HEIF_WARNINGS_AS_ERRORS=ON")) "amalg-07-heif-static-configure.log"
    Invoke-Checked "heif static build" "cmake" @("--build", $BuildStatic) "amalg-08-heif-static-build.log"
    Invoke-Checked "heif static install" "cmake" @("--install", $BuildStatic, "--prefix", $PrefixStatic) "amalg-09-heif-static-install.log"

    Invoke-Checked "heif shared configure" "cmake" (Get-CMakeConfigureArgs $RepoRoot $BuildShared $Deps @("-DBUILD_TESTING=OFF", "-DQUIREWISE_HEIF_BUILD_EXAMPLES=OFF", "-DQUIREWISE_HEIF_BUILD_STATIC=OFF", "-DQUIREWISE_HEIF_WARNINGS_AS_ERRORS=ON")) "amalg-10-heif-shared-configure.log"
    Invoke-Checked "heif shared build" "cmake" @("--build", $BuildShared) "amalg-11-heif-shared-build.log"
    Invoke-Checked "heif shared install" "cmake" @("--install", $BuildShared, "--prefix", $PrefixShared) "amalg-12-heif-shared-install.log"

    # ---- installed prefix contents ----
    $staticFiles = Get-RegularFiles $PrefixStatic
    $sharedFiles = Get-RegularFiles $PrefixShared
    $staticList = ($staticFiles -join ",")
    $sharedList = ($sharedFiles -join ",")
    Write-Log ("[{0:d2}] static prefix files ({1}): {2}" -f (++$script:Step), $staticFiles.Count, $staticList)
    Write-Log ("[{0:d2}] shared prefix files ({1}): {2}" -f (++$script:Step), $sharedFiles.Count, $sharedList)
    if ($staticList -match "\.(dll|so)$" -or $staticList -match "lib/libquirewise_heif\.(dll|so)") { throw "static prefix contains a shared library" }
    if ($sharedList -match "\.a$|\.lib$" -and $sharedList -match "heif_static") { throw "shared prefix contains the static heif library" }
    foreach ($list in @($staticFiles, $sharedFiles)) {
        $headers = @($list | Where-Object { $_ -like "include/*" })
        if ($headers.Count -ne 1 -or $headers[0] -ne "include/quirewise/heif/heif.h") {
            throw ("installed headers are not exactly the public header: {0}" -f ($headers -join ","))
        }
        if ($list -match "(^|/)src/|internal|private") { throw "installed tree contains internal paths" }
    }

    # ---- SHA256SUMS generation, verification and tamper rejection ----
    Invoke-Checked "static checksums generate" $Python @((Join-Path $RepoRoot "tools\sha256sums.py"), "generate", $PrefixStatic) "amalg-13-static-sums-generate.log"
    Invoke-Checked "static checksums verify" $Python @((Join-Path $RepoRoot "tools\sha256sums.py"), "verify", $PrefixStatic) "amalg-14-static-sums-verify.log"
    Invoke-Checked "shared checksums generate" $Python @((Join-Path $RepoRoot "tools\sha256sums.py"), "generate", $PrefixShared) "amalg-15-shared-sums-generate.log"
    Invoke-Checked "shared checksums verify" $Python @((Join-Path $RepoRoot "tools\sha256sums.py"), "verify", $PrefixShared) "amalg-16-shared-sums-verify.log"
    $tamper = Join-Path $WorkDir "prefix-tamper"
    if (Test-Path -LiteralPath $tamper) { Remove-Item -Recurse -Force -LiteralPath $tamper }
    Copy-Item -Recurse -Force -LiteralPath $PrefixStatic -Destination $tamper
    Add-Content -Path (Join-Path $tamper "include\quirewise\heif\heif.h") -Value "/* tampered */" -Encoding UTF8
    $tamperCode = Invoke-ExpectFailure "tampered prefix rejected" $Python @((Join-Path $RepoRoot "tools\sha256sums.py"), "verify", $tamper) "amalg-17-tamper-reject.log"
    if ($tamperCode -ne 1) { throw ("tamper verify should exit 1, got {0}" -f $tamperCode) }

    # ---- fixture manifest (when present) ----
    $fixtureDir = Join-Path $RepoRoot "tests\data"
    if (Test-Path -LiteralPath (Join-Path $fixtureDir "SHA256SUMS")) {
        Invoke-Checked "fixture checksums verify" $Python @((Join-Path $RepoRoot "tools\sha256sums.py"), "verify", $fixtureDir) "amalg-18-fixtures-verify.log"
    } else {
        Write-Log ("[{0:d2}] fixture manifest not present; skipped" -f (++$script:Step))
    }

    # ---- consumers: only installed public header + CMake package ----
    $fixtureAvif = Join-Path $RepoRoot "tests\data\known\avif_plain_32x24.avif"
    $fixtureHeic = Join-Path $RepoRoot "tests\data\known\heic_intra_32x24.heic"
    $consumerSrc = Join-Path $RepoRoot "tests\consumer"

    $consumerStatic = Join-Path $WorkDir "consumer-static"
    Invoke-Checked "consumer static configure" "cmake" (Get-CMakeConfigureArgs $consumerSrc $consumerStatic "$PrefixStatic;$Deps" @("-DQWHEIF_CONSUMER_TARGET=Quirewise::HeifStatic", "-DQWHEIF_CONSUMER_MODE=static")) "amalg-19-consumer-static-configure.log"
    Invoke-Checked "consumer static build" "cmake" @("--build", $consumerStatic) "amalg-20-consumer-static-build.log"
    $staticExe = Join-Path $consumerStatic "qwheif_consumer.exe"
    if (-not (Test-Path -LiteralPath $staticExe)) { $staticExe = Join-Path $consumerStatic "qwheif_consumer" }
    $savedPath = $env:PATH
    try {
        $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
        Invoke-Checked "consumer static run (system PATH only)" $staticExe @($fixtureAvif, $fixtureHeic) "amalg-21-consumer-static-run.log"
    } finally {
        $env:PATH = $savedPath
    }

    $consumerShared = Join-Path $WorkDir "consumer-shared"
    Invoke-Checked "consumer shared configure" "cmake" (Get-CMakeConfigureArgs $consumerSrc $consumerShared "$PrefixShared;$Deps" @("-DQWHEIF_CONSUMER_TARGET=Quirewise::Heif", "-DQWHEIF_CONSUMER_MODE=shared")) "amalg-22-consumer-shared-configure.log"
    Invoke-Checked "consumer shared build" "cmake" @("--build", $consumerShared) "amalg-23-consumer-shared-build.log"
    $sharedExe = Join-Path $consumerShared "qwheif_consumer.exe"
    if (-not (Test-Path -LiteralPath $sharedExe)) { $sharedExe = Join-Path $consumerShared "qwheif_consumer" }
    try {
        $env:PATH = "$PrefixShared\bin;$Deps\bin;$env:SystemRoot\System32;$env:SystemRoot"
        Invoke-Checked "consumer shared run" $sharedExe @($fixtureAvif, $fixtureHeic) "amalg-24-consumer-shared-run.log"
        $env:PATH = "$PrefixShared\bin;$env:SystemRoot\System32;$env:SystemRoot"
        $missingCode = Invoke-ExpectFailure "shared consumer without dependency DLLs fails" $sharedExe @($fixtureAvif, $fixtureHeic) "amalg-25-consumer-shared-missing-deps.log"
        Write-Log ("[{0:d2}] shared consumer without dependency DLLs exit code 0x{1:X8}" -f (++$script:Step), ($missingCode -band 0xFFFFFFFF))
    } finally {
        $env:PATH = $savedPath
    }

    # ---- binary dependency inspection (when objdump is available) ----
    $objdump = Get-Command objdump -ErrorAction SilentlyContinue
    if ($objdump) {
        $inspectLog = Join-Path $LogsDir "amalg-26-imports-objdump.log"
        $lines = @()
        foreach ($bin in @($staticExe, $sharedExe, (Join-Path $PrefixShared "bin\libquirewise_heif.dll"))) {
            if (Test-Path -LiteralPath $bin) {
                $lines += "=== $bin"
                $lines += (& $objdump.Source -p $bin 2>&1 | Select-String -Pattern "DLL Name|^\s+[0-9a-f]+\s+[0-9a-f]+\s+" | ForEach-Object { $_.Line })
            }
        }
        $lines | Set-Content -Path $inspectLog -Encoding UTF8
        $staticImports = (& $objdump.Source -p $staticExe 2>&1 | Select-String -Pattern "DLL Name" | ForEach-Object { $_.Line.Trim() })
        $sharedImports = (& $objdump.Source -p $sharedExe 2>&1 | Select-String -Pattern "DLL Name" | ForEach-Object { $_.Line.Trim() })
        $heifDll = Join-Path $PrefixShared "bin\libquirewise_heif.dll"
        if (-not (Test-Path -LiteralPath $heifDll)) { $heifDll = Join-Path $PrefixShared "bin\quirewise_heif.dll" }
        $heifDllImports = @()
        if (Test-Path -LiteralPath $heifDll) {
            $heifDllImports = @(& $objdump.Source -p $heifDll 2>&1 | Select-String -Pattern "DLL Name" | ForEach-Object { $_.Line.Trim() })
        }
        Write-Log ("[{0:d2}] static consumer imports: {1}" -f (++$script:Step), ($staticImports -join "; "))
        Write-Log ("[{0:d2}] shared consumer imports: {1}" -f (++$script:Step), ($sharedImports -join "; "))
        Write-Log ("[{0:d2}] heif DLL imports: {1}" -f (++$script:Step), ($heifDllImports -join "; "))
        if ($staticImports -match "quirewise") { throw "static consumer unexpectedly imports a Quirewise DLL" }
        if (-not ($sharedImports -match "libquirewise_heif\.dll|quirewise_heif\.dll")) { throw "shared consumer does not import quirewise_heif DLL" }
        if (-not ($heifDllImports -match "libquirewise-av1\.dll|quirewise-av1\.dll")) { throw "heif DLL does not import libquirewise-av1.dll" }
        if (-not ($heifDllImports -match "libquirewise_hevc\.dll|quirewise_hevc\.dll")) { throw "heif DLL does not import the quirewise_hevc DLL" }
    } else {
        Write-Log ("[{0:d2}] objdump not available; import inspection skipped" -f (++$script:Step))
    }

    $script:Step += 1
    Write-Log ("[{0:d2}] verify-install: OK" -f $script:Step)
    exit 0
} catch {
    Write-Log ("verify-install: FAILED: {0}" -f $_.Exception.Message)
    Write-Host ("verify-install: FAILED: {0}" -f $_.Exception.Message)
    exit 1
}
