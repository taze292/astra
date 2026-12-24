param(
    [switch]$Test,
    [string]$Configuration = 'Release',
    [string]$BuildFolder = "$PSScriptRoot/Build",
    [string]$LuauFolder = ''
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/Developer Tools/FindCMake.ps1"
$CMake = Find-CMake
$BuildFolder = [IO.Path]::GetFullPath($BuildFolder).TrimEnd('\', '/')

$Cache = "$BuildFolder/CMakeCache.txt"
if (Test-Path -LiteralPath $Cache) {
    $OldFolder = (Select-String -LiteralPath $Cache -Pattern '^CMAKE_CACHEFILE_DIR:INTERNAL=(.*)$').Matches[0].Groups[1].Value
    if ([IO.Path]::GetFullPath($OldFolder) -ne $BuildFolder) {
        throw "$BuildFolder was made for a project in another place ($OldFolder). Delete it and try again."
    }
}

$Arguments = @('-S', $PSScriptRoot, '-B', $BuildFolder, '-T', 'ClangCL', '-A', 'x64')
if ($LuauFolder) { $Arguments += "-DASTRA_LUAU_DIR=$LuauFolder" }
& $CMake @Arguments
if ($LASTEXITCODE) { throw 'Preparing the build failed. The message above says why.' }

& $CMake --build $BuildFolder --config $Configuration --parallel -- /p:UseMultiToolTask=true /p:EnforceProcessCountAcrossBuilds=true
if ($LASTEXITCODE) { throw 'The build failed. The first error above is usually the important one.' }

if ($Test) {
    $CTest = Join-Path (Split-Path $CMake) 'ctest.exe'
    & $CTest --test-dir $BuildFolder -C $Configuration --output-on-failure --parallel 8
    if ($LASTEXITCODE) { throw 'Some tests failed.' }
}
