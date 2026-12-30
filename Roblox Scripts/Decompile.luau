-- Settings

local Environment = getgenv()

Environment.AstraConfig = Environment.AstraConfig or {
    Url = "ws://127.0.0.1:8877/decompile",
    Transport = "auto",
    Timeout = 30,
    MaxPending = 32,
    MaxQueued = 16384,
    Concurrency = 8,
    BinaryTransport = true,
    CacheBytes = 32 * 1024 * 1024,
    ErrorMode = "silent",
}

local DefaultOptions = {
    Encoding = "auto",
    IncludeHeader = true,
    IncludeLineComments = true,
    IncludeUpvalueComments = true,
    IncludeUpvalueIndexes = true,
    CompactUpvalues = false,
    IncludeFunctionLocators = true,
    IncludeRequireLocators = true,
    IncludeGcLocators = true,

    Casing = "pascal",
    Naming = "inferred",
    LocalPrefix = "Value",
    ArgumentPrefix = "Argument",
    UseTypeNames = true,
    PreserveFunctionNames = true,
    InferMemberNames = true,
    InferCallNames = true,
    NativeCaptures = true,
    MethodSyntax = true,
    UndoOptimizations = true,
    CompactArrays = true,
    VectorConstructor = "Vector3.new",

    IndentWidth = 4,
    UseTabs = false,
    GroupSpacing = true,
    BlankLinesBetweenGroups = 1,
    SpaceInsideTableBraces = true,

    SimplifyControlFlow = true,
    OptimizationPasses = 5,
    ForceStateMachine = false,
    AllowFallback = false,
    MaxNesting = 128,
    MaxAnalysisCells = 16000000,
    MaxAnalysisWork = 128000000,
    MaxInputBytes = 64 * 1024 * 1024,
    MaxOutputBytes = 64 * 1024 * 1024,
}

Environment.AstraOptions = Environment.AstraOptions or table.clone(DefaultOptions)

local Config = Environment.AstraConfig
if type(Config) ~= "table" or type(Environment.AstraOptions) ~= "table" then
    return nil
end

local Url = Config.Url or "ws://127.0.0.1:8877/decompile"
local DefaultTimeout = Config.Timeout or 30
local MaxPending = Config.MaxPending or 32
local MaxQueued = if Config.MaxQueued == nil then 16384 else Config.MaxQueued
local Concurrency = Config.Concurrency or (if type(MaxPending) == "number" then math.min(8, MaxPending) else 8)
local CacheLimit = if Config.CacheBytes == nil then 32 * 1024 * 1024 else Config.CacheBytes
local UseBinary = Config.BinaryTransport ~= false

local MaxMessageBytes = 64 * 1024 * 1024
local MaxCacheEntries = 8192
local MaxPathBytes = 8192
local MaxPathParts = 128

local function IsWholeNumber(Value, Minimum, Maximum)
    return type(Value) == "number" and Value % 1 == 0 and Value >= Minimum and Value <= Maximum
end

local function IsDuration(Value)
    return type(Value) == "number" and Value > 0 and Value < math.huge
end

local function IsTransport(Value)
    return Value == nil or Value == "auto" or Value == "websocket" or Value == "request"
end

local IsConfigValid = type(Url) == "string"
    and (Url:match("^wss?://") or Url:match("^https?://")) ~= nil
    and IsTransport(Config.Transport)
    and IsDuration(DefaultTimeout)
    and IsWholeNumber(MaxPending, 1, 128)
    and IsWholeNumber(MaxQueued, 0, 65536)
    and IsWholeNumber(Concurrency, 1, MaxPending)
    and IsWholeNumber(CacheLimit, 0, 256 * 1024 * 1024)
    and (Config.BinaryTransport == nil or type(Config.BinaryTransport) == "boolean")
if not IsConfigValid then
    return nil
end

-- Functions of the executor

local GetBytecode = getscriptbytecode or Environment.getscriptbytecode
local CompareInstances = compareinstances or Environment.compareinstances
local HookFunction = hookfunction or Environment.hookfunction
local WrapFunction = newcclosure or Environment.newcclosure
local SocketLibrary = WebSocket or websocket
local Connect = SocketLibrary and SocketLibrary.connect
local HttpLibrary = http

local function FindRequest()
    return Environment.request
        or request
        or http_request
        or (type(HttpLibrary) == "table" and HttpLibrary.request)
end

local function ChooseTransport()
    local Current = Environment.AstraConfig
    local Wanted = if type(Current) == "table" then Current.Transport else nil
    if not IsTransport(Wanted) then
        error("AstraConfig.Transport must be auto, websocket, or request")
    end
    if Wanted == "websocket" or Wanted == "request" then
        return Wanted
    end
    return if type(Connect) == "function" then "websocket" else "request"
end

local SendFunction = if ChooseTransport() == "request" then FindRequest() else Connect
if type(GetBytecode) ~= "function" or type(SendFunction) ~= "function" then
    return nil
end
local SocketUrl = Url:gsub("^http", "ws")
local RequestUrl = Url:gsub("^ws", "http")

-- The bridge

local Previous = Environment.AstraBridge
local PreviousDecompile = Environment.decompile or decompile
local IsPreviousBridge = type(Previous) == "table" and Previous.Marker == "AstraBridge1"
local Original = if IsPreviousBridge then Previous.Original else PreviousDecompile

local Bridge = {
    Marker = "AstraBridge1",
    Version = 11,
    Original = Original,
    Connected = false,
    HookTargets = {},
    FilterLineField = "Line",
    LineProbe = "disabled",
    Stats = { Requests = 0, Succeeded = 0, Failed = 0, CacheHits = 0, InputBytes = 0, OutputBytes = 0 },
}
local Stopped = false

-- Small helpers

local Hex = {}
for Byte = 0, 255 do
    Hex[string.char(Byte)] = string.format("%02x", Byte)
end

local function SameInstance(Left, Right)
    if Left == Right then
        return true
    end
    if Left and Right and type(CompareInstances) == "function" then
        local Ok, Same = pcall(CompareInstances, Left, Right)
        return Ok and Same == true
    end
    return false
end

local function ReadField(Object, Name)
    local Ok, Value = pcall(function()
        return Object[Name]
    end)
    return if Ok then Value else nil
end

local function EscapeCharacter(Character)
    if Character == '"' or Character == "\\" then
        return "\\" .. Character
    end
    return string.format("\\%03d", string.byte(Character))
end

local function QuoteText(Text)
    return '"' .. Text:gsub('[%c"\\\128-\255]', EscapeCharacter) .. '"'
end

local function CountText(Text, Searched)
    local Count, From = 0, 1
    while true do
        local Position = string.find(Text, Searched, From, true)
        if not Position then
            return Count
        end
        Count += 1
        From = Position + #Searched
    end
end

-- Encoding bytecode

local Base64Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"

local Base64Pairs = {}

local function Base64Polyfill(Data)
    if not Base64Pairs[0] then
        for Index = 0, 4095 do
            local First, Second = Index // 64 + 1, Index % 64 + 1
            Base64Pairs[Index] = string.sub(Base64Alphabet, First, First) .. string.sub(Base64Alphabet, Second, Second)
        end
    end

    local Groups = table.create(math.ceil(#Data / 3))
    for Position = 1, #Data, 3 do
        local First, Second, Third = string.byte(Data, Position, Position + 2)
        local Bits = First * 65536 + (Second or 0) * 256 + (Third or 0)
        table.insert(Groups, Base64Pairs[Bits // 4096] .. Base64Pairs[Bits % 4096])
    end

    local Encoded = table.concat(Groups)
    local Rest = #Data % 3
    if Rest == 0 then
        return Encoded
    end
    return string.sub(Encoded, 1, Rest - 4) .. string.rep("=", 3 - Rest)
end

local EncodeBase64 = base64encode or base64_encode
local IsBase64Working, Base64Sample = pcall(EncodeBase64, "\0\255\128\1")
if not IsBase64Working or Base64Sample ~= "AP+AAQ==" then
    EncodeBase64 = Base64Polyfill
end

local function EncodeBytecode(Bytecode)
    if Bridge.Transport == "request" then
        return EncodeBase64(Bytecode)
    end
    return if UseBinary then Bytecode else Bytecode:gsub(".", Hex)
end

-- Cache of finished results

local Cache = {}
local CacheSize = 0
local CacheEntries = 0
local OldestEntry
local NewestEntry

local function UnlinkEntry(Entry)
    if Entry.Older then
        Entry.Older.Newer = Entry.Newer
    else
        OldestEntry = Entry.Newer
    end
    if Entry.Newer then
        Entry.Newer.Older = Entry.Older
    else
        NewestEntry = Entry.Older
    end
    Entry.Older, Entry.Newer = nil, nil
end

local function LinkAsNewest(Entry)
    Entry.Older = NewestEntry
    if NewestEntry then
        NewestEntry.Newer = Entry
    else
        OldestEntry = Entry
    end
    NewestEntry = Entry
end

local function RemoveFromCache(Entry)
    UnlinkEntry(Entry)
    Cache[Entry.Target] = nil
    CacheSize -= Entry.Size
    CacheEntries -= 1
end

local function FindInCache(Target, Bytecode, EncodedOptions, Path)
    local Entry = Cache[Target]
    if
        Entry
        and Entry.Bytecode == Bytecode
        and Entry.EncodedOptions == EncodedOptions
        and Entry.ModulePath == Path
        and Entry.FilterLineField == Bridge.FilterLineField
    then
        UnlinkEntry(Entry)
        LinkAsNewest(Entry)
        return Entry
    end
    return nil
end

local function AddToCache(Target, Bytecode, EncodedOptions, Path, Source)
    local Size = #Bytecode + #Source
    if CacheLimit == 0 or Size > CacheLimit then
        return
    end
    if Cache[Target] then
        RemoveFromCache(Cache[Target])
    end
    while OldestEntry and (CacheSize + Size > CacheLimit or CacheEntries >= MaxCacheEntries) do
        RemoveFromCache(OldestEntry)
    end
    local Entry = {
        Target = Target,
        Bytecode = Bytecode,
        EncodedOptions = EncodedOptions,
        ModulePath = Path,
        FilterLineField = Bridge.FilterLineField,
        Source = Source,
        Details = table.clone(Bridge.LastRequest),
        Size = Size,
    }
    Cache[Target] = Entry
    LinkAsNewest(Entry)
    CacheSize += Size
    CacheEntries += 1
end

function Bridge.ClearCache()
    table.clear(Cache)
    OldestEntry, NewestEntry = nil, nil
    CacheSize, CacheEntries = 0, 0
end

-- Options

local OptionKeys = {}
for Key in DefaultOptions do
    table.insert(OptionKeys, Key)
end
table.sort(OptionKeys)

local function RequestOptions(Overrides)
    local CurrentConfig = if Environment.AstraConfig == nil then {} else Environment.AstraConfig
    local GlobalOptions = if Environment.AstraOptions == nil then {} else Environment.AstraOptions
    if type(CurrentConfig) ~= "table" then
        error("AstraConfig must be a table")
    end
    if type(GlobalOptions) ~= "table" then
        error("AstraOptions must be a table")
    end
    if CurrentConfig.Options ~= nil and type(CurrentConfig.Options) ~= "table" then
        error("AstraConfig.Options must be a table")
    end
    if Overrides ~= nil and type(Overrides) ~= "table" then
        error("Per-call options must be a table")
    end

    local Options = table.clone(DefaultOptions)
    for _, Layer in { GlobalOptions, CurrentConfig.Options or {}, Overrides or {} } do
        for Key, Value in Layer do
            if type(Key) ~= "string" or DefaultOptions[Key] == nil then
                error("Invalid or reserved option key: " .. tostring(Key))
            end
            Options[Key] = Value
        end
    end

    local Entries = table.create(#OptionKeys)
    for Index, Key in OptionKeys do
        local Value = Options[Key]
        local Expected = DefaultOptions[Key]
        if type(Value) ~= type(Expected) then
            error("Invalid option value for " .. Key .. ": expected " .. type(Expected))
        end
        if type(Value) == "number" then
            if Value ~= Value or Value < 0 or Value >= math.huge or Value % 1 ~= 0 then
                error("Invalid option value for " .. Key .. ": expected a nonnegative finite integer")
            end
        elseif type(Value) == "string" and (Value == "" or not Value:match("^[%w_%-%.]+$")) then
            error("Invalid option value for " .. Key)
        end

        Entries[Index] = '"' .. Key .. '":' .. (if type(Value) == "string" then '"' .. Value .. '"' else tostring(Value))
    end

    local Block = "{" .. table.concat(Entries, ",") .. "}"
    if #Block > 4096 then
        error("Option block exceeds 4096 bytes")
    end

    return Options, Block
end

local VoltFields = {
    "SmartVariableRenamer", "Formatter", "FunctionDeclarations", "GuardClauses", "ConstantFolding",
    "ConditionalStructurer", "DoBlockInsertionThreshold",
}
local UnsupportedVoltFields = {
    "FunctionDeclarations", "GuardClauses", "ConstantFolding", "ConditionalStructurer", "DoBlockInsertionThreshold",
}
local VoltFormatterFields = {
    IndentWidth = "IndentWidth",
    FunctionMetadataEnabled = "IncludeLineComments",
    FunctionMetadataIncludeUpvalues = "IncludeUpvalueComments",
}
local UnsupportedVoltFormatterFields = {
    "ColumnLimit", "ParenthesizeConditions", "AppendSemicolons", "FunctionMetadataLayout",
    "FunctionMetadataIncludeName", "FunctionMetadataIncludeLine", "FunctionMetadataUpvalueFormat",
}

local function IsVoltOptions(Value)
    if type(Value) == "userdata" then
        return true
    end
    if type(Value) == "table" then
        for _, Name in VoltFields do
            if Value[Name] ~= nil then
                return true
            end
        end
    end
    return false
end

local function ConvertVoltOptions(Value)
    local Options, Ignored, Found = {}, {}, false
    local Rename = ReadField(Value, "SmartVariableRenamer")
    if type(Rename) == "boolean" then
        Options.Naming = if Rename then "inferred" else "generic"
        Found = true
    end
    for _, Name in UnsupportedVoltFields do
        if ReadField(Value, Name) ~= nil then
            table.insert(Ignored, Name)
            Found = true
        end
    end

    local Formatter = ReadField(Value, "Formatter")
    if Formatter ~= nil then
        Found = true
        for VoltName, AstraName in VoltFormatterFields do
            local Field = ReadField(Formatter, VoltName)
            if type(Field) == type(DefaultOptions[AstraName]) then
                Options[AstraName] = Field
            end
        end
        for _, Name in UnsupportedVoltFormatterFields do
            if ReadField(Formatter, Name) ~= nil then
                table.insert(Ignored, "Formatter." .. Name)
            end
        end
        if ReadField(Formatter, "FunctionMetadataEnabled") == false then
            Options.IncludeUpvalueComments = false
        end
    end
    return if Found then Options else nil, Ignored
end

-- Locators

local function UsesGcLocators(Options)
    return Options.IncludeLineComments and Options.IncludeFunctionLocators and Options.IncludeGcLocators
end

local function UsesRequireLocators(Options)
    return Options.IncludeLineComments and Options.IncludeFunctionLocators and Options.IncludeRequireLocators
end

local function DetectLineField()
    local Filter = filtergc or Environment.filtergc
    if type(Filter) ~= "function" or type(debug) ~= "table" or type(debug.info) ~= "function" then
        return "Line", "fallback"
    end

    local function AstraLineProbe()
        return "AstraBridge.LineProbe.20261015"
    end

    local Ok, Line = pcall(debug.info, AstraLineProbe, "l")
    if not Ok or type(Line) ~= "number" or Line < 1 then
        return "Line", "fallback"
    end

    local function ContainsProbe(Field, Value)
        local Options = {
            Constants = { "AstraBridge.LineProbe.20261015" },
            IgnoreExecutor = false,
        }
        Options[Field] = Value

        local Success, Matches = pcall(Filter, "function", Options, false)
        if not Success then
            return nil
        end

        if type(Matches) == "function" then
            return Matches == AstraLineProbe
        end

        if type(Matches) == "table" then
            for _, Match in Matches do
                if Match == AstraLineProbe then
                    return true
                end
            end
        end

        return false
    end

    for _, Field in { "StartLine", "Line" } do
        if ContainsProbe(Field, Line) == true and ContainsProbe(Field, Line + 1000000) == false then
            return Field, "verified"
        end
    end

    return "Line", "fallback"
end

local Keywords = {}
for Word in ("and break do else elseif end false for function if in "
    .. "local nil not or repeat return then true until while"):gmatch("%a+") do
    Keywords[Word] = true
end

local function CountChildren(Parent, Name)
    local Count = 0
    for _, Child in Parent:GetChildren() do
        if Child.Name == Name then
            Count += 1
        end
    end
    return Count
end

local function PathPart(Parent, Child)
    local Name = Child.Name
    if not SameInstance(Parent:FindFirstChild(Name), Child) then
        return nil, "ambiguous child name or uncomparable instance reference: " .. Name
    end
    if CountChildren(Parent, Name) ~= 1 then
        return nil, "ambiguous child name: " .. Name
    end
    local IsWord = Name:match("^[%a_][%w_]*$") and not Keywords[Name]
    if IsWord and SameInstance(ReadField(Parent, Name), Child) then
        return "." .. Name
    end
    return ":FindFirstChild(" .. QuoteText(Name) .. ")"
end

local function IsOnlyDescendant(Ancestor, Name, Budget)
    local Waiting = { Ancestor }
    local Matches = 0
    while #Waiting > 0 do
        for _, Child in table.remove(Waiting):GetChildren() do
            if Budget.Remaining == 0 then
                return false
            end
            Budget.Remaining -= 1
            if Child.Name == Name then
                Matches += 1
                if Matches > 1 then
                    return false
                end
            end
            table.insert(Waiting, Child)
        end
    end
    return Matches == 1
end

local function ModulePath(Target)
    if not Target:IsA("ModuleScript") then
        return "", "not a ModuleScript"
    end

    local Parts, Ancestors = {}, {}
    local LocalPlayer = game:GetService("Players").LocalPlayer
    local Path = "game"
    local Current = Target
    while not SameInstance(Current, game) do
        if SameInstance(Current, LocalPlayer) then
            Path = 'game:GetService("Players").LocalPlayer'
            break
        end
        local Parent = Current.Parent
        if not Parent then
            return "", "module is not parented under game"
        end
        if #Parts >= MaxPathParts then
            return "", "module hierarchy exceeds 128 levels"
        end
        local Part, Failure = PathPart(Parent, Current)
        if not Part then
            return "", Failure
        end
        table.insert(Parts, Part)
        table.insert(Ancestors, Parent)
        Current = Parent
    end

    local Budget = { Remaining = 512 }
    for Index = #Parts, 1, -1 do
        local IsWorthIt = Index > 2 and (Index < #Parts or Path ~= "game")
        if IsWorthIt and Budget.Remaining > 0 then
            local Ancestor = Ancestors[Index]
            if
                IsOnlyDescendant(Ancestor, Target.Name, Budget)
                and SameInstance(Ancestor:FindFirstChild(Target.Name, true), Target)
            then
                Path ..= ":FindFirstChild(" .. QuoteText(Target.Name) .. ", true)"
                break
            end
        end
        Path ..= Parts[Index]
    end

    if #Path > MaxPathBytes then
        return "", "module path exceeds 8192 bytes"
    end
    return Path, "available"
end

-- Waiting

local Pending = {}
local Queue = {}
local FirstInQueue, LastInQueue = 1, 0
local QueueLength = 0
local ActiveRequests = 0

local function LeaveQueue(Waiter)
    local Position = Waiter.QueuePosition
    if Position and Queue[Position] == Waiter then
        Queue[Position] = nil
        QueueLength -= 1
        Waiter.QueuePosition = nil
    end
    while FirstInQueue <= LastInQueue and Queue[FirstInQueue] == nil do
        FirstInQueue += 1
    end
    if FirstInQueue > LastInQueue then
        FirstInQueue, LastInQueue = 1, 0
    end
end

local function FinishWaiting(Waiter, Failure)
    if Waiter.Done then
        return
    end
    Waiter.Error = Failure
    Waiter.Done = true
    if Waiter.QueuePosition then
        LeaveQueue(Waiter)
    end
    if Waiter.Thread then
        if type(task.defer) == "function" then
            task.defer(Waiter.Thread)
        else
            task.spawn(Waiter.Thread)
        end
    end
end

local function SleepUntilDone(Waiter, Deadline, TimeoutText)
    Waiter.Thread = coroutine.running()
    local Timer = task.delay(math.max(0, Deadline - os.clock()), function()
        FinishWaiting(Waiter, TimeoutText)
    end)
    coroutine.yield()
    Waiter.Thread = nil
    if type(task.cancel) == "function" then
        pcall(task.cancel, Timer)
    end
end

local function WaitForTurn(Deadline)
    if Stopped then
        return false, "Astra bridge stopped"
    end
    if ActiveRequests < MaxPending then
        ActiveRequests += 1
        return true
    end
    if QueueLength >= MaxQueued then
        return false, "Astra queued request limit reached"
    end

    LastInQueue += 1
    local Waiter = { Deadline = Deadline, QueuePosition = LastInQueue }
    Queue[LastInQueue] = Waiter
    QueueLength += 1
    local TimeoutText = "Astra pending request queue timed out"
    if type(task.delay) == "function" then
        SleepUntilDone(Waiter, Deadline, TimeoutText)
    else
        while not Waiter.Done and os.clock() < Deadline and not Stopped do
            task.wait()
        end
        FinishWaiting(Waiter, if Stopped then "Astra bridge stopped" else TimeoutText)
    end
    return Waiter.HasTurn == true, Waiter.Error
end

local function EndTurn()
    ActiveRequests -= 1
    while FirstInQueue <= LastInQueue and ActiveRequests < MaxPending do
        local Waiter = Queue[FirstInQueue]
        if not Waiter then
            FirstInQueue += 1
            continue
        end
        LeaveQueue(Waiter)
        if Stopped then
            FinishWaiting(Waiter, "Astra bridge stopped")
        elseif os.clock() >= Waiter.Deadline then
            FinishWaiting(Waiter, "Astra pending request queue timed out")
        else
            Waiter.HasTurn = true
            ActiveRequests += 1
            FinishWaiting(Waiter)
        end
    end
end

-- Requests that wait for an answer

local NextRequestId = 0

local function AddWaiter(MaxOutputBytes)
    NextRequestId += 1
    local Id = tostring(NextRequestId)
    local Waiter = { MaxOutputBytes = MaxOutputBytes }
    Pending[Id] = Waiter
    return Id, Waiter
end

local function ReadAnswer(Message)
    local Id, Status, Body = Message:match("^(%d+)\n([^\n]+)\n(.*)$")
    local Waiter = Id and Pending[Id]
    if not Waiter or Waiter.Done then
        return
    end
    if #Body > Waiter.MaxOutputBytes then
        FinishWaiting(Waiter, "Astra response exceeded the output byte limit")
    elseif Status == "ok" then
        Waiter.Source = Body
        FinishWaiting(Waiter)
    elseif Status == "error" then
        FinishWaiting(Waiter, Body)
    else
        FinishWaiting(Waiter, "Invalid Astra response status: " .. Status)
    end
end

local function TakeAnswer(Id, Waiter)
    Pending[Id] = nil
    if Waiter.Error or type(Waiter.Source) ~= "string" then
        return nil, Waiter.Error or "Astra request timed out"
    end
    return Waiter.Source
end

-- Sending over a WebSocket

local Socket
local SocketEvents = {}
local IsConnecting = false

local function IsClosed(Current)
    return ReadField(Current, "IsClosed") == true
end

local function CloseSocket(Current)
    pcall(function()
        Current:Close()
    end)
end

local function Disconnect(Reason)
    local OldSocket = Socket
    Socket = nil
    Bridge.Connected = false
    for _, Event in SocketEvents do
        pcall(function()
            Event:Disconnect()
        end)
    end
    table.clear(SocketEvents)
    for _, Waiter in Pending do
        FinishWaiting(Waiter, Reason)
    end
    if OldSocket then
        CloseSocket(OldSocket)
    end
end

local function OpenSocket(Deadline)
    local Attempt = {}
    task.spawn(function()
        local Ok, Result = pcall(Connect, SocketUrl)
        Attempt.Socket = if Ok then Result else nil
        Attempt.Done = true
        if Attempt.TooLate and Attempt.Socket then
            CloseSocket(Attempt.Socket)
        end
    end)
    while not Attempt.Done and os.clock() < Deadline and not Stopped do
        task.wait()
    end
    if not Attempt.Done then
        Attempt.TooLate = true
        return nil
    end
    if Attempt.Socket and (Stopped or IsClosed(Attempt.Socket)) then
        CloseSocket(Attempt.Socket)
        return nil
    end
    return Attempt.Socket
end

local function EnsureConnected(Deadline)
    while IsConnecting do
        if os.clock() >= Deadline or Stopped then
            return nil
        end
        task.wait()
    end
    if Stopped then
        return nil
    end
    if Socket then
        if not IsClosed(Socket) then
            return Socket
        end
        Disconnect("Astra WebSocket was closed")
    end

    IsConnecting = true
    local Current = OpenSocket(Deadline)
    IsConnecting = false
    if not Current then
        return nil
    end

    Socket = Current
    local Ok = pcall(function()
        SocketEvents[1] = Current.OnMessage:Connect(function(Message, IsBinary)
            if Socket == Current and IsBinary ~= true and type(Message) == "string" then
                ReadAnswer(Message)
            end
        end)
        SocketEvents[2] = Current.OnClose:Connect(function()
            if Socket == Current then
                Disconnect("Astra server disconnected. The next call will reconnect.")
            end
        end)
    end)
    if not Ok then
        Disconnect("Unsupported executor WebSocket event API")
        return nil
    end
    Bridge.Connected = true
    return Current
end

local function SendWithSocket(Lines, MaxOutputBytes, Deadline)
    local Current = EnsureConnected(Deadline)
    if not Current then
        return nil, if Stopped then "Astra bridge stopped" else "Astra connection failed or timed out"
    end
    if Socket ~= Current or IsClosed(Current) then
        if Socket == Current then
            Disconnect("Astra WebSocket was closed before sending")
        end
        return nil, "Astra WebSocket disconnected before sending"
    end

    local Id, Waiter = AddWaiter(MaxOutputBytes)
    local Sent, SendError = pcall(function()
        Current:Send(Id .. "\n" .. table.concat(Lines, "\n"), UseBinary)
    end)
    if not Sent then
        Pending[Id] = nil
        Disconnect("Astra send failed: " .. tostring(SendError))
        return nil, "Astra send failed: " .. tostring(SendError)
    end

    local ClosedText = "Astra WebSocket was closed while awaiting a response"
    if not Waiter.Done and type(task.delay) == "function" then
        if Socket ~= Current or IsClosed(Current) then
            Disconnect(ClosedText)
        else
            SleepUntilDone(Waiter, Deadline, "Astra request timed out")
        end
    end
    while not Waiter.Done and os.clock() < Deadline and not Stopped do
        if Socket ~= Current then
            break
        elseif IsClosed(Current) then
            Disconnect(ClosedText)
        else
            task.wait()
        end
    end
    return TakeAnswer(Id, Waiter)
end

-- Sending with request

local function SendWithRequest(Lines, MaxOutputBytes, Deadline)
    if Stopped then
        return nil, "Astra bridge stopped"
    end
    local Id, Waiter = AddWaiter(MaxOutputBytes)
    local Message = Id .. "\n" .. table.concat(Lines, "\n")
    task.spawn(function()
        local Ok, Response = pcall(FindRequest(), {
            Url = RequestUrl,
            Method = "POST",
            Headers = { ["Content-Type"] = "text/plain" },
            Body = Message,
        })
        local Body = if Ok then ReadField(Response, "Body") else nil
        local Succeeded = type(Body) == "string" and ReadField(Response, "StatusCode") == 200
        Bridge.Connected = Succeeded and not Stopped
        if Succeeded then
            ReadAnswer(Body)
        end
        local Reason = if Ok then Body or ReadField(Response, "StatusMessage") else Response
        FinishWaiting(Waiter, "Astra request failed: " .. string.sub(tostring(Reason), 1, 200))
    end)

    if not Waiter.Done and type(task.delay) == "function" then
        SleepUntilDone(Waiter, Deadline, "Astra request timed out")
    end
    while not Waiter.Done and os.clock() < Deadline and not Stopped do
        task.wait()
    end
    return TakeAnswer(Id, Waiter)
end

local function TestRequest(Deadline)
    return SendWithRequest({ "ASTRATEST" }, MaxMessageBytes, Deadline) ~= nil
end

-- Switching between WebSocket and request

local function UpdateTransport()
    local Transport = ChooseTransport()
    if Transport == Bridge.Transport then
        return
    end
    local UseRequest = Transport == "request"
    Bridge.Transport = Transport
    Bridge.Url = if UseRequest then RequestUrl else SocketUrl
    Bridge.Protocol = if UseRequest then "ASTRA6" elseif UseBinary then "ASTRA5" else "ASTRA4"
    Bridge.ClearCache()
end

-- Decompiling

local function IsScript(Target)
    if typeof(Target) ~= "Instance" then
        return false
    end
    return Target:IsA("LocalScript")
        or Target:IsA("ModuleScript")
        or Target:IsA("Script")
        or Target:IsA("CoreScript")
end

local function FindPath(Target, Options)
    if type(Target) == "string" then
        return "", "raw bytecode has no module path"
    end
    if not UsesRequireLocators(Options) then
        return "", "require lookups disabled"
    end
    local Ok, Path, Status = pcall(ModulePath, Target)
    if Ok then
        return Path, Status
    end
    return "", "module path unavailable"
end

local function DecompileTarget(Target, Timeout, Overrides, Deadline)
    if type(Target) ~= "string" and not IsScript(Target) then
        return nil, "Expected a script Instance or raw bytecode string"
    end

    if type(Timeout) == "table" or type(Timeout) == "userdata" then
        if Overrides ~= nil then
            return nil, "Options were supplied twice"
        end
        Timeout, Overrides = nil, Timeout
    end
    if Timeout and not IsDuration(Timeout) then
        return nil, "Timeout must be a positive finite number"
    end
    local IgnoredOptions
    if IsVoltOptions(Overrides) then
        Overrides, IgnoredOptions = ConvertVoltOptions(Overrides)
        if Overrides == nil then
            return nil, "Unsupported native decompiler options"
        end
    end
    local Options, EncodedOptions = RequestOptions(Overrides)
    if UsesGcLocators(Options) and Bridge.LineProbe == "disabled" then
        Bridge.FilterLineField, Bridge.LineProbe = DetectLineField()
    end
    if os.clock() >= Deadline then
        return nil, "Astra pending request queue timed out"
    end

    local Ok, Bytecode = true, Target
    if type(Target) ~= "string" then
        Ok, Bytecode = pcall(GetBytecode, Target)
    end
    local InputLimit = math.min(Options.MaxInputBytes, MaxMessageBytes)
    if not Ok or type(Bytecode) ~= "string" or #Bytecode == 0 or #Bytecode > InputLimit then
        return nil, "Could not obtain nonempty bytecode within the input byte limit"
    end
    local Path, PathStatus = FindPath(Target, Options)
    if os.clock() >= Deadline then
        return nil, "Timed out while preparing bytecode"
    end

    UpdateTransport()
    local Protocol = Bridge.Protocol
    local SendRequest = if Bridge.Transport == "request" then SendWithRequest else SendWithSocket

    local Cached = FindInCache(Target, Bytecode, EncodedOptions, Path)
    if Cached then
        Bridge.Stats.CacheHits += 1
        Bridge.LastRequest = table.clone(Cached.Details)
        Bridge.LastRequest.Options = table.clone(Cached.Details.Options)
        Bridge.LastRequest.CacheHit = true
        Bridge.LastRequest.IgnoredNativeOptions = IgnoredOptions
        return Cached.Source
    end

    local EncodedPath = Path:gsub(".", Hex)
    local EncodedBytecode = EncodeBytecode(Bytecode)
    if os.clock() >= Deadline then
        return nil, "Timed out while preparing bytecode"
    end
    local Source, Failure = SendRequest(
        { Protocol, Bridge.FilterLineField, EncodedPath, EncodedOptions, EncodedBytecode },
        math.min(Options.MaxOutputBytes, MaxMessageBytes),
        Deadline
    )
    if not Source then
        return nil, Failure
    end

    Bridge.LastRequest = {
        ModulePath = Path,
        PathStatus = PathStatus,
        ExportLookups = CountText(Source, " | require("),
        GcLookups = CountText(Source, " | filtergc("),
        FilterLineField = Bridge.FilterLineField,
        Options = Options,
        InputBytes = #Bytecode,
        OutputBytes = #Source,
        CacheHit = false,
        Protocol = Protocol,
        IgnoredNativeOptions = IgnoredOptions,
    }
    Bridge.Stats.InputBytes += #Bytecode
    Bridge.Stats.OutputBytes += #Source
    AddToCache(Target, Bytecode, EncodedOptions, Path, Source)
    return Source
end

function Bridge.Decompile(Target, Timeout, Overrides)
    local Started = os.clock()
    Bridge.Stats.Requests += 1

    local Deadline = Started + (if IsDuration(Timeout) then Timeout else DefaultTimeout)
    local Ok, Source, Failure = true, nil, nil
    local HasTurn, TurnFailure = WaitForTurn(Deadline)
    if HasTurn then
        Ok, Source, Failure = pcall(DecompileTarget, Target, Timeout, Overrides, Deadline)
        EndTurn()
    else
        Failure = TurnFailure
    end

    if Ok and Source ~= nil then
        Bridge.LastError = nil
        Bridge.LastRequest.Succeeded = true
        Bridge.LastRequest.ElapsedSeconds = os.clock() - Started
        Bridge.Stats.Succeeded += 1
        return Source
    end

    Bridge.LastError = tostring(if Ok then Failure or "Astra decompilation failed" else Source)
    Bridge.LastRequest = {
        Succeeded = false,
        Error = Bridge.LastError,
        ElapsedSeconds = os.clock() - Started,
    }
    Bridge.Stats.Failed += 1
    local CurrentConfig = Environment.AstraConfig
    if type(CurrentConfig) == "table" and CurrentConfig.ErrorMode == "raise" then
        error(Bridge.LastError, 2)
    end
    return nil, Bridge.LastError
end

function Bridge.DecompileMany(Targets, Timeout, Overrides)
    if type(Targets) ~= "table" then
        error("DecompileMany expects an array of scripts or bytecode strings", 2)
    end
    local Results = table.create(#Targets)
    local Next = 0
    local Working = math.min(Concurrency, #Targets)
    for _ = 1, Working do
        task.spawn(function()
            while not Stopped and Next < #Targets do
                Next += 1
                local Index = Next
                local Ok, Source, Failure = pcall(Bridge.Decompile, Targets[Index], Timeout, Overrides)
                Results[Index] = if Ok then { Source = Source, Error = Failure } else { Error = tostring(Source) }
            end
            Working -= 1
        end)
    end
    while Working > 0 do
        task.wait()
    end
    for Index = 1, #Targets do
        Results[Index] = Results[Index] or { Error = "Astra bridge stopped" }
    end
    return Results
end

function Bridge.PrepareSave(Roots, Timeout, Overrides)
    if typeof(Roots) == "Instance" then
        Roots = { Roots }
    end
    if type(Roots) ~= "table" then
        error("PrepareSave expects an Instance or array of Instances", 2)
    end

    local Targets, Seen = {}, {}
    local function Add(Target)
        if Seen[Target] or not IsScript(Target) then
            return
        end
        if Target:IsA("Script") then
            local RunContext = tostring(ReadField(Target, "RunContext"))
            if RunContext ~= "Client" and RunContext ~= "Enum.RunContext.Client" then
                return
            end
        end
        Seen[Target] = true
        table.insert(Targets, Target)
    end
    for _, Root in Roots do
        Add(Root)
        for _, Target in Root:GetDescendants() do
            Add(Target)
        end
    end
    return Bridge.DecompileMany(Targets, Timeout, Overrides), Targets
end

-- Installing and removing the bridge

local Hooks = {}

local function InstallHooks(Targets)
    if type(HookFunction) ~= "function" then
        return "unavailable"
    end
    local Replacement = Bridge.Decompile
    if type(WrapFunction) == "function" then
        local Ok, Wrapped = pcall(WrapFunction, Replacement)
        Replacement = if Ok then Wrapped else Replacement
    end

    local Seen = {}
    for _, Target in Targets do
        if type(Target) == "function" and not Seen[Target] then
            Seen[Target] = true
            local Ok, Backup = pcall(HookFunction, Target, Replacement)
            if Ok and type(Backup) == "function" then
                table.insert(Hooks, { Target = Target, Backup = Backup })
                table.insert(Bridge.HookTargets, Target)
            else
                Bridge.HookError = tostring(Backup)
            end
        end
    end
    return if #Hooks > 0 then "installed" else "failed"
end

function Bridge.Stop()
    if Stopped then
        return
    end
    Stopped = true
    Bridge.ClearCache()
    while FirstInQueue <= LastInQueue do
        local Waiter = Queue[FirstInQueue]
        if Waiter then
            FinishWaiting(Waiter, "Astra bridge stopped")
        else
            FirstInQueue += 1
        end
    end
    Disconnect("Astra bridge stopped")
    for Index = #Hooks, 1, -1 do
        pcall(HookFunction, Hooks[Index].Target, Hooks[Index].Backup)
    end
    table.clear(Hooks)

    if Environment.decompile == Bridge.Decompile then
        Environment.decompile = Original
    end
    if Environment.AstraBridge == Bridge then
        Environment.AstraBridge = nil
    end
end

local HasValidOptions, InitialOptions = pcall(RequestOptions)
if not HasValidOptions then
    return nil
end
if UsesGcLocators(InitialOptions) then
    Bridge.FilterLineField, Bridge.LineProbe = DetectLineField()
end
UpdateTransport()
local TryConnecting = if Bridge.Transport == "request" then TestRequest else EnsureConnected
if not TryConnecting(os.clock() + DefaultTimeout) then
    return nil
end

local HookTargets = { Original, PreviousDecompile }
if IsPreviousBridge then
    for _, Target in if type(Previous.HookTargets) == "table" then Previous.HookTargets else {} do
        table.insert(HookTargets, Target)
    end
    if type(Previous.Stop) == "function" then
        pcall(Previous.Stop)
    end
end
Bridge.HookStatus = InstallHooks(HookTargets)
Environment.decompile = Bridge.Decompile
Environment.AstraBridge = Bridge
return Bridge
