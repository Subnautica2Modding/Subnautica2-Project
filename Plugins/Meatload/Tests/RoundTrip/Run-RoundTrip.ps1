# Round-trip test for blueprint reconstruction, run against two copies of the game project:
#  SourceProject authors and snapshots the test blueprints, VerifyProject rebuilds their cooked versions.
#  Generated files (Specs, Golden) go in the source project's RoundTrip folder, reports in the verify project's.
#  0. build both projects so their module build IDs match the engine
#  0b. author the generated test blueprints from Authoring/suite.py (BPRoundTripAuthoring plugin)
#  1. snapshot the uncooked test blueprints in the source project (the golden files)
#  2. cook the source project so the test mod lands in its own chunk
#  3. copy only that chunk into the verify project's container folder
#  4. rebuild the cooked blueprints in the verify project and compare them to the golden files
param(
    [string]$SourceProject = (Join-Path $PSScriptRoot '..\..\..\..\..\BPRoundTripSource\Subnautica2.uproject'),
    [string]$VerifyProject = (Join-Path $PSScriptRoot '..\..\..\..\..\BPRoundTripVerify\Subnautica2.uproject'),
    [string]$Mod = 'BPRoundTrip',
    [int]$ChunkId = 1,
    [string]$Engine = 'F:\UnrealEngine',
    [switch]$SkipBuild,
    [switch]$SkipAuthor,
    [switch]$SkipSnapshot,
    [switch]$SkipCook,
    [switch]$SkipVerify
)
$ErrorActionPreference = 'Stop'

$SourceProject = (Resolve-Path $SourceProject).Path
$VerifyProject = (Resolve-Path $VerifyProject).Path
$SourceDir = Split-Path -Parent $SourceProject
$VerifyDir = Split-Path -Parent $VerifyProject
$Editor = Join-Path $Engine 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$RunUAT = Join-Path $Engine 'Engine\Build\BatchFiles\RunUAT.bat'
$GoldenDir = Join-Path $SourceDir 'RoundTrip\Golden'
$SpecsDir = Join-Path $SourceDir 'RoundTrip\Specs'
$ReportDir = Join-Path $VerifyDir 'RoundTrip\Reports'
$ContainerDir = Join-Path $VerifyDir 'RoundTripContainers'
$PaksDir = Join-Path $SourceDir 'Windows\Subnautica2\Content\Paks'

function Invoke-Step([string]$Name, [string]$Exe, [string[]]$Arguments, [switch]$AllowFailure) {
    Write-Host "=== $Name" -ForegroundColor Cyan
    & $Exe @Arguments 2>&1 | ForEach-Object {
        $line = "$_"
        if ($line -match 'LogMeatloadRoundTrip|LogBPRoundTripAuthor: (Error|Display: Built)|Error:|error |Result:|BUILD (SUCCESSFUL|FAILED)|LogCook: Display: Cook') { Write-Host $line }
    }
    if ($LASTEXITCODE -ne 0) {
        if (-not $AllowFailure) { throw "$Name failed with exit code $LASTEXITCODE" }
        Write-Host "$Name reported failures (exit code $LASTEXITCODE)" -ForegroundColor Yellow
    }
}

# Engine rebuilds change the engine build ID, so both projects' module manifests have to be rebuilt to match
if (-not $SkipBuild) {
    $BuildBat = Join-Path $Engine 'Engine\Build\BatchFiles\Build.bat'
    foreach ($project in $SourceProject, $VerifyProject) {
        Invoke-Step "Build $project" $BuildBat @('Subnautica2Editor', 'Win64', 'Development', "-Project=$project", '-WaitMutex')
    }
}

if (-not $SkipAuthor) {
    Write-Host "=== Generate specs" -ForegroundColor Cyan
    & python (Join-Path $PSScriptRoot 'Authoring\suite.py') $SpecsDir
    if ($LASTEXITCODE -ne 0) { throw "suite.py failed with exit code $LASTEXITCODE" }
    Invoke-Step 'Author test blueprints' $Editor @(
        $SourceProject, '-run=BPRoundTripAuthor', "-Specs=$SpecsDir",
        '-unattended', '-nop4', '-nosplash', '-stdout', '-FullStdOutLogOutput')
}

if (-not $SkipSnapshot) {
    Invoke-Step 'Snapshot source blueprints' $Editor @(
        $SourceProject, '-run=MeatloadRoundTrip', '-Snapshot', "-Path=/Game/Mods/$Mod", "-Out=$GoldenDir",
        '-unattended', '-nop4', '-nosplash', '-stdout', '-FullStdOutLogOutput')
}

if (-not $SkipCook) {
    Invoke-Step 'Cook source project' $RunUAT @(
        'BuildCookRun', "-project=$SourceProject", '-platform=Win64', '-clientconfig=Shipping',
        '-cook', '-stage', '-pak', '-iostore', '-SkipStagingTargets',
        '-archive', "-archivedirectory=$SourceDir", '-nocompileeditor', '-nop4', '-utf8output', '-unattended')

    $chunkFiles = Get-ChildItem $PaksDir -Filter "pakchunk$ChunkId-*"
    if ($chunkFiles.Count -eq 0) { throw "No pakchunk$ChunkId files in $PaksDir. Is the mod's PAL ChunkId $ChunkId?" }
    if (Test-Path $ContainerDir) { Get-ChildItem $ContainerDir -File | Remove-Item -Force }
    New-Item -ItemType Directory -Force $ContainerDir | Out-Null
    $chunkFiles | Copy-Item -Destination $ContainerDir
    Write-Host "Copied $($chunkFiles.Count) chunk file(s) to $ContainerDir"
}

if (-not $SkipVerify) {
    Invoke-Step 'Rebuild and compare' $Editor @(
        $VerifyProject, '-run=MeatloadRoundTrip', '-Verify', "-Golden=$GoldenDir", '-OutPath=/Game/RoundTripOut', "-Report=$ReportDir",
        '-unattended', '-nop4', '-nosplash', '-stdout', '-FullStdOutLogOutput') -AllowFailure
    Get-Content (Join-Path $ReportDir 'summary.md')
}
