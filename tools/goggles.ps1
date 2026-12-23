# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Put this mod on the goggles from a tinkerglass checkout, with every check first and a Yes/No
# before anything changes on the goggles. The VS Code tasks in .vscode/tasks.json run it.
#
#   -Action Try      temporary install in RAM (tg dev push): a restart brings back what is on
#                    /vendor. Run it again after each change: the running session switches over.
#   -Action Install  persistent install on /vendor (tg dev build --core-only, tg dev pack,
#                    tg mod plan, tg mod apply), the way docs/mods.md describes for a mod ZIP.
#   -Action EndTry   end the temporary install now (tg dev push --undo), as a restart would.
#   -Action Logs     follow the mod's log (tg logs -f); end it with Ctrl+C.
#   -Action StopAdb  only stop the adb server.
#
# Every action stops the adb server when it ends, so the tinkerglass web app (WebUSB) can connect.
# A task ended by VS Code's bin icon is killed before it can: run StopAdb then.
#
# The tinkerglass checkout: -TgDir, else $env:TINKERGLASS_DIR, else ..\Tinkerglass\tinkerglass or
# ..\tinkerglass beside this repository. This repository must be linked in as
# mods-external\<id> (a junction); the script offers to make the link.
#
# Windows PowerShell 5.1: keep this file ASCII (it is read in the ANSI code page without a BOM).

param(
    [Parameter(Mandatory = $true)][ValidateSet('Try', 'Install', 'EndTry', 'Logs', 'StopAdb')][string]$Action,
    [string]$TgDir
)

$ErrorActionPreference = 'Continue'   # native stderr must not end the script; exit codes are checked
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch {}
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$Repo = Split-Path -Parent $PSScriptRoot
$ModId = (Get-Content -Raw -Path (Join-Path $Repo 'mod.json') | ConvertFrom-Json).id

function Write-Step([string]$s) { Write-Host ''; Write-Host "== $s" -ForegroundColor Cyan }
function Write-Ok([string]$s) { Write-Host "  ok    $s" -ForegroundColor Green }
function Write-Warn([string]$s) { Write-Host "  WARN  $s" -ForegroundColor Yellow }
function Stop-Run([string]$s) {
    Write-Host ''
    Write-Host "STOPPED: $s" -ForegroundColor Red
    Write-Host 'Nothing was changed on the goggles by this step.' -ForegroundColor Red
    exit 1
}

# Yes/No, No by default: only y or yes goes on
function Confirm-Step([string]$question) {
    Write-Host ''
    $a = Read-Host "$question [y/N]"
    return ($a -match '^\s*(y|yes)\s*$')
}

# Runs tg from the checkout, shows its output as it comes and returns it with the exit code
function Invoke-Tg([string[]]$TgArgs, [switch]$Quiet) {
    $lines = New-Object System.Collections.Generic.List[string]
    & node (Join-Path $TgDir 'bin\tg.js') @TgArgs 2>&1 | ForEach-Object {
        $s = "$_"
        if (-not $Quiet) { Write-Host "  $s" }
        $lines.Add($s)
    }
    return [pscustomobject]@{ Code = $LASTEXITCODE; Lines = $lines.ToArray(); Text = ($lines.ToArray() -join "`n") }
}

# ---- checks: this PC ---------------------------------------------------------------------------

function Find-Checkout {
    $cands = @()
    if ($TgDir) { $cands += $TgDir }
    if ($env:TINKERGLASS_DIR) { $cands += $env:TINKERGLASS_DIR }
    $parent = Split-Path -Parent $Repo
    $cands += (Join-Path $parent 'Tinkerglass\tinkerglass'), (Join-Path $parent 'tinkerglass')
    foreach ($c in $cands) {
        if ($c -and (Test-Path (Join-Path $c 'bin\tg.js')) -and (Test-Path (Join-Path $c 'contract\device.json'))) {
            return (Resolve-Path $c).Path
        }
    }
    Stop-Run "no tinkerglass checkout found (tried: $($cands -join '; ')). Clone it and pass -TgDir or set TINKERGLASS_DIR."
}

function Test-Pc {
    Write-Step 'This PC'
    $node = Get-Command node -ErrorAction SilentlyContinue
    if (-not $node) { Stop-Run 'Node.js is not installed (tinkerglass needs Node 24 or newer).' }
    $v = (& node --version) -replace '^v', ''
    if ([int]($v.Split('.')[0]) -lt 24) { Stop-Run "Node $v is too old: tinkerglass needs 24 or newer." }
    Write-Ok "node $v"
    Write-Ok "tinkerglass checkout: $TgDir"
    if (-not (Test-Path (Join-Path $TgDir 'node_modules'))) {
        Stop-Run "the checkout's packages are not installed: run 'corepack pnpm install' in $TgDir"
    }

    # the mod must be this repository, linked in, not an old copy
    $link = Join-Path $TgDir "mods-external\$ModId"
    $item = Get-Item -Force -LiteralPath $link -ErrorAction SilentlyContinue
    $target = if ($item -and $item.Target) { "$(@($item.Target)[0])" -replace '^\\\\\?\\', '' } else { '' }
    if ($item -and ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
        ($target.TrimEnd('\') -ne $Repo.TrimEnd('\'))) {
        # a link left from an earlier place of this repository (renamed or moved folder)
        Write-Warn "$link links to $target, not to this repository."
        if (-not (Confirm-Step "Point it at this repository instead ($Repo)? Only the link changes.")) { Stop-Run 'the mod is linked elsewhere.' }
        cmd /c rmdir "$link" | Out-Null    # removes the junction itself, never what it points to
        if (Test-Path -LiteralPath $link) { Stop-Run "could not remove the old link $link." }
    }
    if (-not (Test-Path (Join-Path $link 'mod.json'))) {
        Write-Warn "$link does not exist: tg cannot see this mod."
        if (-not (Confirm-Step "Link it to this repository (a junction: $link -> $Repo)?")) { Stop-Run 'the mod is not linked into the checkout.' }
        New-Item -ItemType Directory -Force (Join-Path $TgDir 'mods-external') | Out-Null
        New-Item -ItemType Junction -Path $link -Target $Repo | Out-Null
    }
    $a = (Get-FileHash (Join-Path $link 'mod.json')).Hash
    $b = (Get-FileHash (Join-Path $Repo 'mod.json')).Hash
    if ($a -ne $b) { Stop-Run "$link is not this repository (its mod.json differs). Remove it and run again to link this one." }
    Write-Ok "mods-external\$ModId is this repository"

    # adb: on PATH, or the SDK's platform-tools; tg also reads $env:ADB
    $adb = Get-Command adb -ErrorAction SilentlyContinue
    $adbPath = if ($adb) { $adb.Source } else { $null }
    if (-not $adbPath) {
        foreach ($sdk in @($env:ANDROID_HOME, $env:ANDROID_SDK_ROOT, (Join-Path $env:LOCALAPPDATA 'Android\Sdk'))) {
            if ($sdk -and (Test-Path (Join-Path $sdk 'platform-tools\adb.exe'))) { $adbPath = Join-Path $sdk 'platform-tools\adb.exe'; break }
        }
    }
    if (-not $adbPath) { Stop-Run 'adb not found: install the Android SDK platform-tools.' }
    $env:ADB = $adbPath
    $env:Path = (Split-Path -Parent $adbPath) + ';' + $env:Path
    Write-Ok "adb: $adbPath"
    return $adbPath
}

# ---- checks: the goggles -----------------------------------------------------------------------

# Waits until adb sees a ready device again (a stopped or started session can drop USB for a moment)
function Wait-Adb([string]$adbPath, [int]$seconds = 45) {
    $until = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $until) {
        $ready = @(& $adbPath devices 2>&1 | ForEach-Object { "$_" } | Where-Object { $_ -match '^\S+\s+device$' })
        if ($ready.Count -eq 1) { return $true }
        Start-Sleep -Seconds 2
    }
    return $false
}

# Ending a try stops the session: the stock UI runs and tinkerglass only comes back with
# tg start or the next power-on (tgd's leave-ram), so Start-Session runs tg start right after.
function Invoke-Undo([string]$adbPath) {
    $u = Invoke-Tg @('dev', 'push', '--undo')
    if ($u.Code -ne 0) { Stop-Run 'ending the temporary install failed (output above).' }
    if (-not (Wait-Adb $adbPath)) { Stop-Run 'the goggles did not come back over USB after the try ended: unplug and plug in, then run the task again.' }
}

# tinkerglass again from what is on /vendor, as at power-on
function Start-Session([string]$adbPath) {
    Write-Step 'Starting tinkerglass from /vendor (tg start)'
    $r = Invoke-Tg @('start')
    if ($r.Code -ne 0) { Stop-Run 'tg start failed (output above). Power the goggles off and on: tinkerglass starts at boot.' }
    if (-not (Wait-Adb $adbPath)) { Write-Warn 'the goggles have not come back over USB yet; tinkerglass may still be starting.'; return }
    Write-Host ''
    Write-Host 'tinkerglass runs again with what is on /vendor.' -ForegroundColor Green
}

function Test-Goggles([string]$adbPath) {
    Write-Step 'The goggles'
    & $adbPath start-server 2>&1 | Out-Null
    $devs = @(& $adbPath devices 2>&1 | ForEach-Object { "$_" } | Where-Object { $_ -match '^\S+\s+(device|unauthorized|offline|no permissions|recovery|sideload)' })
    if ($devs.Count -eq 0) { Stop-Run 'no goggles over USB: connect them with a data cable, switched on, and wait until Windows has found them.' }
    $ready = @($devs | Where-Object { $_ -match '\sdevice$' })
    $other = @($devs | Where-Object { $_ -notmatch '\sdevice$' })
    foreach ($o in $other) { Write-Warn "adb: $o" }
    if ($ready.Count -eq 0) { Stop-Run 'the goggles are connected but adb cannot use them (see above): unplug and plug in again.' }
    if ($ready.Count -gt 1) { Stop-Run "more than one adb device is connected ($($ready.Count)): leave only the goggles connected." }
    Write-Ok 'adb sees one device'

    $d = Invoke-Tg @('doctor') -Quiet
    $rows = @{}
    foreach ($l in $d.Lines) {
        if ($l -match '^(ok|WARN|FAIL|fail|warn|error|ERROR)\s+(.+?)\s{2,}(.*)$') { $rows[$Matches[2].Trim()] = @($Matches[1], $Matches[3]) }
    }
    $need = @('node', 'dependencies', 'adb', 'ndk', 'goggles', 'firmware', 'tinkerglass')
    $info = @{}
    foreach ($n in $need) {
        $key = $rows.Keys | Where-Object { $_ -like "$n*" } | Select-Object -First 1
        if (-not $key) { Write-Host ($d.Lines -join "`n"); Stop-Run "tg doctor did not report '$n' (output above)." }
        $state, $value = $rows[$key]
        if ($state -ne 'ok') { Write-Host ($d.Lines -join "`n"); Stop-Run "tg doctor: $key is $state ($value)." }
        Write-Ok "$key  $value"
        $info[$n] = $value
    }
    if ($info.firmware -notmatch '\((zv\d+),\s*supported') { Stop-Run "the goggles' firmware is not supported: $($info.firmware)" }
    $platform = $Matches[1]
    $installed = if ($info.tinkerglass -match '^(\S+)') { $Matches[1] } else { '?' }

    $s = Invoke-Tg @('status') -Quiet
    $temporary = [bool]($s.Lines | Where-Object { $_ -match '^\s*temporary\s+.*in RAM' })
    if ($temporary) { Write-Ok 'a temporary install is running (a restart brings back what is on /vendor)' }
    else { Write-Ok 'no temporary install: the goggles run what is on /vendor' }
    return [pscustomobject]@{ Platform = $platform; Installed = $installed; Temporary = $temporary }
}

# Every preview and install downloads each installed mod's release from GitHub again; without a
# token GitHub allows 60 requests an hour, and a 403 midway is what that looks like.
function Test-GitHub {
    Write-Step 'GitHub (the releases of your installed mods are downloaded again)'
    $m = Invoke-Tg @('mod', 'installed') -Quiet
    $repos = @($m.Lines | Where-Object { $_ -match 'https://github\.com/' }).Count
    $need = 4 * $repos + 2              # measured: a preview reads 2 per mod, the install as many again
    try {
        $h = @{ 'User-Agent' = 'tinkerglass-mod-tasks' }
        if ($env:GITHUB_TOKEN) { $h['Authorization'] = "Bearer $env:GITHUB_TOKEN" }
        $rl = Invoke-RestMethod -Uri 'https://api.github.com/rate_limit' -Headers $h -TimeoutSec 15
        $left = [int]$rl.resources.core.remaining
        $reset = [DateTimeOffset]::FromUnixTimeSeconds([int64]$rl.resources.core.reset).LocalDateTime.ToString('HH:mm')
    } catch {
        Write-Warn "cannot reach api.github.com ($($_.Exception.Message)): the downloads may fail."
        if (-not (Confirm-Step 'Go on anyway?')) { Stop-Run 'GitHub unreachable.' }
        return
    }
    $who = if ($env:GITHUB_TOKEN) { 'with GITHUB_TOKEN' } else { 'without a token' }
    if ($left -lt $need) {
        Write-Warn "GitHub allows $left more requests $who until $reset; $repos installed mods need about $need."
        Write-Warn 'Wait until then, or set GITHUB_TOKEN (a fine-grained token, public repositories read-only).'
        if (-not (Confirm-Step 'Go on anyway?')) { Stop-Run 'GitHub request limit.' }
    } else { Write-Ok "$left GitHub requests left $who ($repos installed mods need about $need)" }
}

# The plan's lines that take something away or change a mod's source are shown in color
function Show-Plan([string[]]$lines) {
    Write-Step 'The plan'
    foreach ($l in $lines) {
        if ($l -match '^(remove|drop)\b') { Write-Host "  $l" -ForegroundColor Red }
        elseif ($l -match '^(keep)\b') { Write-Host "  $l" -ForegroundColor DarkGray }
        elseif ($l -match '^(add|update|replace)') { Write-Host "  $l" -ForegroundColor Green }
        elseif ($l -match '^warning') { Write-Host "  $l" -ForegroundColor Yellow }
        else { Write-Host "  $l" }
    }
    $removed = @($lines | Where-Object { $_ -match '^(remove|drop)\b' })
    if ($removed.Count) { Write-Warn "$($removed.Count) mod(s) would be REMOVED (red above)." }
}

# ---- actions -----------------------------------------------------------------------------------

function Invoke-Try($g) {
    Test-GitHub
    Write-Step "Preview: temporary install of $ModId (builds it first)"
    $p = Invoke-Tg @('dev', 'push', $ModId, '--allow-untrusted', '--preview') -Quiet
    if ($p.Code -ne 0) { Write-Host $p.Text; Stop-Run 'the preview failed (output above).' }
    $hash = if ($p.Text -match '--confirm=([0-9a-f]{64})') { $Matches[1] } else { $null }
    if (-not $hash) { Write-Host $p.Text; Stop-Run 'the preview gave no confirmation (output above).' }
    Show-Plan $p.Lines
    if (-not ($p.Lines | Where-Object { $_ -match "^\S+ ${ModId}: .*local directory" })) {
        Stop-Run "the plan does not put $ModId from this checkout on the goggles."
    }
    Write-Host ''
    Write-Host 'A temporary install runs from RAM: a restart, or the "End try" task, brings back what is on /vendor.'
    if (-not (Confirm-Step 'Install this plan on the goggles now (temporary)?')) { Write-Host 'Not installed; the goggles are unchanged.'; exit 0 }

    Write-Step 'Temporary install'
    $r = Invoke-Tg @('dev', 'push', $ModId, '--allow-untrusted', "--confirm=$hash")
    if ($r.Code -ne 0) {
        if ($r.Text -match 'confirmation') { Stop-Run 'the goggles or the build changed since the preview: run the task again.' }
        Stop-Run 'the temporary install failed (output above).'
    }
    Write-Host ''
    Write-Host 'Done. Unplug USB to record (the SD card is the PC''s while connected), then run "Goggles: Logs".' -ForegroundColor Green
}

function Invoke-EndTry($g) {
    if (-not $g.Temporary) { Write-Host 'No temporary install is running; nothing to end.'; exit 0 }
    Write-Host 'Ending the temporary install stops tinkerglass; this task then starts it again (tg start)'
    Write-Host 'with what is on /vendor. Mods that were only in the try, like this one, are gone until the next Try or Install.'
    if (-not (Confirm-Step 'End the temporary install and start tinkerglass from /vendor?')) { Write-Host 'Unchanged.'; exit 0 }
    Invoke-Undo $env:ADB
    Start-Session $env:ADB
}

function Invoke-Install($g) {
    if ($g.Temporary) {
        Write-Warn 'A temporary install is running. A persistent plan must start from what is on /vendor (docs/mods.md).'
        Write-Warn 'Ending it stops tinkerglass until the install below (or tg start) runs it again.'
        if (-not (Confirm-Step 'End the temporary install first (tg dev push --undo)?')) { Stop-Run 'a temporary install is running.' }
        Invoke-Undo $env:ADB
        $script:EndedTry = $true
        $g = Test-Goggles $env:ADB
        if ($g.Temporary) { Stop-Run 'the temporary install is still running.' }
    }
    Test-GitHub

    $outDir = Join-Path $TgDir "out\install-$ModId"
    if (Test-Path $outDir) { Remove-Item -Recurse -Force $outDir }
    New-Item -ItemType Directory -Force $outDir | Out-Null

    Write-Step 'Build: the platform alone (tg dev build --core-only)'
    $b = Invoke-Tg @('dev', 'build', '--core-only', "--out=$outDir") -Quiet
    $core = Get-ChildItem $outDir -Filter 'tinkerglass-*.zip' | Sort-Object LastWriteTime | Select-Object -Last 1
    if ($b.Code -ne 0 -or -not $core) { Write-Host $b.Text; Stop-Run 'the platform build failed (output above).' }
    Write-Ok $core.Name
    if ($core.Name -notmatch [regex]::Escape($g.Installed)) {
        Write-Warn "the goggles run tinkerglass $($g.Installed), this checkout builds $($core.BaseName -replace '^tinkerglass-', ''):"
        Write-Warn 'installing would also change the platform. Check out the matching commit if that is not what you want.'
    }

    Write-Step "Build: the mod's release ZIP (tg dev pack --platform=$($g.Platform))"
    $k = Invoke-Tg @('dev', 'pack', "--dir=$Repo", "--platform=$($g.Platform)") -Quiet
    $zip = $k.Lines | Where-Object { $_ -match '\.zip\s*$' } | Select-Object -Last 1
    if ($k.Code -ne 0 -or -not $zip) { Write-Host $k.Text; Stop-Run "packing the mod failed (output above). Is $($g.Platform) in mod.json's platforms?" }
    $zip = $zip.Trim()
    if (-not [IO.Path]::IsPathRooted($zip)) { $zip = Join-Path $TgDir $zip }
    $modZip = Join-Path $outDir (Split-Path -Leaf $zip)
    Copy-Item $zip $modZip -Force
    Write-Ok (Split-Path -Leaf $modZip)

    Write-Step 'Preview: persistent install (tg mod plan)'
    $planArgs = @('--bundle=' + $core.FullName, '--allow-untrusted', $modZip)
    $p = Invoke-Tg (@('mod', 'plan') + $planArgs) -Quiet
    if ($p.Code -ne 0) { Write-Host $p.Text; Stop-Run 'the preview failed (output above).' }
    $hash = if ($p.Text -match '--confirm=([0-9a-f]{64})') { $Matches[1] } else { $null }
    if (-not $hash) { Write-Host $p.Text; Stop-Run 'the preview gave no confirmation (output above).' }
    Show-Plan ($p.Lines | Where-Object { $_ -notmatch 'to install this exact plan' })

    Write-Host ''
    Write-Host 'This writes to /vendor and survives restarts. Keep the goggles powered and connected until it says healthy;' -ForegroundColor Yellow
    Write-Host 'tinkerglass checks the new install and goes back to the previous one if it is not healthy.' -ForegroundColor Yellow
    if (-not (Confirm-Step 'Install this plan PERSISTENTLY on the goggles now?')) {
        Write-Host 'Not installed; /vendor is unchanged.'
        if ($script:EndedTry) { Start-Session $env:ADB }
        exit 0
    }

    Write-Step 'Persistent install (tg mod apply)'
    $r = Invoke-Tg (@('mod', 'apply') + $planArgs + @("--confirm=$hash"))
    if ($r.Code -ne 0) {
        if ($r.Text -match 'confirmation') { Stop-Run 'the goggles or the build changed since the preview: run the task again.' }
        Stop-Run 'the install failed (output above).'
    }
}

# ---- main --------------------------------------------------------------------------------------

$script:EndedTry = $false
$TgDir = Find-Checkout
Push-Location $TgDir
try {
    $adbPath = Test-Pc
    if ($Action -eq 'StopAdb') { exit 0 }    # the finally below stops it
    if ($Action -eq 'Logs') {
        Write-Step "Log of $ModId (Ctrl+C ends it)"
        & node (Join-Path $TgDir 'bin\tg.js') logs -f "--mod=$ModId"
        exit $LASTEXITCODE
    }
    $g = Test-Goggles $adbPath
    switch ($Action) {
        'Try' { Invoke-Try $g }
        'Install' { Invoke-Install $g }
        'EndTry' { Invoke-EndTry $g }
    }
} finally {
    # The adb server holds the goggles' USB interface, and while it runs the tinkerglass web app
    # (WebUSB) cannot connect: stop it whatever way the task ends (done, No, an error, Ctrl+C).
    if ($env:ADB -and (Test-Path $env:ADB)) {
        & $env:ADB kill-server 2>&1 | Out-Null
        Write-Host ''
        Write-Host 'adb stopped: the tinkerglass web app can connect to the goggles now.' -ForegroundColor DarkGray
    }
    Pop-Location
}
