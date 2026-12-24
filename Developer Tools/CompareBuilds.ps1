param(
    [Parameter(Mandatory)][string[]]$Inputs,
    [Parameter(Mandatory)][string]$OldBuild,
    [string]$NewBuild = "$PSScriptRoot/../Build/Release",
    [string]$OutputFolder = "$PSScriptRoot/../Artifacts/CompareBuilds",
    [ValidateRange(5, 100000)][int]$Runs = 100,
    [switch]$RequireSame
)
$ErrorActionPreference = 'Stop'
$OldBuild = (Resolve-Path -LiteralPath $OldBuild).Path
$NewBuild = (Resolve-Path -LiteralPath $NewBuild).Path
New-Item -ItemType Directory -Force -Path $OutputFolder | Out-Null
$OutputFolder = (Resolve-Path -LiteralPath $OutputFolder).Path

function Invoke-Program([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE) { throw "$Program $Arguments failed" }
}

function Measure-Build([string]$Build, [string]$File) {
    $Table = Join-Path $OutputFolder 'Benchmark.csv'
    $Process = Start-Process -FilePath "$Build/AstraBenchmark.exe" -ArgumentList "`"$File`"", $Runs `
        -NoNewWindow -PassThru -RedirectStandardOutput $Table
    $null = $Process.Handle
    $Memory = 0
    while (-not $Process.HasExited) {
        $Process.Refresh()
        $Memory = [Math]::Max($Memory, $Process.PeakWorkingSet64)
        Start-Sleep -Milliseconds 10
    }
    $Process.WaitForExit()
    if ($Process.ExitCode) { throw "The benchmark failed: $File" }
    $Result = Import-Csv -LiteralPath $Table
    return @{ Milliseconds = [double]$Result.median_ms; Megabytes = [Math]::Round($Memory / 1MB, 1) }
}

function Compare-File([string]$Name, [string]$File) {
    $OldOutput = Join-Path $OutputFolder "$Name.Old.luau"
    $NewOutput = Join-Path $OutputFolder "$Name.New.luau"
    Invoke-Program "$OldBuild/astra.exe" @($File, '--no-header', '-o', $OldOutput)
    Invoke-Program "$NewBuild/astra.exe" @($File, '--no-header', '-o', $NewOutput)
    $IsSame = (Get-FileHash -LiteralPath $OldOutput).Hash -eq (Get-FileHash -LiteralPath $NewOutput).Hash
    if ($RequireSame -and -not $IsSame) { throw "The output is different: $NewOutput" }

    $Old = Measure-Build $OldBuild $File
    $New = Measure-Build $NewBuild $File
    return [pscustomobject][ordered]@{
        File = $Name; SameOutput = $IsSame
        OldMs = $Old.Milliseconds; NewMs = $New.Milliseconds
        TimesFaster = [Math]::Round($Old.Milliseconds / $New.Milliseconds, 2)
        OldMB = $Old.Megabytes; NewMB = $New.Megabytes
    }
}

$Rows = foreach ($InputFile in $Inputs) {
    $File = (Resolve-Path -LiteralPath $InputFile).Path
    $Name = [IO.Path]::GetFileNameWithoutExtension($File)
    if ([IO.Path]::GetExtension($File) -ne '.luau') { Compare-File $Name $File; continue }
    foreach ($Optimization in 0, 1, 2) {
        foreach ($Debug in 0, 2) {
            $LevelName = "$Name-O$Optimization-D$Debug"
            $Bytecode = Join-Path $OutputFolder "$LevelName.luac"
            Invoke-Program "$NewBuild/AstraCompile.exe" @($File, $Bytecode, $Optimization, $Debug)
            Compare-File $LevelName $Bytecode
            Invoke-Program "$NewBuild/AstraCompile.exe" @("$OutputFolder/$LevelName.New.luau", "$OutputFolder/Again.luac")
        }
    }
}
$Rows | Export-Csv -NoTypeInformation -LiteralPath "$OutputFolder/Summary.csv"
$Rows | Format-Table -AutoSize
