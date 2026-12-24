$ErrorActionPreference = 'Stop'
$Here = $PSScriptRoot
$Executable = Join-Path $Here 'astra.exe'
$Bridge = Join-Path $Here 'Decompile.luau'
$InstalledBridgeName = 'AstraDecompile.luau'
$ShortcutName = 'Astra.lnk'

$AutoexecPattern = '^auto[ _.-]?(exec|execute|executor|run|load|start)s?$'
$SkippedFolders = @(
    'Microsoft', 'Packages', 'Google', 'Mozilla', 'Temp', 'npm-cache', 'pip', 'NVIDIA', 'NVIDIA Corporation',
    'CrashDumps', 'D3DSCache', 'Comms', 'ConnectedDevicesPlatform', 'node_modules', '.git', 'Cache', 'cache',
    'Code Cache', 'GPUCache', 'Service Worker', 'IndexedDB', 'Local Storage', 'Session Storage', 'blob_storage'
)
$MaxDepth = 6

function Write-Title([string]$Text) {
    Write-Host ''
    Write-Host $Text -ForegroundColor Magenta
    Write-Host ('-' * $Text.Length) -ForegroundColor DarkMagenta
}

# Installing into autoexec folders

function Find-AutoexecFolders {
    $Root = Split-Path $env:APPDATA -Parent
    $Found = New-Object System.Collections.Generic.List[string]
    $Pending = New-Object System.Collections.Generic.Queue[object]
    $Pending.Enqueue(@{ Path = $Root; Depth = 0 })
    while ($Pending.Count -gt 0) {
        $Item = $Pending.Dequeue()
        $Directory = $Item.Path
        $Depth = $Item.Depth
        try { $Children = [System.IO.Directory]::GetDirectories($Directory) } catch { continue }
        foreach ($Child in $Children) {
            $Name = [System.IO.Path]::GetFileName($Child)
            try { $Attributes = [System.IO.File]::GetAttributes($Child) } catch { continue }
            if ($Attributes -band [System.IO.FileAttributes]::ReparsePoint) { continue }
            if ($Name -match $AutoexecPattern) {
                $Found.Add($Child)
                continue
            }
            if ($Depth + 1 -lt $MaxDepth -and $SkippedFolders -notcontains $Name) {
                $Pending.Enqueue(@{ Path = $Child; Depth = $Depth + 1 })
            }
        }
    }
    $Found.Sort([System.StringComparer]::OrdinalIgnoreCase)
    return , $Found
}

function Select-Folders([string[]]$Folders, [string]$Answer) {
    if ($Answer -match '^a(ll)?$') { return $Folders }
    $Chosen = @()
    foreach ($Part in $Answer.Split(',')) {
        $Number = 0
        $IsNumber = [int]::TryParse($Part.Trim(), [ref]$Number)
        if (-not $IsNumber -or $Number -lt 1 -or $Number -gt $Folders.Count) {
            Write-Host "'$($Part.Trim())' is not one of the listed numbers. Nothing was installed." -ForegroundColor Red
            return
        }
        $Chosen += $Folders[$Number - 1]
    }
    return $Chosen | Select-Object -Unique
}

function Install-Autoexec {
    Write-Title 'Install into autoexec folders'
    if (-not (Test-Path -LiteralPath $Bridge)) {
        Write-Host "Decompile.luau was not found next to this script ($Here)." -ForegroundColor Red
        return
    }
    Write-Host 'Scanning AppData for autoexec folders...'
    $Folders = Find-AutoexecFolders
    if ($Folders.Count -eq 0) {
        Write-Host 'No autoexec folders were found. Run your executor once so it creates its folders, then try again.' -ForegroundColor Yellow
        return
    }
    for ($Index = 0; $Index -lt $Folders.Count; ++$Index) {
        $Marker = if (Test-Path -LiteralPath (Join-Path $Folders[$Index] $InstalledBridgeName)) { ' (installed, will update)' } else { '' }
        Write-Host ('  [{0}] {1}{2}' -f ($Index + 1), $Folders[$Index], $Marker)
    }
    Write-Host ''
    $Answer = (Read-Host 'Install into which? A = all, numbers separated by commas (e.g. 1,3), Enter = cancel').Trim()
    if (-not $Answer) {
        Write-Host 'Cancelled.'
        return
    }
    $Chosen = @(Select-Folders $Folders $Answer)
    if (-not $Chosen.Count) { return }
    $Installed = 0
    foreach ($Folder in $Chosen) {
        try {
            Copy-Item -LiteralPath $Bridge -Destination (Join-Path $Folder $InstalledBridgeName) -Force
            Write-Host "  Installed: $(Join-Path $Folder $InstalledBridgeName)" -ForegroundColor Green
            ++$Installed
        }
        catch {
            Write-Host "  Failed: $Folder ($($_.Exception.Message))" -ForegroundColor Red
        }
    }
    Write-Host "Installed into $Installed of $($Chosen.Count) folder(s). The bridge needs the Astra server running (option 2 starts it at sign-in)."
}

# Starting at sign-in

function Get-ShortcutDetails([string]$Path) {
    try {
        $Shell = New-Object -ComObject WScript.Shell
        $Link = $Shell.CreateShortcut($Path)
        return @{ Target = [string]$Link.TargetPath; Arguments = [string]$Link.Arguments }
    }
    catch { return @{ Target = ''; Arguments = '' } }
}

function Add-Startup {
    Write-Title 'Add to startup'
    if (-not (Test-Path -LiteralPath $Executable)) {
        Write-Host "astra.exe was not found next to this script ($Here)." -ForegroundColor Red
        return
    }
    $Startup = [Environment]::GetFolderPath('Startup')
    foreach ($Entry in Get-ChildItem -LiteralPath $Startup -File -ErrorAction SilentlyContinue) {
        $IsAstra = $Entry.BaseName -eq 'Astra'
        if (-not $IsAstra -and $Entry.Extension -eq '.lnk') {
            $Details = Get-ShortcutDetails $Entry.FullName
            $IsAstra = $Details.Target -like '*\astra.exe' -or $Details.Arguments -like '*astra.exe*'
        }
        if ($IsAstra) {
            Remove-Item -LiteralPath $Entry.FullName -Force
            Write-Host "  Removed old startup entry: $($Entry.Name)" -ForegroundColor Yellow
        }
    }
    $Shell = New-Object -ComObject WScript.Shell
    $Link = $Shell.CreateShortcut((Join-Path $Startup $ShortcutName))
    $Link.TargetPath = Join-Path $env:SystemRoot 'System32\conhost.exe'
    $Link.Arguments = "`"$Executable`" --serve"
    $Link.WorkingDirectory = $Here
    $Link.WindowStyle = 7
    $Link.IconLocation = "$Executable,0"
    $Link.Description = 'Astra decompiler server (starts in the notification area)'
    $Link.Save()
    Write-Host "  Added: $(Join-Path $Startup $ShortcutName)" -ForegroundColor Green
    Write-Host 'Astra will start minimized in the notification area when you sign in.'
    Write-Host 'If you move this folder, run this option again from the new location.'
}

# The menu

while ($true) {
    Write-Title 'Astra tools'
    Write-Host '  [1] Install the bridge into executor autoexec folders'
    Write-Host '  [2] Start Astra at sign-in (minimized to the tray)'
    Write-Host '  [3] Exit'
    $Choice = (Read-Host 'Choose 1, 2 or 3').Trim()
    try {
        switch ($Choice) {
            '1' { Install-Autoexec }
            '2' { Add-Startup }
            '3' { exit 0 }
            default { Write-Host 'Please type 1, 2 or 3.' -ForegroundColor Yellow }
        }
    }
    catch {
        Write-Host "Error: $($_.Exception.Message)" -ForegroundColor Red
    }
}
