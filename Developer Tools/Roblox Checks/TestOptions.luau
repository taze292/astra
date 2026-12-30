local Environment = getgenv()
local Bridge = assert(Environment.AstraBridge, "Run Decompile.luau first")
local MaxLocalScripts = 3
local TimedRuns = 11

local Report = { Running = true, Passed = false, Client = version(), Cases = {} }
Environment.AstraOptionTest = Report

local Variants = {
    { NativeCaptures = false },
    { MethodSyntax = false },
    { SimplifyControlFlow = false },
    { OptimizationPasses = 0 },
    { ForceStateMachine = true, AllowFallback = true },
    { Casing = "snake", Naming = "generic", LocalPrefix = "item", ArgumentPrefix = "arg" },
    { Casing = "camel", CompactUpvalues = true, GroupSpacing = false },
    { IncludeLineComments = false, IncludeUpvalueComments = false },
    { IncludeGcLocators = false },
    { IncludeRequireLocators = false, IncludeGcLocators = true },
    {
        CompactArrays = false,
        UseTabs = true,
        BlankLinesBetweenGroups = 0,
        SpaceInsideTableBraces = false,
    },
    {
        CompactArrays = true,
        UseTabs = false,
        IndentWidth = 2,
        BlankLinesBetweenGroups = 2,
        SpaceInsideTableBraces = true,
    },
}
for _, Casing in { "pascal", "camel", "snake", "preserve" } do
    for _, Naming in { "inferred", "debug", "generic" } do
        table.insert(Variants, { Casing = Casing, Naming = Naming, PreserveFunctionNames = false })
    end
end

local function FindTargets()
    local Player = game:GetService("Players").LocalPlayer
    local Scripts = Player and Player:FindFirstChild("PlayerScripts")
        or game:GetService("StarterPlayer"):FindFirstChild("StarterPlayerScripts")
    assert(Scripts, "There are no player scripts")

    local Targets = {}
    for _, Name in { "CameraModule", "ControlModule" } do
        table.insert(Targets, Scripts:FindFirstChild(Name, true))
    end
    local LocalScripts = 0
    for _, Target in Scripts:GetDescendants() do
        if Target:IsA("LocalScript") and LocalScripts < MaxLocalScripts then
            LocalScripts += 1
            table.insert(Targets, Target)
        end
    end
    assert(#Targets > 0, "There are no scripts to test")
    return Targets
end

local function Decompile(Target, Options)
    local Source = assert(Bridge.Decompile(Target, Options), Bridge.LastError)
    local Compiled, CompileError = loadstring(Source, "AstraOptionTest")
    assert(Compiled, Target:GetFullName() .. ": " .. tostring(CompileError))
    return Source
end

local function TestVariant(Target, Options)
    local Source = Decompile(Target, Options)
    for Name, Value in Options do
        assert(Bridge.LastRequest.Options[Name] == Value, "This option was not sent: " .. Name)
    end
    if Options.IncludeRequireLocators == false then
        assert(not Source:find(" | require(", 1, true), "There is a require locator")
    end
    if Options.IncludeGcLocators == false then
        assert(not Source:find(" | filtergc(", 1, true), "There is a filtergc locator")
    end
    if Options.IncludeLineComments == false then
        assert(not Source:find("-- Line:", 1, true), "There is a line comment")
    end
end

local function TestConcurrency(Target, Expected)
    local Finished = 0
    for _ = 1, 4 do
        task.spawn(function()
            if Bridge.Decompile(Target, {}) == Expected then
                Finished += 1
            end
        end)
    end
    local Deadline = os.clock() + 40
    while Finished < 4 and os.clock() < Deadline do
        task.wait()
    end
    assert(Finished == 4, "Requests at the same time failed or gave different results")
end

local function TestInvalidOption(Target, Expected)
    assert(Bridge.Decompile(Target, { Casing = "invalid" }) == nil, "An invalid option was accepted")
    assert(Bridge.LastError and Bridge.LastError:find("Casing", 1, true), "The error does not name the option")
    assert(Bridge.Decompile(Target, {}) == Expected, "An error changed the next request")
end

local function MeasureRoundTrip(Target)
    local Times = {}
    for Index = 1, TimedRuns do
        local Start = os.clock()
        Decompile(Target, { IncludeHeader = true })
        Times[Index] = (os.clock() - Start) * 1000
    end
    table.sort(Times)
    return Times[(TimedRuns + 1) // 2]
end

local SavedOptions, SavedConfig = Environment.AstraOptions, Environment.AstraConfig
local Ok, Failure = pcall(function()
    Environment.AstraOptions = { IncludeHeader = false }
    Environment.AstraConfig = {}
    for _, Target in FindTargets() do
        local Source = Decompile(Target, {})
        for _, Options in Variants do
            TestVariant(Target, Options)
        end
        assert(Decompile(Target, {}) == Source, "The options of one request changed another one")
        TestConcurrency(Target, Source)
        TestInvalidOption(Target, Source)
        table.insert(Report.Cases, {
            Path = Target:GetFullName(),
            Bytes = #Source,
            RoundTripMilliseconds = MeasureRoundTrip(Target),
        })
    end
end)
Environment.AstraOptions, Environment.AstraConfig = SavedOptions, SavedConfig

Report.Running = false
Report.Passed = Ok
Report.Error = if Ok then nil else tostring(Failure)
return Report
