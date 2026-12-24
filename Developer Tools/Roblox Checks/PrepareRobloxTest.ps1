param([string]$BuildFolder = "$PSScriptRoot/../../Build/Release")
$ErrorActionPreference = 'Stop'
$Project = (Resolve-Path "$PSScriptRoot/../..").Path
$Artifacts = "$Project/Artifacts"
New-Item -ItemType Directory -Path $Artifacts -Force | Out-Null

function Invoke-Program([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE) { throw "$Program $Arguments failed" }
}

$Source = "$Project/Examples/RobloxFixture.luau"
Invoke-Program "$BuildFolder/AstraCompile.exe" @($Source, "$Artifacts/RobloxFixture.luac", '1', '2')
Invoke-Program "$BuildFolder/astra.exe" @("$Artifacts/RobloxFixture.luac", '-o', "$Artifacts/RobloxFixture.Decompiled.luau")
$Original = [IO.File]::ReadAllText($Source)
$Decompiled = [IO.File]::ReadAllText("$Artifacts/RobloxFixture.Decompiled.luau")

$CameraCheck = ''
if (Test-Path -LiteralPath "$Artifacts/CameraModule.luac") {
    Invoke-Program "$BuildFolder/astra.exe" @("$Artifacts/CameraModule.luac", '-o', "$Artifacts/CameraModule.luau")
    $Camera = [IO.File]::ReadAllText("$Artifacts/CameraModule.luau")
    $CameraCheck = "assert(loadstring([====[`n$Camera`n]====], 'AstraCameraModule'))`n    Report.CameraCompiled = true"
}

$Test = @"
local Report = { Running = true }
getgenv().AstraTestResult = Report

local function Run(Source)
    local Function, CompileError = loadstring(Source, "AstraFixture")
    assert(Function, CompileError)
    return table.pack(Function())
end

local Ok, Failure = pcall(function()
    local Expected = Run([====[
$Original
]====])
    local Actual = Run([====[
$Decompiled
]====])
    assert(Expected.n == Actual.n, "They return a different number of values")
    for Index = 1, Expected.n do
        assert(Expected[Index] == Actual[Index], "Value " .. Index .. " is different")
    end
    Report.ReturnCount = Actual.n
    Report.Values = Actual
    $CameraCheck
end)

Report.Running = false
Report.Passed = Ok
Report.Error = if Ok then nil else tostring(Failure)
Report.Version = version()
"@
[IO.File]::WriteAllText("$Artifacts/RobloxTest.luau", $Test)
Write-Output "$Artifacts/RobloxTest.luau"
