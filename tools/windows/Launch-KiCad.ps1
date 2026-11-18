param([string]$Project, [switch]$Info)

$ErrorActionPreference = 'Stop'

# A version is selected only after its build and verification finish.
$taskInstallRoot = $PSScriptRoot
$taskActiveVersion = $null
$taskVersionFile = Join-Path $PSScriptRoot 'current-version.json'
if (Test-Path -LiteralPath $taskVersionFile -PathType Leaf) {
    $taskActiveVersion = Get-Content -LiteralPath $taskVersionFile -Raw | ConvertFrom-Json
    $taskInstallRoot = Join-Path $PSScriptRoot $taskActiveVersion.relativeRoot
}
$taskBin = Join-Path $taskInstallRoot 'bin'
$taskData = Join-Path $taskInstallRoot 'share\kicad'
$taskRuntime = 'C:\msys64\ucrt64\bin'
$taskExecutable = Join-Path $taskBin 'kicad.exe'

if ($Info) {
    [pscustomobject]@{
        ProgramPath = $taskExecutable
        SourceCommit = if ($taskActiveVersion) { $taskActiveVersion.sourceCommit } else { 'legacy installation' }
        Features = if ($taskActiveVersion) { $taskActiveVersion.features -join ', ' } else { 'not recorded' }
        BuiltAt = if ($taskActiveVersion) { $taskActiveVersion.builtAt } else { 'not recorded' }
    }
    return
}

foreach ($taskFile in @(
    $taskExecutable,
    (Join-Path $taskBin 'eeschema.exe'),
    (Join-Path $taskBin '_eeschema.dll'),
    (Join-Path $taskBin 'libkicommon.dll'),
    (Join-Path $taskData 'schemas\api.v1.schema.json')
)) {
    if (-not (Test-Path -LiteralPath $taskFile -PathType Leaf)) {
        throw "Required KiCad file is missing: $taskFile"
    }
}

$env:PATH = "$taskBin;$taskRuntime;" + $env:PATH
$env:KICAD_STOCK_DATA_HOME = $taskData
Remove-Item Env:KICAD_RUN_FROM_BUILD_DIR -ErrorAction SilentlyContinue
Remove-Item Env:KICAD_CONFIG_HOME -ErrorAction SilentlyContinue

$taskInstalledBackend = Join-Path $taskData 'calcbook'
$taskSourceBackend = 'D:\kicadorigin\kicad\tools\calcbook'
if (Test-Path -LiteralPath (Join-Path $taskInstalledBackend 'kicad_mcp\calcbook\cli.py')) {
    $env:KICAD_CALCBOOK_HOME = $taskInstalledBackend
} elseif (Test-Path -LiteralPath (Join-Path $taskSourceBackend 'kicad_mcp\calcbook\cli.py')) {
    $env:KICAD_CALCBOOK_HOME = $taskSourceBackend
}

$taskPython = Join-Path $env:LOCALAPPDATA 'kicad-calcbook\venv\Scripts\python.exe'
if (Test-Path -LiteralPath $taskPython -PathType Leaf) {
    $env:KICAD_CALCBOOK_PYTHON = $taskPython
}

if ($Project) {
    if (-not (Test-Path -LiteralPath $Project -PathType Leaf)) {
        throw "Project file does not exist: $Project"
    }
    if ($Project.Contains('"')) {
        throw 'Project paths cannot contain double quotes.'
    }
    $taskProjectPath = (Resolve-Path -LiteralPath $Project).Path
    Start-Process -FilePath $taskExecutable -WorkingDirectory $taskBin -WindowStyle Normal `
        -ArgumentList ('"' + $taskProjectPath + '"')
} else {
    Start-Process -FilePath $taskExecutable -WorkingDirectory $taskBin -WindowStyle Normal
}
