param([string]$Python = 'python')
$ErrorActionPreference = 'Stop'
$Project = (Resolve-Path "$PSScriptRoot/../..").Path
. "$Project/Developer Tools/FindCMake.ps1"
$CMake = Find-CMake

$VersionLine = Select-String -LiteralPath "$Project/CMakeLists.txt" -Pattern 'project\(AstraDecompiler VERSION ([\d.]+)'
$Version = $VersionLine.Matches[0].Groups[1].Value

$Build = "$Project/Artifacts/ReleaseBuild"
& $CMake -S $Project -B $Build -T ClangCL -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DASTRA_BUILD_TESTS=OFF | Out-Null
if ($LASTEXITCODE) { throw 'Preparing the build failed.' }
& $CMake --build $Build --config Release --target astra --parallel | Out-Null
if ($LASTEXITCODE) { throw 'The build failed.' }

$Output = "$Project/Artifacts/Releases/v$Version"
$Package = "$Output/Package"
if (Test-Path -LiteralPath $Package) { Remove-Item -LiteralPath $Package -Recurse -Force }
New-Item -ItemType Directory -Path $Package -Force | Out-Null

Copy-Item -LiteralPath "$Build/Release/astra.exe" -Destination $Package
Copy-Item -LiteralPath "$Project/Roblox Scripts/AstraTools.ps1" -Destination $Package
Copy-Item -LiteralPath "$Project/Third Party/Mimalloc/LICENSE" -Destination "$Package/Mimalloc License.txt"
& $Python -I "$PSScriptRoot/MinifyLuau.py" "$Project/Roblox Scripts/Decompile.luau" -o "$Package/Decompile.luau"
if ($LASTEXITCODE) { throw 'Shrinking Decompile.luau failed.' }

[IO.File]::WriteAllText("$Package/Start.bat", "@echo off`r`n`"%~dp0astra.exe`" --serve --own-window || pause`r`n")
[IO.File]::WriteAllText("$Package/Tools.bat",
    "@echo off`r`npowershell -NoProfile -ExecutionPolicy Bypass -File `"%~dp0AstraTools.ps1`"`r`n")

$Archive = "$Output/Astra-v$Version.zip"
Compress-Archive -Path "$Package/*" -DestinationPath $Archive -Force
Write-Output $Archive
