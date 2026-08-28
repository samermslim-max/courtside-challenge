param([switch]$Clean, [switch]$Package)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$tools = Join-Path $root '.tools\w64devkit'
$archive = Join-Path $env:TEMP 'basketball-w64devkit.exe'

if (-not (Test-Path -LiteralPath (Join-Path $tools 'bin\g++.exe'))) {
    Write-Host 'Downloading the repository-local C++ toolchain...'
    $release = Invoke-RestMethod 'https://api.github.com/repos/skeeto/w64devkit/releases/latest'
    $asset = $release.assets | Where-Object { $_.name -match '^w64devkit-x64-.*\.exe$' } | Select-Object -First 1
    if (-not $asset) { throw 'Could not locate the x64 w64devkit release.' }
    # curl handles GitHub's redirects and interrupted large downloads more reliably
    # than Windows PowerShell's legacy Invoke-WebRequest implementation.
    $mirrorUrl = "https://sourceforge.net/projects/w64devkit.mirror/files/$($release.tag_name)/$($asset.name)/download"
    & curl.exe -L --fail --retry 5 --retry-delay 2 -C - -o $archive $mirrorUrl
    if ($LASTEXITCODE -ne 0) { throw 'Toolchain download failed.' }
    New-Item -ItemType Directory -Force -Path (Split-Path $tools) | Out-Null
    & $archive "-o$(Split-Path $tools)" -y | Out-Null
    $extracted = Get-ChildItem -LiteralPath (Split-Path $tools) -Directory | Where-Object Name -like 'w64devkit*' | Select-Object -First 1
    if ($extracted.FullName -ne $tools) { Move-Item -LiteralPath $extracted.FullName -Destination $tools }
}

$cmake = Join-Path $tools 'bin\cmake.exe'
$env:PATH = "$(Join-Path $tools 'bin');$env:PATH"
if ($Clean -and (Test-Path -LiteralPath (Join-Path $root 'build'))) {
    Remove-Item -LiteralPath (Join-Path $root 'build') -Recurse -Force
}

& $cmake -S $root -B (Join-Path $root 'build') -G 'Ninja' -DCMAKE_BUILD_TYPE=Release "-DCMAKE_MAKE_PROGRAM=$(Join-Path $tools 'bin\ninja.exe')" "-DCMAKE_C_COMPILER=$(Join-Path $tools 'bin\gcc.exe')" "-DCMAKE_CXX_COMPILER=$(Join-Path $tools 'bin\g++.exe')"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $cmake --build (Join-Path $root 'build') --config Release --target raylib game_tests --parallel
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Link the game directly. This avoids a cmd.exe/Ninja quoting deadlock when the
# project path contains spaces (as it does in the default workspace location).
$compiler = Join-Path $tools 'bin\g++.exe'
$buildDir = Join-Path $root 'build'
$gameObject = Join-Path $buildDir 'BasketballGame.main.obj'
$raylibSource = Join-Path $buildDir '_deps\raylib-src\src'
$raylibLibrary = Join-Path $buildDir '_deps\raylib-build\raylib\libraylib.a'
& $compiler -DGRAPHICS_API_OPENGL_33 -DPLATFORM_DESKTOP "-I$(Join-Path $root 'src')" "-I$raylibSource" -O3 -DNDEBUG -std=c++20 -c (Join-Path $root 'src\main.cpp') -o $gameObject
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $compiler -O3 -DNDEBUG -mwindows -static -static-libgcc -static-libstdc++ $gameObject -o (Join-Path $buildDir 'BasketballGame.exe') $raylibLibrary -lopengl32 -lglu32 -lwinmm -lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $root 'build\game_tests.exe')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if ($Package) {
    $dist = Join-Path $root 'dist'
    New-Item -ItemType Directory -Force -Path $dist | Out-Null
    Copy-Item -LiteralPath (Join-Path $root 'build\BasketballGame.exe') -Destination $dist -Force
    Copy-Item -LiteralPath (Join-Path $root 'README.md') -Destination $dist -Force
    Copy-Item -LiteralPath (Join-Path $root 'THIRD_PARTY_LICENSES.md') -Destination $dist -Force
    Write-Host "Packaged game in $dist"
}
