param(
    [string]$Tags = 'all',
    [int]$Jobs = 6,
    [string]$LuauFolder = "$PSScriptRoot/../../Luau",
    [string]$OutputFolder = "$PSScriptRoot/../../Artifacts/Compilers",
    [string]$Compiler = '',
    [switch]$Force,
    [switch]$KeepSources
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/LuauVersions.ps1"
$LuauFolder = (Resolve-Path -LiteralPath $LuauFolder).Path
New-Item -ItemType Directory -Force -Path "$OutputFolder/Programs", "$OutputFolder/Sources", "$OutputFolder/Logs" | Out-Null
$OutputFolder = (Resolve-Path -LiteralPath $OutputFolder).Path
$Libraries = 'Common', 'Ast', 'Compiler', 'Bytecode'

# Helpers

function Find-ClangCl {
    $VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $VsWhere) {
        foreach ($Folder in & $VsWhere -latest -prerelease -products * -property installationPath) {
            $Path = Join-Path $Folder 'VC\Tools\Llvm\x64\bin\clang-cl.exe'
            if (Test-Path -LiteralPath $Path) { return $Path }
        }
    }
    return (Get-Command clang-cl).Source
}

function Get-MissingFlags([string[]]$SourceFiles, [string]$Commit) {
    $Text = ($SourceFiles | ForEach-Object { Get-Content -Raw -LiteralPath $_ }) -join "`n"
    $Pattern = 'LUAU_(DYNAMIC_)?FAST(FLAG|INT)'
    $Used = [regex]::Matches($Text, "\b$Pattern\((\w+)\)") | ForEach-Object { $_.Groups[3].Value } | Sort-Object -Unique
    $Defined = [regex]::Matches($Text, "\b${Pattern}VARIABLE\((\w+)") | ForEach-Object { $_.Groups[3].Value }
    foreach ($Flag in $Used | Where-Object { $Defined -notcontains $_ }) {
        & git -C $LuauFolder grep -h -E "${Pattern}VARIABLE\($Flag[,)]" $Commit -- '*.cpp' | Select-Object -First 1
    }
}

function New-BuildJob($Version) {
    $Sources = "$OutputFolder/Sources/$($Version.tag)"
    $Program = "$OutputFolder/Programs/CompileList-$($Version.tag).exe"
    if (Test-Path -LiteralPath $Sources) { Remove-Item -Recurse -Force -LiteralPath $Sources }
    if (Test-Path -LiteralPath $Program) { Remove-Item -LiteralPath $Program }
    $Folders = $Libraries | Where-Object { & git -C $LuauFolder ls-tree --name-only $Version.commit -- $_ }
    Export-LuauFolders $LuauFolder $Version.commit $Folders $Sources

    $Files = @($Folders | ForEach-Object { "$Sources/$_/src" } | Where-Object { Test-Path -LiteralPath $_ } |
        ForEach-Object { Get-ChildItem -LiteralPath $_ -Filter *.cpp } | ForEach-Object { $_.FullName })
    $Flags = @(Get-MissingFlags $Files $Version.commit)
    if ($Flags.Count) {
        @('#include "Luau/Common.h"') + $Flags | Set-Content -LiteralPath "$Sources/MissingFlags.cpp" -Encoding ascii
        $Files += "$Sources/MissingFlags.cpp"
    }
    $Includes = $Folders | ForEach-Object { "-I$Sources/$_/include" }
    return @{
        Name = $Version.tag; Version = $Version; Sources = $Sources; ExitCode = $null; Seconds = 0
        Program = $Compiler; Log = "$OutputFolder/Logs/$($Version.tag).log"; Output = $Program
        Arguments = @('/nologo', '/std:c++17', '/EHsc', '/O1', '/DNDEBUG', '/w') + $Includes +
            @("$PSScriptRoot/CompileList.cpp") + $Files + @("/Fo$Sources/", "/Fe$Program")
    }
}

# Building

if (-not $Compiler) { $Compiler = Find-ClangCl }
$Results = New-Object System.Collections.ArrayList
$BuildJobs = foreach ($Version in Select-LuauVersions $Tags) {
    if (-not $Force -and (Test-Path -LiteralPath "$OutputFolder/Programs/CompileList-$($Version.tag).exe")) {
        $null = $Results.Add([pscustomobject]@{ tag = $Version.tag; status = 'already there'; seconds = 0 })
        continue
    }
    New-BuildJob $Version
}
if ($BuildJobs) {
    Invoke-Jobs @($BuildJobs) $Jobs {
        param($Job)
        $Status = if ($Job.ExitCode -eq 0) { 'ok' } else { 'failed' }
        $null = $Results.Add([pscustomobject]@{ tag = $Job.Name; status = $Status; seconds = $Job.Seconds })
        Write-Host "$($Job.Name) $Status ($($Job.Seconds) s)"
        if ($Status -eq 'ok' -and -not $KeepSources) { Remove-Item -Recurse -Force -LiteralPath $Job.Sources }
    }
}
$Results | Export-Csv -NoTypeInformation -LiteralPath "$OutputFolder/Build.csv"
$Failed = @($Results | Where-Object status -eq 'failed')
"$($Results.Count - $Failed.Count) of $($Results.Count) releases worked. Logs are in $OutputFolder/Logs."
if ($Failed.Count) { exit 1 }
