param(
    [Parameter(Mandatory)][string]$Astra,
    [Parameter(Mandatory)][string]$Compiler,
    [Parameter(Mandatory)][string]$WorkFolder
)
$ErrorActionPreference = 'Stop'
$Checks = 0

$Folder = Join-Path $WorkFolder ([guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $Folder | Out-Null

# Helpers

function Check([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
    $script:Checks++
}

function Invoke-Astra([int]$ExpectedCode, [string[]]$Arguments) {
    $OldPreference = $ErrorActionPreference
    $ErrorActionPreference = 'SilentlyContinue'
    $Output = & $Astra @Arguments 2>&1 | Out-String
    $Code = $LASTEXITCODE
    $ErrorActionPreference = $OldPreference
    Check ($Code -eq $ExpectedCode) "astra $Arguments`nExit code $Code instead of $ExpectedCode`n$Output"
    return $Output
}

function Get-Hash([string]$Path) { return (Get-FileHash -LiteralPath $Path).Hash }

# Files for the tests

$Source = Join-Path $Folder 'Source.luau'
$One = Join-Path $Folder 'One.luac'
$Two = Join-Path $Folder 'Two.luac'
$Bad = Join-Path $Folder 'Bad.luac'
[IO.File]::WriteAllText($Source, 'local function Count(x) return x + 17 end; return Count(25)')
& $Compiler $Source $One
if ($LASTEXITCODE) { throw 'Cannot compile the test script' }
Copy-Item -LiteralPath $One -Destination $Two
[IO.File]::WriteAllText($Bad, 'invalid')

# One file

$Written = Join-Path $Folder 'Written.luau'
$null = Invoke-Astra 0 @($One, '--no-header', '-o', $Written)
Check ([IO.File]::ReadAllText($Written).Contains('+ 17')) 'The output is wrong'

$Redirected = Join-Path $Folder 'Redirected.luau'
cmd /c "`"`"$Astra`" `"$One`" --no-header > `"$Redirected`"`""
Check ((Get-Hash $Redirected) -eq (Get-Hash $Written)) 'Output redirected with > is different from -o'

$LowMemory = Join-Path $Folder 'LowMemory.luau'
$null = Invoke-Astra 0 @($One, '--no-header', '--low-memory', '-o', $LowMemory)
Check ((Get-Hash $LowMemory) -eq (Get-Hash $Written)) '--low-memory gives a different output'

$Name = -join [char[]](0x0416, 0x0443, 0x043A, 0x65E5, 0x672C)
$UnicodeInput = Join-Path $Folder "$Name.luac"
$UnicodeOutput = Join-Path $Folder "$Name.luau"
Copy-Item -LiteralPath $One -Destination $UnicodeInput
$null = Invoke-Astra 0 @($UnicodeInput, '--no-header', '-o', $UnicodeOutput)
Check ((Get-Hash $UnicodeOutput) -eq (Get-Hash $Written)) 'A file name with other letters does not work'

$NoFile = Join-Path $Folder 'NoFile.luau'
$null = Invoke-Astra 1 @($One, '--indent', '2junk', '-o', $NoFile)
$null = Invoke-Astra 1 @('--state-machine', '--no-fallback', $One, '-o', $NoFile)
$null = Invoke-Astra 1 @($Bad, '-o', $NoFile)
$null = Invoke-Astra 1 @($One, '--port', '1234', '-o', $NoFile)
Check (-not (Test-Path -LiteralPath $NoFile)) 'A command that failed still wrote a file'

$StateMachine = Join-Path $Folder 'StateMachine.luau'
$null = Invoke-Astra 0 @('--no-header', '--state-machine', $One, '-o', $StateMachine)
Check ([IO.File]::ReadAllText($StateMachine).Contains('explicit state machine')) '--state-machine is ignored'

# Many files

$Batch = Join-Path $Folder 'Batch'
$null = Invoke-Astra 1 @('--no-header', '--batch', '--jobs', '4', '--output-dir', $Batch, $One, $Bad, $Two)
Check ((Test-Path "$Batch/One.luau") -and (Test-Path "$Batch/Two.luau")) 'One bad file stopped the others'
Check (-not (Test-Path "$Batch/Bad.luau")) 'The bad file has an output'
Check ((Get-Hash "$Batch/One.luau") -eq (Get-Hash "$Batch/Two.luau")) 'The same input gave two different outputs'
Check ((Get-Hash "$Batch/One.luau") -eq (Get-Hash $Written)) '--batch gives a different output'

$null = Invoke-Astra 1 @('--no-header', '--batch', '--output-dir', $Batch, $One)
$null = Invoke-Astra 0 @('--no-header', '--batch', '--output-dir', $Batch, '--overwrite', $One, $Two)

$SameName = Join-Path $Folder 'SameName'
$null = Invoke-Astra 1 @('--no-header', '--batch', '--output-dir', $SameName, $One, $One)
Check (-not (Test-Path $SameName)) 'Two inputs with the same name should stop everything'
$null = Invoke-Astra 1 @('--no-header', '--batch', '--output-dir', "$Folder/TooMany", '--jobs', '33', $One)

Write-Output "$Checks checks passed"
