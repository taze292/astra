function Select-LuauVersions([string]$Tags) {
    $Versions = (Get-Content -Raw -LiteralPath "$PSScriptRoot/Data/LuauVersions.json" | ConvertFrom-Json).tags
    if ($Tags -eq 'all') { return $Versions }
    if ($Tags -eq 'tier1') { return $Versions | Where-Object { $_.tier -eq 1 -or $_.tag -eq 'master' } }
    $Names = $Tags -split ','
    $Selected = @($Versions | Where-Object { $Names -contains $_.tag })
    if ($Selected.Count -ne $Names.Count) { throw "LuauVersions.json does not have all of these: $Tags" }
    return $Selected
}

function Export-LuauFolders([string]$LuauFolder, [string]$Commit, [string[]]$Folders, [string]$Destination) {
    New-Item -ItemType Directory -Force -Path $Destination | Out-Null
    $Archive = "$Destination.tar"
    & git -C $LuauFolder archive --format=tar -o $Archive $Commit @Folders
    if ($LASTEXITCODE) { throw "git could not export $Folders of $Commit" }
    & "$env:SystemRoot\System32\tar.exe" -x -f $Archive -C $Destination
    if ($LASTEXITCODE) { throw "tar could not unpack $Archive" }
    Remove-Item -LiteralPath $Archive
}

function Invoke-Jobs([object[]]$Jobs, [int]$Limit, [scriptblock]$WhenDone) {
    $Waiting = New-Object System.Collections.Queue (, $Jobs)
    $Running = @()
    while ($Waiting.Count -or $Running.Count) {
        while ($Waiting.Count -and $Running.Count -lt $Limit) {
            $Job = $Waiting.Dequeue()
            $Quoted = $Job.Arguments | ForEach-Object { if ($_ -match '[\s;]') { "`"$_`"" } else { $_ } }
            $Process = Start-Process -FilePath $Job.Program -ArgumentList $Quoted -NoNewWindow -PassThru `
                -RedirectStandardOutput $Job.Log -RedirectStandardError "$($Job.Log).errors"
            $null = $Process.Handle
            $Running += @{ Job = $Job; Process = $Process; Start = Get-Date }
        }
        Start-Sleep -Milliseconds 200
        foreach ($Entry in @($Running | Where-Object { $_.Process.HasExited })) {
            $Entry.Process.WaitForExit()
            $Entry.Job.ExitCode = $Entry.Process.ExitCode
            $Entry.Job.Seconds = [Math]::Round(((Get-Date) - $Entry.Start).TotalSeconds, 1)
            & $WhenDone $Entry.Job
        }
        $Running = @($Running | Where-Object { $null -eq $_.Job.ExitCode })
    }
}
