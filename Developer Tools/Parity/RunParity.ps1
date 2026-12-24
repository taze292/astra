param(
    [string]$Tags = 'all',
    [string[]]$Corpus = @(),
    [switch]$SkipLuauTests,
    [string]$Levels = '0,0;0,1;0,2;1,0;1,1;1,2;2,0;2,1;2,2',
    [int]$Jobs = 4,
    [string]$Parity = "$PSScriptRoot/../../Build/Release/AstraParity.exe",
    [string]$LuauFolder = "$PSScriptRoot/../../Luau",
    [string]$CompilerFolder = "$PSScriptRoot/../../Artifacts/Compilers",
    [string]$OutputFolder = "$PSScriptRoot/../../Artifacts/Parity/$(Get-Date -Format 'yyyyMMdd-HHmmss')",
    [switch]$RequirePass
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/LuauVersions.ps1"
$Parity = (Resolve-Path -LiteralPath $Parity).Path
$LuauFolder = (Resolve-Path -LiteralPath $LuauFolder).Path
$CompilerFolder = (Resolve-Path -LiteralPath $CompilerFolder).Path
New-Item -ItemType Directory -Force -Path $OutputFolder, "$CompilerFolder/Tests" | Out-Null
$OutputFolder = (Resolve-Path -LiteralPath $OutputFolder).Path

function New-ParityJob([string]$Tag, [string]$Name, [string]$Scripts, [string]$Compiler) {
    $Folder = "$OutputFolder/$Name/$Tag"
    New-Item -ItemType Directory -Force -Path $Folder | Out-Null
    return @{
        Name = "$Name $Tag"; Tag = $Tag; Corpus = $Name; Folder = $Folder; ExitCode = $null; Seconds = 0
        Program = $Parity; Log = "$Folder/Run.log"
        Arguments = '--compiler', $Compiler, '--corpus', $Scripts, '--out', $Folder, '--tag', $Tag,
            '--levels', $Levels, '--jobs', '3'
    }
}

# Running the tests

$ParityJobs = foreach ($Version in Select-LuauVersions $Tags) {
    $Compiler = "$CompilerFolder/Programs/CompileList-$($Version.tag).exe"
    if (-not (Test-Path -LiteralPath $Compiler)) {
        Write-Warning "There is no compiler for $($Version.tag). Run BuildCompilers.ps1 first."
        continue
    }
    if (-not $SkipLuauTests) {
        $Tests = "$CompilerFolder/Tests/$($Version.tag)"
        if (-not (Test-Path -LiteralPath "$Tests/tests/conformance")) {
            Export-LuauFolders $LuauFolder $Version.commit @('tests/conformance') $Tests
        }
        New-ParityJob $Version.tag 'LuauTests' "$Tests/tests/conformance" $Compiler
    }
    foreach ($Extra in $Corpus) {
        $Scripts = (Resolve-Path -LiteralPath $Extra).Path
        New-ParityJob $Version.tag (Split-Path $Scripts -Leaf) $Scripts $Compiler
    }
}
if (-not $ParityJobs) { throw 'There is nothing to test.' }
Invoke-Jobs @($ParityJobs) $Jobs { param($Job) Write-Host "$($Job.Name) done ($($Job.Seconds) s)" }

# The summary

$Statuses = 'pass', 'mismatch', 'decompile-error', 'recompile-error', 'compare-error', 'not-compilable', 'comments', 'same-text'
$Crashed = 0
$Rows = foreach ($Job in $ParityJobs) {
    if (-not (Test-Path -LiteralPath "$($Job.Folder)/Summary.json")) {
        Write-Warning "AstraParity crashed: $($Job.Name). See $($Job.Log).errors"
        ++$Crashed
        continue
    }
    foreach ($Level in (Get-Content -Raw -LiteralPath "$($Job.Folder)/Summary.json" | ConvertFrom-Json).levels) {
        $Row = [ordered]@{ corpus = $Job.Corpus; tag = $Job.Tag; level = "O$($Level.optimization)D$($Level.debug)" }
        foreach ($Status in $Statuses) { $Row[$Status] = [int]$Level.$Status }
        [pscustomobject]$Row
    }
}
$Rows | Export-Csv -NoTypeInformation -LiteralPath "$OutputFolder/Results.csv"

function Get-Total([string]$Column) { return [int]($Rows | Measure-Object $Column -Sum).Sum }
$Passed = Get-Total 'pass'
$Errors = (Get-Total 'decompile-error') + (Get-Total 'recompile-error') + (Get-Total 'compare-error')
$Different = Get-Total 'mismatch'
$WithComments = Get-Total 'comments'
"passed=$Passed different=$Different errors=$Errors with-comments=$WithComments crashed=$Crashed"
"Table: $OutputFolder/Results.csv"

if ($WithComments -or $Crashed -or ($RequirePass -and ($Different -or $Errors))) { exit 1 }
