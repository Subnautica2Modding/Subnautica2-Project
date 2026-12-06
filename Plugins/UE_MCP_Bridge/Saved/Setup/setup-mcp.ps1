<#
setup-mcp.ps1
Sets up ue-mcp for this project. Run once after cloning, and again after `ue-mcp deploy` / `init` / `update`.

1. Copies everything else in this folder (.mcp.json, ue-mcp.yml, .claude/, .ue-mcp/) to the project root, where Claude and
   ue-mcp look for it. Files already in the root are left alone unless -Force is given.
2. Applies the modkit's bridge patches in patches/*.patch, in name order. Ones already applied are skipped; ones that no
   longer fit the bridge version report [FAIL] and are left for fixing by hand. Rebuild the editor afterwards.

ue-mcp deploy/init/update mirror the packaged bridge over Plugins/UE_MCP_Bridge but keep Saved/, which is why this lives here.

  pwsh -File setup-mcp.ps1            # copy missing root files and apply patches
  pwsh -File setup-mcp.ps1 -Force     # also overwrite root files that already exist
  pwsh -File setup-mcp.ps1 -Check     # only report what would happen

To make a new patch from uncommitted bridge edits (from the project root, without touching the real index):
  $env:GIT_INDEX_FILE="$env:TEMP\mcpidx"; git read-tree HEAD; git add -- Plugins/UE_MCP_Bridge/Source
  git diff --cached --relative=Plugins/UE_MCP_Bridge/ -- Plugins/UE_MCP_Bridge/Source > <this folder>\patches\NNNN-name.patch
  Remove-Item $env:GIT_INDEX_FILE; Remove-Item Env:GIT_INDEX_FILE
#>
param([switch]$Check, [switch]$Force)

$ErrorActionPreference = 'Stop'
$SetupDir = $PSScriptRoot
$PluginDir = (Resolve-Path (Join-Path $SetupDir '..\..')).Path
$PatchDir = Join-Path $SetupDir 'patches'

if (-not (Test-Path (Join-Path $PluginDir 'UE_MCP_Bridge.uplugin'))) {
    throw "UE_MCP_Bridge.uplugin not found in $PluginDir"
}

# The project root is the nearest folder above the plugin holding a .uproject
$ProjectDir = Split-Path $PluginDir -Parent
while ($ProjectDir -and -not (Get-ChildItem $ProjectDir -Filter *.uproject -File -ErrorAction SilentlyContinue)) {
    $ProjectDir = Split-Path $ProjectDir -Parent
}
if (-not $ProjectDir) { throw "No .uproject found above $PluginDir" }

# --- 1. Root files -------------------------------------------------------------------------------------------------------

$skip = @('setup-mcp.ps1', 'patches')
$copied = 0
$kept = 0
Get-ChildItem $SetupDir -Force | Where-Object { $skip -notcontains $_.Name } | ForEach-Object {
    $files = if ($_.PSIsContainer) { Get-ChildItem $_.FullName -Recurse -File -Force } else { @($_) }
    foreach ($file in $files) {
        $relative = $file.FullName.Substring($SetupDir.Length).TrimStart('\', '/')
        $dest = Join-Path $ProjectDir $relative
        if ((Test-Path $dest) -and -not $Force) {
            $kept++
            continue
        }
        if ($Check) {
            Write-Host "[would copy] $relative"
        } else {
            New-Item -ItemType Directory -Force (Split-Path $dest -Parent) | Out-Null
            Copy-Item $file.FullName $dest -Force
            Write-Host "[copy]  $relative" -ForegroundColor Green
        }
        $copied++
    }
}
Write-Host "Root files: $copied $(if ($Check) {'to copy'} else {'copied'}), $kept already present$(if ($kept -and -not $Force) {' (use -Force to overwrite)'})"

# --- 2. Bridge patches ---------------------------------------------------------------------------------------------------

# git takes patch paths from the repo root when run inside a repo, so prefix them with the plugin's place in it
Push-Location $PluginDir
try {
    $Prefix = (git rev-parse --show-prefix 2>$null)
    if ($LASTEXITCODE -ne 0) { $Prefix = '' }
} finally { Pop-Location }

function Invoke-GitApply([string[]]$ApplyArgs) {
    Push-Location $PluginDir
    try {
        [string[]]$dirArgs = @(if ($Prefix) { "--directory=$($Prefix.TrimEnd('/'))" })
        $out = & git apply @dirArgs @ApplyArgs 2>&1
        return @{ Ok = ($LASTEXITCODE -eq 0); Output = ($out | Out-String).Trim() }
    } finally { Pop-Location }
}

# Shipped sources are CRLF and patches are LF: patch in LF, then write everything the patch touches back as CRLF
function Set-LineEndings([string]$Path, [string]$Eol) {
    $text = [IO.File]::ReadAllText($Path)
    $lf = $text -replace "`r`n", "`n"
    $new = if ($Eol -eq 'CRLF') { $lf -replace "`n", "`r`n" } else { $lf }
    if ($new -ne $text) { [IO.File]::WriteAllText($Path, $new, [Text.UTF8Encoding]::new($false)) }
}

$patches = Get-ChildItem $PatchDir -Filter *.patch -ErrorAction SilentlyContinue | Sort-Object Name
if (-not $patches) { Write-Host "No patches in $PatchDir"; return }

$failed = 0
$addedSource = $false
foreach ($patch in $patches) {
    $files = Select-String -Path $patch.FullName -Pattern '^\+\+\+ b/(.+)$' | ForEach-Object { $_.Matches[0].Groups[1].Value }
    $existing = $files | ForEach-Object { Join-Path $PluginDir $_ } | Where-Object { Test-Path $_ }
    $existing | ForEach-Object { Set-LineEndings $_ 'LF' }
    try {
        if ((Invoke-GitApply @('--reverse', '--check', $patch.FullName)).Ok) {
            Write-Host "[skip]  $($patch.Name) (already applied)"
            continue
        }
        $probe = Invoke-GitApply @('--check', $patch.FullName)
        if (-not $probe.Ok) {
            Write-Host "[FAIL]  $($patch.Name): no longer applies to this bridge version; update the patch by hand" -ForegroundColor Red
            Write-Host $probe.Output
            $failed++
            continue
        }
        if ($Check) { Write-Host "[would apply] $($patch.Name)"; continue }
        $result = Invoke-GitApply @($patch.FullName)
        if (-not $result.Ok) { throw "git apply failed for $($patch.Name): $($result.Output)" }
        if (@($files).Count -gt @($existing).Count) { $addedSource = $true }
        Write-Host "[apply] $($patch.Name)" -ForegroundColor Green
    } finally {
        $files | ForEach-Object { Join-Path $PluginDir $_ } | Where-Object { Test-Path $_ } | ForEach-Object { Set-LineEndings $_ 'CRLF' }
    }
}

# UBT only rescans a module's file list when its Build.cs is newer than its cache
if ($addedSource) {
    Get-ChildItem (Join-Path $PluginDir 'Source') -Recurse -Filter *.Build.cs | ForEach-Object { $_.LastWriteTime = Get-Date }
    Write-Host 'Touched Build.cs files so UnrealBuildTool picks up new source files.'
}
if ($failed) { exit 1 }
