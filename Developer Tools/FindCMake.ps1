function Find-CMake {
    $Command = Get-Command cmake -ErrorAction SilentlyContinue
    if ($Command) { return $Command.Source }

    $VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $VsWhere) {
        foreach ($Folder in & $VsWhere -latest -prerelease -products * -property installationPath) {
            $Path = Join-Path $Folder 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
            if (Test-Path -LiteralPath $Path) { return $Path }
        }
    }
    throw 'CMake was not found. Install "C++ CMake tools for Windows" with the Visual Studio Installer.'
}
