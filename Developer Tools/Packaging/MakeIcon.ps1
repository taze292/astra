param([string]$Output = "$PSScriptRoot/../../Source/Command Line/Resources/Astra.ico")
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$LargestSimpleSize = 64

# Drawing the logo with a browser

function Find-Browser {
    $Places = foreach ($Root in $env:ProgramFiles, ${env:ProgramFiles(x86)}, $env:LOCALAPPDATA) {
        "$Root/Microsoft/Edge/Application/msedge.exe"
        "$Root/Google/Chrome/Application/chrome.exe"
    }
    $Found = $Places | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $Found) { throw 'MakeIcon needs Microsoft Edge or Google Chrome.' }
    return $Found
}

function New-LogoSheet([int[]]$Sizes, [string]$Folder) {
    $Assets = ([Uri](Resolve-Path "$PSScriptRoot/../../Site/Assets").Path).AbsoluteUri
    $Images = foreach ($Size in $Sizes) {
        $Name = if ($Size -le $LargestSimpleSize) { 'astra-small.svg' } else { 'astra.svg' }
        "<img src='$Assets/$Name' width='$Size' height='$Size' style='position:absolute; left:0; top:$(Get-Top $Sizes $Size)px'>"
    }
    $Page = "$Folder/Sheet.html"
    $Picture = "$Folder/Sheet.png"
    [IO.File]::WriteAllText($Page, "<!doctype html>$Images")
    $Height = ($Sizes | Measure-Object -Sum).Sum
    $Arguments = '--headless=new', '--disable-gpu', '--hide-scrollbars', '--force-device-scale-factor=1',
        '--default-background-color=00000000', "--window-size=600,$Height", "`"--user-data-dir=$Folder/Profile`"",
        "`"--screenshot=$Picture`"", "`"$(([Uri]$Page).AbsoluteUri)`""
    Start-Process -FilePath (Find-Browser) -ArgumentList $Arguments -Wait -WindowStyle Hidden
    if (-not (Test-Path -LiteralPath $Picture)) { throw 'The browser did not draw the logo.' }
    return $Picture
}

function Get-Top([int[]]$Sizes, [int]$Size) {
    return [int]($Sizes | Where-Object { $_ -lt $Size } | Measure-Object -Sum).Sum
}

# Writing the .ico file

function ConvertTo-IconFrame([System.Drawing.Bitmap]$Bitmap) {
    $Stream = New-Object System.IO.MemoryStream
    if ($Bitmap.Width -ge 256) {
        $Bitmap.Save($Stream, [System.Drawing.Imaging.ImageFormat]::Png)
        return , $Stream.ToArray()
    }
    $Size = $Bitmap.Width
    $MaskStride = [int]([Math]::Ceiling($Size / 32.0) * 4)
    $Writer = New-Object System.IO.BinaryWriter $Stream
    $Writer.Write([UInt32]40); $Writer.Write([Int32]$Size); $Writer.Write([Int32]($Size * 2))
    $Writer.Write([UInt16]1); $Writer.Write([UInt16]32); $Writer.Write([UInt32]0)
    $Writer.Write([UInt32]($Size * $Size * 4 + $MaskStride * $Size))
    $Writer.Write([Int32]0); $Writer.Write([Int32]0); $Writer.Write([UInt32]0); $Writer.Write([UInt32]0)
    for ($Row = $Size - 1; $Row -ge 0; --$Row) {
        for ($Column = 0; $Column -lt $Size; ++$Column) {
            $Color = $Bitmap.GetPixel($Column, $Row)
            $Writer.Write([byte]$Color.B); $Writer.Write([byte]$Color.G); $Writer.Write([byte]$Color.R); $Writer.Write([byte]$Color.A)
        }
    }
    $Writer.Write((New-Object byte[] ($MaskStride * $Size)))
    $Writer.Flush()
    return , $Stream.ToArray()
}

$Sizes = 16, 20, 24, 32, 40, 48, 64, 128, 256
$Folder = Join-Path ([IO.Path]::GetTempPath()) "AstraIcon-$PID"
New-Item -ItemType Directory -Path $Folder -Force | Out-Null
try {
    $Sheet = New-Object System.Drawing.Bitmap (New-LogoSheet $Sizes $Folder)
    $Frames = foreach ($Size in $Sizes) {
        $Area = New-Object System.Drawing.Rectangle 0, (Get-Top $Sizes $Size), $Size, $Size
        $Bitmap = $Sheet.Clone($Area, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        , (ConvertTo-IconFrame $Bitmap)
        $Bitmap.Dispose()
    }
    $Sheet.Dispose()
}
finally { Remove-Item -LiteralPath $Folder -Recurse -Force -ErrorAction SilentlyContinue }

$Icon = New-Object System.IO.MemoryStream
$Writer = New-Object System.IO.BinaryWriter $Icon
$Writer.Write([UInt16]0); $Writer.Write([UInt16]1); $Writer.Write([UInt16]$Sizes.Count)
$Offset = 6 + 16 * $Sizes.Count
for ($Index = 0; $Index -lt $Sizes.Count; ++$Index) {
    $Dimension = if ($Sizes[$Index] -ge 256) { 0 } else { $Sizes[$Index] }
    $Writer.Write([byte]$Dimension); $Writer.Write([byte]$Dimension); $Writer.Write([byte]0); $Writer.Write([byte]0)
    $Writer.Write([UInt16]1); $Writer.Write([UInt16]32)
    $Writer.Write([UInt32]$Frames[$Index].Length); $Writer.Write([UInt32]$Offset)
    $Offset += $Frames[$Index].Length
}
foreach ($Frame in $Frames) { $Writer.Write($Frame) }
$Writer.Flush()
$Output = [System.IO.Path]::GetFullPath($Output)
[System.IO.Directory]::CreateDirectory([System.IO.Path]::GetDirectoryName($Output)) | Out-Null
[System.IO.File]::WriteAllBytes($Output, $Icon.ToArray())
Write-Host "Wrote $Output ($($Icon.Length) bytes, sizes $($Sizes -join ', '))"
