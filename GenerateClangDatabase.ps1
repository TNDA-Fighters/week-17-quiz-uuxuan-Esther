param(
    [string]$Target = "TndaFighterEditor",
    [string]$Platform = "Win64",
    [string]$Configuration = "Development"
)

$ErrorActionPreference = "Stop"

# 終端（含 Cursor）多為 UTF-8；對齊輸出編碼以免 Write-Host 中文亂碼。
# 本檔須以 UTF-8 BOM 儲存，否則 Windows PowerShell 5 會用系統 ANSI 解析字串常值。
if ([Console]::OutputEncoding.WebName -ne "utf-8") {
    [Console]::OutputEncoding = [System.Text.UTF8Encoding]::new()
}

$ProjectDir = (Resolve-Path "$PSScriptRoot\.").Path
$UProject = Join-Path $ProjectDir "TndaFighter.uproject"
$UbtPath = "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe"

# 安裝版引擎會讓 UBT 忽略 GenerateClangDatabase 的獨立中間目錄（UEBuildTarget.cs 的 IsEngineInstalled 分支），
# 改以 clang 參數覆寫 MSVC 共用的 *.rsp；VS 下次建置會因 .rsp 比 .obj 新而全部重編。
# 因此先備份中間檔，產生後把 clang 版 .rsp 移到 .cache\clang-db，再原樣（含時間戳）還原 MSVC 版。
$IntermediateRoots = @(Join-Path $ProjectDir "Intermediate\Build") +
    @(Get-ChildItem (Join-Path $ProjectDir "Plugins") -Directory -ErrorAction SilentlyContinue |
        ForEach-Object { Join-Path $_.FullName "Intermediate\Build" }) |
    Where-Object { Test-Path $_ }
$BinaryExtensions = ".obj", ".pch", ".pdb", ".dll", ".lib", ".exp", ".ilk", ".ifc", ".res"
$BackupDir = Join-Path $env:TEMP "TndaFighterClangDbBackup"
$ClangRspDir = Join-Path $ProjectDir ".cache\clang-db"
$Utf8NoBom = [System.Text.UTF8Encoding]::new($false)

function Get-IntermediateFiles {
    Get-ChildItem $IntermediateRoots -Recurse -File -ErrorAction SilentlyContinue |
        Where-Object { $BinaryExtensions -notcontains $_.Extension }
}

Remove-Item $BackupDir -Recurse -Force -ErrorAction SilentlyContinue
$Snapshot = @{}
foreach ($File in Get-IntermediateFiles) {
    $BackupPath = Join-Path $BackupDir $File.FullName.Substring($ProjectDir.Length + 1)
    New-Item (Split-Path $BackupPath) -ItemType Directory -Force | Out-Null
    Copy-Item -LiteralPath $File.FullName -Destination $BackupPath
    $Snapshot[$File.FullName] = [pscustomobject]@{ Backup = $BackupPath; Length = $File.Length; Ticks = $File.LastWriteTimeUtc.Ticks }
}

Write-Host "正在為 $Target $Platform $Configuration 產生 compile_commands.json..." -ForegroundColor Cyan

try {
    & $UbtPath -Mode=GenerateClangDatabase $Target $Platform $Configuration -Project="$UProject" -OutputDir="$ProjectDir"
    $UbtExitCode = $LASTEXITCODE

    if ($UbtExitCode -eq 0) {
        # 只搬專案內的 .rsp；引擎目錄的條目不受影響。巢狀 @"...rsp" 參照也一併搬移並改寫。
        $ProjectPrefix = $ProjectDir.Replace('\', '/')
        $RspPattern = '(?i)' + [regex]::Escape($ProjectPrefix) + '/((?:Plugins/[^/"]+/)?Intermediate/[^"]+?\.rsp)'
        $Replacement = "$ProjectPrefix/.cache/clang-db/`$1"

        $DatabasePath = Join-Path $ProjectDir "compile_commands.json"
        $DatabaseText = [IO.File]::ReadAllText($DatabasePath)
        $Pending = [Collections.Generic.Queue[string]]::new()
        $Moved = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        foreach ($Match in [regex]::Matches($DatabaseText, $RspPattern)) { $Pending.Enqueue($Match.Groups[1].Value) }

        while ($Pending.Count -gt 0) {
            $Relative = $Pending.Dequeue()
            if (-not $Moved.Add($Relative)) { continue }
            $Source = Join-Path $ProjectDir $Relative
            $RspText = [IO.File]::ReadAllText($Source)
            foreach ($Match in [regex]::Matches($RspText, $RspPattern)) { $Pending.Enqueue($Match.Groups[1].Value) }
            $Destination = Join-Path $ClangRspDir $Relative
            New-Item (Split-Path $Destination) -ItemType Directory -Force | Out-Null
            [IO.File]::WriteAllText($Destination, [regex]::Replace($RspText, $RspPattern, $Replacement), $Utf8NoBom)
        }
        [IO.File]::WriteAllText($DatabasePath, [regex]::Replace($DatabaseText, $RspPattern, $Replacement), $Utf8NoBom)
    }
}
finally {
    # UBT 失敗或中斷也要還原，避免 MSVC 中間檔停留在 clang 版本。
    $Restored = 0
    foreach ($File in Get-IntermediateFiles) {
        $Entry = $Snapshot[$File.FullName]
        if ($Entry) {
            if ($Entry.Length -ne $File.Length -or $Entry.Ticks -ne $File.LastWriteTimeUtc.Ticks) {
                Copy-Item -LiteralPath $Entry.Backup -Destination $File.FullName -Force
                (Get-Item -LiteralPath $File.FullName).LastWriteTimeUtc = [datetime]::new($Entry.Ticks, [DateTimeKind]::Utc)
                $Restored++
            }
        } elseif ($File.Extension -eq ".old") {
            Remove-Item -LiteralPath $File.FullName -Force
        }
    }
    Remove-Item $BackupDir -Recurse -Force -ErrorAction SilentlyContinue
    Write-Host "已還原 $Restored 個被 UBT 改寫的 MSVC 中間檔" -ForegroundColor DarkGray
}

if ($UbtExitCode -eq 0) {
    Write-Host "成功生成 compile_commands.json 於 $ProjectDir" -ForegroundColor Green
} else {
    Write-Error "生成失敗，UBT 退出代碼: $UbtExitCode"
}
