# Downloads what requirements.txt lists into this folder. Start it with setup.bat.
#   setup.bat           download what is missing
#   setup.bat -Force    delete and download again, also when a package is already there
param(
    [string]$Root = $PSScriptRoot,
    [switch]$Force
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'   # the progress bar makes downloads many times slower in PowerShell 5
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

# Where each package comes from ({0} = version) and where it goes.
#   inner = top folder inside the zip, probe = a file that proves the package is in place
$packages = @{
    raylib = @{
        url   = 'https://github.com/raysan5/raylib/releases/download/{0}/raylib-{0}_win64_mingw-w64.zip'
        inner = 'raylib-{0}_win64_mingw-w64'
        dest  = 'external\raylib'
        probe = 'lib\libraylib.a'
    }
    w64devkit = @{
        url   = 'https://github.com/skeeto/w64devkit/releases/download/v{0}/w64devkit-{0}.zip'
        inner = 'w64devkit'
        dest  = 'tools\w64devkit'
        probe = 'bin\g++.exe'
    }
}

# The version that is in the folder now, or '' when it cannot be told.
function Get-InstalledVersion([string]$name, [string]$dir) {
    if ($name -eq 'w64devkit') {
        $f = Join-Path $dir 'VERSION.txt'
        if (Test-Path $f) { return (Get-Content $f -TotalCount 1).Trim() }
    }
    if ($name -eq 'raylib') {
        $f = Join-Path $dir 'include\raylib.h'
        if (Test-Path $f) {
            $m = Select-String -Path $f -Pattern '#define\s+RAYLIB_VERSION\s+"([^"]+)"' | Select-Object -First 1
            if ($m) { return $m.Matches[0].Groups[1].Value }
        }
    }
    return ''
}

function Expand-Zip([string]$zip, [string]$to) {
    $tar = Join-Path $env:SystemRoot 'System32\tar.exe'   # much faster than Expand-Archive for thousands of files
    if (Test-Path $tar) {
        & $tar -xf $zip -C $to
        if ($LASTEXITCODE -ne 0) { throw "tar could not unpack $zip" }
    } else {
        Expand-Archive -Path $zip -DestinationPath $to -Force
    }
}

$reqFile = Join-Path $PSScriptRoot 'requirements.txt'
if (-not (Test-Path $reqFile)) { throw "requirements.txt is missing next to setup.ps1" }
if (-not (Test-Path $Root)) { New-Item -ItemType Directory -Force $Root | Out-Null }
$Root = (Resolve-Path $Root).Path
$tmp = Join-Path $Root '.setup-tmp'

Write-Host "AERODROME setup in $Root"
foreach ($line in Get-Content $reqFile) {
    $line = $line.Trim()
    if ($line -eq '' -or $line.StartsWith('#')) { continue }
    $part = $line -split '\s+'
    if ($part.Count -lt 3) { throw "requirements.txt: cannot read the line '$line' (name, version, sha256 expected)" }
    $name = $part[0]; $version = $part[1]; $sha = $part[2].ToLower()
    if (-not $packages.ContainsKey($name)) { throw "requirements.txt: setup.ps1 does not know where to get '$name'" }
    $p = $packages[$name]
    $dest = Join-Path $Root $p.dest

    if ((Test-Path (Join-Path $dest $p.probe)) -and -not $Force) {
        $have = Get-InstalledVersion $name $dest
        if ($have -eq $version) {
            Write-Host ("  {0,-10} {1,-8} already in {2}" -f $name, $version, $p.dest)
        } else {
            Write-Host ("  {0,-10} {1,-8} WANTED, but {2} holds version '{3}'. Run: setup.bat -Force" -f $name, $version, $p.dest, $have) -ForegroundColor Yellow
        }
        continue
    }

    $url = $p.url -f $version
    $zip = Join-Path $tmp "$name-$version.zip"
    New-Item -ItemType Directory -Force $tmp | Out-Null
    Write-Host ("  {0,-10} {1,-8} downloading {2}" -f $name, $version, $url)
    Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing

    $got = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
    if ($got -ne $sha) {
        Remove-Item $zip -Force
        throw "$name ${version}: the download does not match requirements.txt (sha256 $got, expected $sha). Nothing was installed."
    }

    Write-Host ("  {0,-10} {1,-8} unpacking to {2}" -f $name, $version, $p.dest)
    $out = Join-Path $tmp "$name-unpacked"
    if (Test-Path $out) { Remove-Item $out -Recurse -Force }
    New-Item -ItemType Directory -Force $out | Out-Null
    Expand-Zip $zip $out
    $inner = Join-Path $out ($p.inner -f $version)
    if (-not (Test-Path (Join-Path $inner $p.probe))) { throw "$name ${version}: $($p.probe) is not in the archive" }

    if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
    New-Item -ItemType Directory -Force (Split-Path $dest -Parent) | Out-Null
    Move-Item $inner $dest
}
if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }

# Say what is there now, so a problem shows here and not as a strange compiler error later.
$gxx = Join-Path $Root 'tools\w64devkit\bin\g++.exe'
if (-not (Test-Path $gxx)) { throw "tools\w64devkit\bin\g++.exe is still missing" }
Write-Host ""
Write-Host ("Compiler : " + (& $gxx --version | Select-Object -First 1))
if (Test-Path 'C:\msys64\ucrt64\bin\g++.exe') {
    Write-Host ("Debug    : MSYS2 found, build_debug.bat uses " + (& 'C:\msys64\ucrt64\bin\g++.exe' --version | Select-Object -First 1))
} else {
    Write-Host "Debug    : no MSYS2 in C:\msys64, build_debug.bat uses the compiler above"
}
Write-Host ""
Write-Host "Ready. Next:"
Write-Host "  build.bat          makes bin\Aerodrome.exe (the game)"
Write-Host "  build_debug.bat    makes bin\Aerodrome_debug.exe (for the debugger; F5 in VS Code does this)"
