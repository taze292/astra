param(
    [Parameter(Mandatory)][string]$Astra,
    [Parameter(Mandatory)][string]$Compiler,
    [Parameter(Mandatory)][string]$WorkFolder
)
$ErrorActionPreference = 'Stop'
$Checks = 0
$Connections = [Collections.Generic.List[IDisposable]]::new()
New-Item -ItemType Directory -Force -Path $WorkFolder | Out-Null

# Helpers

function Check([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
    $script:Checks++
}

function Connect-Bridge {
    $Socket = [Net.WebSockets.ClientWebSocket]::new()
    $script:Connections.Add($Socket)
    $Timeout = [Threading.CancellationTokenSource]::new(5000)
    try {
        $null = $Socket.ConnectAsync([Uri]"ws://127.0.0.1:$Port/decompile", $Timeout.Token).GetAwaiter().GetResult()
    } finally { $Timeout.Dispose() }
    return $Socket
}

function Send-Bytes($Socket, [byte[]]$Bytes, [string]$Type, [bool]$IsLastPart) {
    $Timeout = [Threading.CancellationTokenSource]::new(10000)
    try {
        $null = $Socket.SendAsync([ArraySegment[byte]]::new($Bytes), [Net.WebSockets.WebSocketMessageType]$Type,
            $IsLastPart, $Timeout.Token).GetAwaiter().GetResult()
    } finally { $Timeout.Dispose() }
}

function Send-Text($Socket, [string]$Text, [bool]$IsLastPart = $true) {
    Send-Bytes $Socket ([Text.Encoding]::UTF8.GetBytes($Text)) 'Text' $IsLastPart
}

function Send-Binary($Socket, [string]$Header, [byte[]]$Bytecode) {
    Send-Bytes $Socket ([byte[]]([Text.Encoding]::UTF8.GetBytes($Header) + $Bytecode)) 'Binary' $true
}

function Receive-Text($Socket) {
    $Buffer = [byte[]]::new(16384)
    $Received = [IO.MemoryStream]::new()
    $Timeout = [Threading.CancellationTokenSource]::new(10000)
    try {
        do {
            $Part = $Socket.ReceiveAsync([ArraySegment[byte]]::new($Buffer), $Timeout.Token).GetAwaiter().GetResult()
            if ($Part.MessageType -ne [Net.WebSockets.WebSocketMessageType]::Text) { throw 'Expected a text message' }
            $Received.Write($Buffer, 0, $Part.Count)
        } while (-not $Part.EndOfMessage)
        return [Text.Encoding]::UTF8.GetString($Received.ToArray())
    } finally { $Timeout.Dispose(); $Received.Dispose() }
}

function Open-RawConnection {
    $Client = [Net.Sockets.TcpClient]::new()
    $script:Connections.Add($Client)
    $Client.ReceiveTimeout = 3000
    $Client.SendTimeout = 3000
    $Client.Connect('127.0.0.1', $Port)
    $Stream = $Client.GetStream()
    $Request = @(
        'GET /decompile HTTP/1.1', "Host: 127.0.0.1:$Port", 'Upgrade: websocket', 'Connection: keep-alive, Upgrade',
        'Sec-WebSocket-Version: 13', 'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==', "Origin: ws://127.0.0.1:$Port"
    ) -join "`r`n"
    $Bytes = [Text.Encoding]::ASCII.GetBytes("$Request`r`n`r`n")
    $Stream.Write($Bytes, 0, $Bytes.Length)
    $Answer = ''
    while (-not $Answer.EndsWith("`r`n`r`n")) {
        $Byte = $Stream.ReadByte()
        if ($Byte -lt 0) { throw 'Disconnected during the handshake' }
        $Answer += [char]$Byte
    }
    Check ($Answer.Contains('Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=')) 'The handshake answer is wrong'
    return $Stream
}

function ConvertTo-Hex([byte[]]$Bytes) { return [BitConverter]::ToString($Bytes).Replace('-', '') }
function ConvertTo-TextHex([string]$Text) { return ConvertTo-Hex ([Text.Encoding]::ASCII.GetBytes($Text)) }

function New-Sample([string]$Name, [string]$Source) {
    $Path = Join-Path $WorkFolder $Name
    [IO.File]::WriteAllText("$Path.luau", $Source)
    & $Compiler "$Path.luau" "$Path.luac"
    if ($LASTEXITCODE) { throw 'Cannot compile a test script' }
    & $Astra --no-header "$Path.luac" -o "$Path.Expected.luau"
    if ($LASTEXITCODE) { throw 'Cannot decompile a test script' }
    $Bytes = [IO.File]::ReadAllBytes("$Path.luac")
    return @{ Bytes = $Bytes; Hex = ConvertTo-Hex $Bytes; Source = [IO.File]::ReadAllText("$Path.Expected.luau") }
}

# Starting Astra

$Listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
$Listener.Start()
$Port = $Listener.LocalEndpoint.Port
$Listener.Stop()
$Log = Join-Path $WorkFolder 'Server.log'
$Server = Start-Process -FilePath $Astra -ArgumentList @('--serve', '--no-tray', '--no-header', '--port', "$Port") `
    -WindowStyle Hidden -PassThru -RedirectStandardOutput $Log -RedirectStandardError "$WorkFolder/ServerErrors.log"

# The tests

try {
    $IsReady = $false
    for ($Attempt = 0; $Attempt -lt 100 -and -not $IsReady; $Attempt++) {
        if ($Server.HasExited) { throw 'The bridge stopped right after it started' }
        $IsReady = (Test-Path $Log) -and (Get-Content $Log -Raw) -match 'listening'
        if (-not $IsReady) { Start-Sleep -Milliseconds 50 }
    }
    Check $IsReady 'The bridge did not start'

    $Small = New-Sample 'Small' 'return 37, "hello", nil'
    $Large = New-Sample 'Large' ('return "' + ('a' * 70000) + '"')
    $Module = New-Sample 'Module' 'local M={}; function M.Read() return 17 end; return M'
    $Socket = Connect-Bridge

    Send-Text $Socket ("1`n" + $Small.Hex)
    Check ((Receive-Text $Socket) -ceq ("1`nok`n" + $Small.Source)) 'The bridge gives a different result than the command line'
    Send-Text $Socket '2' $false
    Send-Text $Socket ("`n" + $Small.Hex.Substring(0, 7)) $false
    Send-Text $Socket $Small.Hex.Substring(7)
    Check ((Receive-Text $Socket) -ceq ("2`nok`n" + $Small.Source)) 'A request in three parts failed'
    Send-Text $Socket "3`nzz"
    Check ((Receive-Text $Socket).StartsWith("3`nerror`n")) 'Text that is not hex was accepted'
    Send-Text $Socket "4`n00"
    Check ((Receive-Text $Socket).StartsWith("4`nerror`n")) 'Damaged bytecode was accepted'
    Send-Text $Socket ("5`n" + $Large.Hex)
    Check ((Receive-Text $Socket) -ceq ("5`nok`n" + $Large.Source)) 'A large request failed'

    $Path = ConvertTo-TextHex 'game.ReplicatedStorage.Test'
    Send-Text $Socket ("10`nASTRA2`nStartLine`n$Path`n" + $Module.Hex)
    $Answer = Receive-Text $Socket
    Check ($Answer.StartsWith("10`nok`n") -and $Answer.Contains(' | require(game.ReplicatedStorage.Test).Read')) 'The module path is ignored'
    Send-Text $Socket ("11`nASTRA2`nStartLine`n`n" + $Module.Hex)
    Check ((Receive-Text $Socket).Contains('filtergc("function", { StartLine =')) 'The line field is ignored'
    Send-Text $Socket ("12`nASTRA2`nWrongField`n`n" + $Module.Hex)
    Check ((Receive-Text $Socket).StartsWith("12`nerror`n")) 'An unknown line field was accepted'
    Send-Text $Socket ("13`nASTRA2`nLine`n0a`n" + $Module.Hex)
    Check ((Receive-Text $Socket).StartsWith("13`nerror`n")) 'A module path with a line break was accepted'

    $Options = ConvertTo-TextHex 'casing=snake;header=false;gc-locators=false;require-locators=false'
    Send-Text $Socket ("20`nASTRA3`nLine`n`n$Options`n" + $Module.Hex)
    $Answer = Receive-Text $Socket
    Check ($Answer.StartsWith("20`nok`n") -and -not $Answer.Contains('Decompiled with Astra') -and -not $Answer.Contains(' | ')) 'The options are ignored'
    foreach ($Bad in @('casing=invalid', 'indent=2junk', 'header=true;header=false', 'module-path=game',
            'max-output-bytes=268435456', 'max-analysis-work=256000000', 'header=false;', 'unknown=true', 'max-output-bytes=1')) {
        Send-Text $Socket ("21`nASTRA3`nLine`n`n$(ConvertTo-TextHex $Bad)`n" + $Small.Hex)
        Check ((Receive-Text $Socket).StartsWith("21`nerror`n")) "These options were accepted: $Bad"
    }

    $Options = '{"casing":"snake","header":true,"require-locators":false,"gc-locators":true}'
    Send-Text $Socket ("30`nASTRA4`nLine`n`n$Options`n" + $Module.Hex)
    $Answer = Receive-Text $Socket
    Check ($Answer.Contains('-- Decompiled with Astra | Bytecode Version:') -and $Answer.Contains('-- Time taken: ')) 'The header is missing'
    Check ($Answer.Contains(' | filtergc(') -and -not $Answer.Contains(' | require(')) 'The locator options are ignored'

    $Options = '{"Casing":"Snake","IncludeHeader":true,"IncludeRequireLocators":false,"IncludeGcLocators":true,' +
        '"CompactArrays":true,"UseTabs":true,"BlankLinesBetweenGroups":2,"SpaceInsideTableBraces":false}'
    Send-Text $Socket ("31`nASTRA4`nLine`n`n$Options`n" + $Module.Hex)
    $Answer = Receive-Text $Socket
    Check ($Answer.StartsWith("31`nok`n") -and $Answer.Contains("`treturn")) 'Options with PascalCase names are ignored'

    Send-Text $Socket ("32`nASTRA4`nLine`n`n{`"ForceStateMachine`":true,`"AllowFallback`":true}`n" + $Small.Hex)
    $Answer = Receive-Text $Socket
    Check ($Answer.StartsWith("32`nok`n") -and $Answer.Contains('explicit state machine')) 'A state machine was refused'

    foreach ($Bad in @(
            '{"IncludeHeader":true,"header":false}', '{"ModulePath":"game"}', '{"FilterLineField":"Line"}',
            '{"MaxAnalysisWork":256000000}', '{"MaxOutputBytes":268435456}', '{"BlankLinesBetweenGroups":4}',
            '{"compactArrays":true}', '{"ForceStateMachine":true}', '{"header":true,"header":false}',
            '{"indent":2junk}', '{"indent":02}', '{"unknown":true}', '{"header":false,}', '{"header":false}junk',
            '{"header":[]}', '{"module-path":"game"}', '{"max-analysis-work":256000000}')) {
        Send-Text $Socket ("33`nASTRA4`nLine`n`n$Bad`n" + $Small.Hex)
        Check ((Receive-Text $Socket).StartsWith("33`nerror`n")) "These options were accepted: $Bad"
    }

    $Options = '{"AllowFallback":false,"ArgumentPrefix":"Argument","BlankLinesBetweenGroups":1,"Casing":"pascal",' +
        '"CompactArrays":true,"CompactUpvalues":false,"Encoding":"auto","ForceStateMachine":false,"GroupSpacing":true,' +
        '"IncludeFunctionLocators":true,"IncludeGcLocators":true,"IncludeHeader":true,"IncludeLineComments":true,' +
        '"IncludeRequireLocators":true,"IncludeUpvalueComments":true,"IncludeUpvalueIndexes":true,"IndentWidth":4,' +
        '"InferCallNames":true,"InferMemberNames":true,"LocalPrefix":"Value","MaxAnalysisCells":16000000,' +
        '"MaxAnalysisWork":128000000,"MaxInputBytes":67108864,"MaxOutputBytes":67108864,"MaxNesting":128,' +
        '"MethodSyntax":true,"Naming":"inferred","NativeCaptures":true,"OptimizationPasses":5,' +
        '"PreserveFunctionNames":true,"SimplifyControlFlow":true,"SpaceInsideTableBraces":true,"UndoOptimizations":true,"UseTabs":false,"UseTypeNames":true,' +
        '"VectorConstructor":"Vector3.new"}'
    Send-Text $Socket ("34`nASTRA4`nLine`n`n$Options`n" + $Small.Hex)
    Check ((Receive-Text $Socket).StartsWith("34`nok`n")) 'The default options were refused'

    Send-Binary $Socket "40`nASTRA5`nLine`n`n$Options`n" $Small.Bytes
    Check ((Receive-Text $Socket).StartsWith("40`nok`n")) 'The default options were refused in a binary request'
    Send-Binary $Socket "41`nASTRA5`nLine`n`n{}`n" $Small.Bytes
    Check ((Receive-Text $Socket) -ceq ("41`nok`n" + $Small.Source)) 'A binary request gives a different result'
    Send-Bytes $Socket ([Text.Encoding]::ASCII.GetBytes("42`nASTRA5`nLine`n`n{}`n")) 'Binary' $false
    Send-Bytes $Socket $Small.Bytes 'Binary' $true
    Check ((Receive-Text $Socket) -ceq ("42`nok`n" + $Small.Source)) 'A binary request in two parts failed'
    Send-Binary $Socket "43`nASTRA5`nLine`n`n{`"MaxInputBytes`":1}`n" $Small.Bytes
    Check ((Receive-Text $Socket).StartsWith("43`nerror`n")) 'MaxInputBytes is ignored'

    $Base64 = [Convert]::ToBase64String($Small.Bytes)
    $Lines = [Convert]::ToBase64String($Small.Bytes, 'InsertLineBreaks')
    foreach ($Good in $Base64, $Lines, $Base64.TrimEnd('=')) {
        Send-Text $Socket ("44`nASTRA6`nLine`n`n{}`n" + $Good)
        Check ((Receive-Text $Socket) -ceq ("44`nok`n" + $Small.Source)) 'A base64 request gives a different result'
    }
    foreach ($Bad in "$Base64=AAAA", "$Base64====", ($Base64.TrimEnd('=') + '!'), $Base64.Substring(0, 41)) {
        Send-Text $Socket ("45`nASTRA6`nLine`n`n{}`n" + $Bad)
        Check ((Receive-Text $Socket).StartsWith("45`nerror`n")) 'Damaged base64 was accepted'
    }

    $Expected = @{}
    for ($Index = 0; $Index -lt 32; $Index++) {
        $Sample = if ($Index % 2) { $Small } else { $Large }
        $Id = "$(200 + $Index)"
        $Expected[$Id] = "$Id`nok`n" + $Sample.Source
        Send-Text $Socket ("$Id`n" + $Sample.Hex)
    }
    for ($Index = 0; $Index -lt 32; $Index++) {
        $Answer = Receive-Text $Socket
        $Id = $Answer.Split("`n", 2)[0]
        Check ($Expected.ContainsKey($Id) -and $Answer -ceq $Expected[$Id]) 'One of 32 requests has a wrong answer'
        $Expected.Remove($Id)
    }

    $Other = Connect-Bridge
    Send-Text $Socket ("50`n" + $Small.Hex)
    Send-Text $Other ("50`n" + $Large.Hex)
    Check ((Receive-Text $Socket) -ceq ("50`nok`n" + $Small.Source)) 'The first of two connections failed'
    Check ((Receive-Text $Other) -ceq ("50`nok`n" + $Large.Source)) 'The second of two connections failed'
    $Socket.Dispose()
    $Other.Dispose()

    for ($Index = 0; $Index -lt 20; $Index++) {
        $Client = [Net.Sockets.TcpClient]::new()
        $Client.LingerState = [Net.Sockets.LingerOption]::new($true, 0)
        $Client.Connect('127.0.0.1', $Port)
        $Client.Close()
    }
    $Again = Connect-Bridge
    Send-Text $Again ("60`n" + $Small.Hex)
    Check ((Receive-Text $Again) -ceq ("60`nok`n" + $Small.Source)) 'The bridge stopped working after connections were lost'
    $Again.Dispose()

    $Raw = Open-RawConnection
    $Raw.Write([byte[]]@(0x89, 0x81, 1, 2, 3, 4, (120 -bxor 1)), 0, 7)
    Check ($Raw.ReadByte() -eq 0x8a -and $Raw.ReadByte() -eq 1 -and $Raw.ReadByte() -eq 120) 'The answer to a ping is wrong'
    $Raw.Write([byte[]]@(0x88, 0x80, 1, 2, 3, 4), 0, 6)
    Check ($Raw.ReadByte() -eq 0x88) 'A close message was not answered'
    $Raw = Open-RawConnection
    $Raw.Write([byte[]]@(0x81, 0), 0, 2)
    Check ($Raw.ReadByte() -eq 0x88) 'A message without a mask was accepted'
    $Raw = Open-RawConnection
    $Raw.Write([byte[]]@(0x81, 0xff, 0, 0, 0, 1, 0, 0, 0, 0), 0, 10)
    Check ($Raw.ReadByte() -eq 0x88) 'A message of 4 GB was accepted'

    Write-Output "$Checks checks passed"
} finally {
    foreach ($Connection in $Connections) { $Connection.Dispose() }
    if (-not $Server.HasExited) { Stop-Process -Id $Server.Id }
    $Server.Dispose()
}
