# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Publish a release the way docs/mods.md describes: push main, let CI (.github/workflows/ci.yml)
# pass, then push the tag v<version of mod.json>. The tag's CI run tests, builds and signs
# tinkerglass-mod.zip, publishes the GitHub release and announces it to api.tinkerglass.org.
# The VS Code task "GitHub: Publish release" runs it.
#
# Every check comes first, and each step that changes GitHub asks Yes/No (No by default):
#   1. this repository: on main, nothing uncommitted, not behind origin/main;
#   2. the version: SemVer, its tag not used yet, locally or on GitHub;
#   3. GitHub: the repository is public and has the tinkerglass-mod topic (the proxy refuses
#      repositories without it);
#   4. main pushed (asks first) and its CI run passed (waits for it);
#   5. the tag pushed (asks first), then its release run is followed to the end.
# Run it again at any point: it picks up where it stopped.
#
# GitHub's API is read without a token (60 requests an hour) unless GITHUB_TOKEN is set.
# git push uses your usual git credentials (Git Credential Manager).
#
# Windows PowerShell 5.1: keep this file ASCII (it is read in the ANSI code page without a BOM).

$ErrorActionPreference = 'Continue'   # native stderr must not end the script; exit codes are checked
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch {}
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$Repo = Split-Path -Parent $PSScriptRoot
Set-Location $Repo
$Manifest = Get-Content -Raw -Path (Join-Path $Repo 'mod.json') | ConvertFrom-Json
$Workflow = 'Build and release'     # ci.yml's name
$PollSeconds = 30
$WaitMinutes = 30

function Write-Step([string]$s) { Write-Host ''; Write-Host "== $s" -ForegroundColor Cyan }
function Write-Ok([string]$s) { Write-Host "  ok    $s" -ForegroundColor Green }
function Write-Warn([string]$s) { Write-Host "  WARN  $s" -ForegroundColor Yellow }
function Write-Info([string]$s) { Write-Host "        $s" }
function Stop-Run([string]$s, [string]$changed = 'Nothing more was changed on GitHub.') {
    Write-Host ''
    Write-Host "STOPPED: $s" -ForegroundColor Red
    Write-Host $changed -ForegroundColor Red
    exit 1
}

# Yes/No, No by default: only y or yes goes on
function Confirm-Step([string]$question) {
    Write-Host ''
    $a = Read-Host "$question [y/N]"
    return ($a -match '^\s*(y|yes)\s*$')
}

function Invoke-Git([string[]]$GitArgs, [switch]$Show) {
    $lines = @(& git @GitArgs 2>&1 | ForEach-Object { "$_" })
    if ($Show) { $lines | ForEach-Object { Write-Info $_ } }
    return [pscustomobject]@{ Code = $LASTEXITCODE; Lines = $lines; Text = ($lines -join "`n").Trim() }
}

$Headers = @{ 'User-Agent' = 'tinkerglass-mod-tasks'; 'Accept' = 'application/vnd.github+json' }
if ($env:GITHUB_TOKEN) { $Headers['Authorization'] = "Bearer $env:GITHUB_TOKEN" }

# GET from the GitHub API: the object, $null for 404; anything else stops
function Get-GitHub([string]$path) {
    try {
        return Invoke-RestMethod -Uri "https://api.github.com/$path" -Headers $Headers -TimeoutSec 20
    } catch {
        $code = 0
        if ($_.Exception.Response) { $code = [int]$_.Exception.Response.StatusCode }
        if ($code -eq 404) { return $null }
        Stop-Run "GitHub API $path answered: $($_.Exception.Message)"
    }
}

# The newest run of ci.yml for this commit on this branch or tag, or $null
function Get-Run([string]$sha, [string]$ref) {
    $runs = Get-GitHub "repos/$Slug/actions/runs?head_sha=$sha&event=push&per_page=20"
    if (-not $runs) { return $null }
    return @($runs.workflow_runs | Where-Object { $_.name -eq $Workflow -and $_.head_branch -eq $ref } |
        Sort-Object created_at -Descending) | Select-Object -First 1
}

# Follows the run until it ends: its conclusion ('success', 'failure', ...) or 'timeout'
function Wait-Run([string]$sha, [string]$ref, [string]$what) {
    $until = (Get-Date).AddMinutes($WaitMinutes)
    $last = ''
    Write-Info "Following the $what run (every $PollSeconds s, up to $WaitMinutes min; Ctrl+C leaves it running on GitHub)."
    while ((Get-Date) -lt $until) {
        $run = Get-Run $sha $ref
        $state = if ($run) { "$($run.status)" } else { 'not started yet' }
        if ($state -ne $last) { Write-Info ("{0}  {1}" -f (Get-Date).ToString('HH:mm:ss'), $state); $last = $state }
        if ($run -and $run.status -eq 'completed') {
            Write-Info "run: $($run.html_url)"
            return "$($run.conclusion)"
        }
        Start-Sleep -Seconds $PollSeconds
    }
    return 'timeout'
}

# ---- 1. this repository ------------------------------------------------------------------------

Write-Step "This repository ($($Manifest.id))"
if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Stop-Run 'git is not on the PATH.' 'Nothing was changed.' }
$branch = (Invoke-Git @('symbolic-ref', '--quiet', '--short', 'HEAD')).Text   # works before the first commit too
if ($branch -ne 'main') { Stop-Run "on branch '$branch': releases are made from main." 'Nothing was changed.' }
Write-Ok 'on main'
$dirty = (Invoke-Git @('status', '--porcelain')).Lines | Where-Object { $_ }
if ($dirty) {
    $dirty | Select-Object -First 15 | ForEach-Object { Write-Info $_ }
    Stop-Run 'there are uncommitted changes (above): commit them, or leave them out of the release (git stash).' 'Nothing was changed.'
}
Write-Ok 'nothing uncommitted'
if ((Invoke-Git @('rev-parse', '--verify', '--quiet', 'HEAD')).Code -ne 0) { Stop-Run 'no commits yet: commit first.' 'Nothing was changed.' }
$url = (Invoke-Git @('remote', 'get-url', 'origin')).Text
if ($url -notmatch 'github\.com[/:]([^/]+)/([^/]+?)(\.git)?/?$') { Stop-Run "origin is not a GitHub repository: $url" 'Nothing was changed.' }
$Slug = "$($Matches[1])/$($Matches[2])"
Write-Ok "origin: $Slug"
$f = Invoke-Git @('fetch', '--tags', '--prune', 'origin')
if ($f.Code -ne 0) { $f.Lines | ForEach-Object { Write-Info $_ }; Stop-Run 'git fetch origin failed.' 'Nothing was changed.' }
$Sha = (Invoke-Git @('rev-parse', 'HEAD')).Text
$hasRemote = (Invoke-Git @('rev-parse', '--verify', '--quiet', 'refs/remotes/origin/main')).Code -eq 0
$ahead = @()
if ($hasRemote) {
    if ((Invoke-Git @('merge-base', '--is-ancestor', 'origin/main', 'HEAD')).Code -ne 0) {
        Stop-Run 'origin/main has commits this main does not: pull them first (git pull --rebase).' 'Nothing was changed.'
    }
    $ahead = @((Invoke-Git @('log', '--oneline', 'origin/main..HEAD')).Lines | Where-Object { $_ })
} else {
    $ahead = @((Invoke-Git @('log', '--oneline', 'HEAD')).Lines | Where-Object { $_ })
}
if ($ahead.Count) { Write-Ok "$($ahead.Count) commit(s) not on GitHub yet" } else { Write-Ok 'main is on GitHub' }

# ---- 2. the version ----------------------------------------------------------------------------

Write-Step 'Version'
$version = "$($Manifest.version)"
if ($version -notmatch '^\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?$') { Stop-Run "mod.json version '$version' is not SemVer (1.2.3)." 'Nothing was changed.' }
$Tag = "v$version"
if ($version -match '-') {
    Write-Warn "$version is a prerelease: installs accept it only where a version range names prereleases."
    if (-not (Confirm-Step 'Release a prerelease anyway?')) { Stop-Run 'prerelease version.' 'Nothing was changed.' }
}
$remoteTag = (Invoke-Git @('ls-remote', '--tags', 'origin', "refs/tags/$Tag")).Text
if ($remoteTag) { Stop-Run "$Tag is already on GitHub: raise version in mod.json for a new release." 'Nothing was changed.' }
$localTag = Invoke-Git @('rev-parse', '--verify', '--quiet', "refs/tags/$Tag^{commit}")
if ($localTag.Code -eq 0 -and $localTag.Text -ne $Sha) {
    Stop-Run "a local tag $Tag points at another commit ($($localTag.Text.Substring(0,7))): remove it (git tag -d $Tag) or raise the version." 'Nothing was changed.'
}
$tags = @((Invoke-Git @('tag', '--list', 'v*', '--sort=-v:refname')).Lines | Where-Object { $_ })
$prev = if ($tags.Count) { ($tags | Where-Object { $_ -ne $Tag } | Select-Object -First 1) } else { $null }
Write-Ok "mod.json $version -> tag $Tag (previous: $(if ($prev) { $prev } else { 'none, first release' }))"
Write-Info "maturity: $($Manifest.maturity); platforms: $(($Manifest.platforms.PSObject.Properties | ForEach-Object { "$($_.Name) $($_.Value)" }) -join ', ')"

# ---- 3. GitHub ---------------------------------------------------------------------------------

Write-Step 'GitHub'
$rl = Get-GitHub 'rate_limit'
$left = [int]$rl.resources.core.remaining
$who = if ($env:GITHUB_TOKEN) { 'with GITHUB_TOKEN' } else { 'without a token' }
if ($left -lt 40) {
    $reset = [DateTimeOffset]::FromUnixTimeSeconds([int64]$rl.resources.core.reset).LocalDateTime.ToString('HH:mm')
    Write-Warn "only $left GitHub API requests left $who until $($reset): following CI may run out (it then stops; run again later)."
} else { Write-Ok "$left GitHub API requests left $who" }
$gh = Get-GitHub "repos/$Slug"
if (-not $gh) { Stop-Run "github.com/$Slug not found (or private and no GITHUB_TOKEN can read it)." 'Nothing was changed.' }
if ($gh.private) { Stop-Run "$Slug is private: the proxy and the app read public repositories only." 'Nothing was changed.' }
Write-Ok "$Slug is public"
if (@($gh.topics) -notcontains 'tinkerglass-mod') {
    Write-Info "On https://github.com/$Slug click the gear beside About and add the topic: tinkerglass-mod"
    Stop-Run 'the repository lacks the tinkerglass-mod topic, so the proxy would refuse the release.' 'Nothing was changed.'
}
Write-Ok 'topic tinkerglass-mod'
if (Get-GitHub "repos/$Slug/releases/tags/$Tag") { Stop-Run "a GitHub release $Tag already exists: raise the version in mod.json." 'Nothing was changed.' }
Write-Ok "no release $Tag yet"

# ---- 4. main pushed, its CI passed -------------------------------------------------------------

Write-Step 'main and its CI run'
if ($ahead.Count) {
    $ahead | Select-Object -First 20 | ForEach-Object { Write-Info $_ }
    if (-not (Confirm-Step "Push these commit(s) to origin main ($Slug)? CI then builds and tests them; nothing is released yet.")) {
        Stop-Run 'not pushed.' 'Nothing was changed.'
    }
    $p = Invoke-Git @('push', '-u', 'origin', 'main') -Show
    if ($p.Code -ne 0) { Stop-Run 'git push origin main failed (above).' 'Nothing was changed.' }
    Write-Ok 'main pushed'
}
$run = Get-Run $Sha 'main'
if ($run -and $run.status -eq 'completed') {
    $result = "$($run.conclusion)"
    Write-Info "run: $($run.html_url)"
} else {
    $result = Wait-Run $Sha 'main' 'main CI'
}
switch ($result) {
    'success' { Write-Ok "CI passed on $($Sha.Substring(0,7))" }
    'timeout' { Stop-Run "CI on main did not finish within $WaitMinutes min: see https://github.com/$Slug/actions and run this task again." 'main is pushed; no tag was made.' }
    default {
        if (-not $run -and -not (Get-Run $Sha 'main')) {
            Write-Info "Is Actions enabled? https://github.com/$Slug/settings/actions"
        }
        Stop-Run "CI on main ended '$result': fix it, commit, and run this task again." 'main is pushed; no tag was made.'
    }
}

# ---- 5. the tag: the release -------------------------------------------------------------------

Write-Step "Release $Tag"
Write-Info "commit:   $Sha"
Write-Info "tag:      $Tag (annotated: $($Manifest.name) $version)"
Write-Info 'then CI:  tests, builds tinkerglass-mod.zip with the NDK, signs its provenance, publishes the'
Write-Info "          GitHub release $Tag and announces it to api.tinkerglass.org (the mod catalog)."
Write-Info 'A published release cannot be quietly taken back: users may install it at once.'
if (-not (Confirm-Step "Create tag $Tag on $($Sha.Substring(0,7)) and push it to $Slug, publishing the release?")) {
    Stop-Run 'not released.' 'main is pushed; no tag was made.'
}
$made = $false
if ($localTag.Code -ne 0) {
    $t = Invoke-Git @('tag', '-a', $Tag, '-m', "$($Manifest.name) $version") -Show
    if ($t.Code -ne 0) { Stop-Run "git tag $Tag failed (above)." 'main is pushed; no tag was made.' }
    $made = $true
}
$p = Invoke-Git @('push', 'origin', "refs/tags/$Tag") -Show
if ($p.Code -ne 0) {
    if ($made) { Invoke-Git @('tag', '-d', $Tag) | Out-Null; Write-Info "the local tag $Tag was removed again, so a new run starts clean" }
    Stop-Run "git push of $Tag failed (above)." 'main is pushed; the tag is not on GitHub.'
}
Write-Ok "$Tag pushed: the release run starts"

$result = Wait-Run $Sha $Tag 'release'
if ($result -ne 'success') {
    Stop-Run "the release run ended '$result': see https://github.com/$Slug/actions. To retry after a fix: delete the tag on GitHub and locally, raise the version, and run this task again." "$Tag is on GitHub; the release may not be published."
}
$rel = Get-GitHub "repos/$Slug/releases/tags/$Tag"
if (-not $rel) { Stop-Run "the run passed but no release $Tag is found: see https://github.com/$Slug/releases" "$Tag is on GitHub." }
Write-Ok "released: $($rel.html_url)"
@($rel.assets) | ForEach-Object { Write-Info ("{0}  {1:N0} bytes" -f $_.name, $_.size) }
Write-Host ''
Write-Host "Done. In the tinkerglass web app, turn on Developer in Settings to see $($Manifest.name) in the catalog" -ForegroundColor Green
Write-Host 'until a maintainer attests it (tg mod attest), which makes it trusted for everyone.' -ForegroundColor Green
exit 0
