local Environment = getgenv()
local Bridge = assert(Environment.AstraBridge, "Run Decompile.luau first")
local Timeout = 90
local Options = {
    IncludeHeader = false,
    IncludeUpvalueComments = false,
    IncludeLineComments = false,
}

local Targets, Seen = {}, {}
local IgnoredFolders = { game:FindFirstChild("CoreGui"), game:FindFirstChild("CorePackages") }

local function IsClientScript(Target)
    return Target:IsA("ModuleScript")
        or Target:IsA("LocalScript")
        or (Target:IsA("Script") and Target.RunContext == Enum.RunContext.Client)
end

local function AddTarget(Target)
    if Seen[Target] or not IsClientScript(Target) then
        return
    end
    for _, Folder in pairs(IgnoredFolders) do
        if Target:IsDescendantOf(Folder) then
            return
        end
    end
    Seen[Target] = true
    table.insert(Targets, Target)
end

for _, Target in game:GetDescendants() do
    AddTarget(Target)
end
if type(getscripts) == "function" then
    for _, Target in getscripts() do
        AddTarget(Target)
    end
end
table.sort(Targets, function(Left, Right)
    return Left:GetFullName() < Right:GetFullName()
end)

local Started = os.clock()
local Report = {
    Running = true,
    Cancelled = false,
    Total = #Targets,
    Tested = 0,
    Compiled = 0,
    EmptySources = 0,
    NotCompiling = {},
    Errors = {},
    Retries = {},
}
Environment.AstraScriptAudit = Report
Environment.AstraScriptAuditTargets = Targets

local function Decompile(Target)
    local Ok, Source = pcall(Bridge.Decompile, Target, Timeout, Options)
    if Ok and type(Source) == "string" then
        return Source, nil
    end
    return nil, if Ok then Bridge.LastError or tostring(Source) else tostring(Source)
end

local function IsConnectionError(Failure)
    for _, Text in { "disconnected", "send failed", "connection failed" } do
        if Failure:find(Text, 1, true) then
            return true
        end
    end
    return false
end

for Index, Target in Targets do
    if Report.Cancelled then
        break
    end
    local Path = Target:GetFullName()
    local Source, Failure = Decompile(Target)
    if not Source and IsConnectionError(Failure) then
        table.insert(Report.Retries, { Index = Index, Path = Path, Error = Failure })
        Source, Failure = Decompile(Target)
    end

    Report.Tested += 1
    if Source then
        if #Source == 0 then
            Report.EmptySources += 1
        end
        local Compiled, CompileError = loadstring(Source, "AstraScriptAudit")
        if Compiled then
            Report.Compiled += 1
        else
            table.insert(Report.NotCompiling, { Index = Index, Path = Path, Bytes = #Source, Error = CompileError })
        end
    else
        table.insert(Report.Errors, { Index = Index, Path = Path, Error = Failure })
    end
    if Index % 10 == 0 then
        task.wait()
    end
end

Report.Running = false
Report.ElapsedSeconds = os.clock() - Started
return Report
