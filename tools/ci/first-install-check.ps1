# What someone with a new Windows PC does first: unpack the downloaded archive,
# make a project and build it, with nothing else installed but git, which
# Deki's Setup screen asks for before anything opens.
#
# The editor runs with a PATH holding only Windows' own folders and git's, and
# a new, empty user profile, so nothing else a developer machine or a CI runner
# has (CMake, Python, MSYS2, an earlier install's toolchains or settings) can stand
# in for what the archive should carry. The check first proves those tools are
# out of reach, so a runner image that puts them somewhere new cannot make it
# pass by accident.
#
# Used by tools/package-windows.ps1 (its project check), the release workflow
# and CI.
#
# Usage: tools\ci\first-install-check.ps1 -Archive <DekiEditor-*.zip> [-Master] [-Firmware] [-Demo] [-KeepRoot]
#   -Master    each package of the new project at its master branch rather
#              than the registry's release, as CI tests an editor with
#   -Firmware  also build the project as a desktop program (native_simulator)
#   -Demo      also download the Deki Demo as GitHub's "Download ZIP" gives it
#              and build it, in a folder with a space in its name. The demo
#              uses nearly every official package, so a file the archive
#              should carry and does not fails here, not on a user's PC
#   -DemoUrl   where the demo's ZIP is (default: its master branch)
#   -Root      the folder to unpack, keep the user profile and make the project
#              in (default: a new one in the temp folder)
#   -KeepRoot  leave the unpacked archive and project for a look afterwards

[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$Archive,
    [switch]$Master,
    # With -Master: each package at this branch instead, where it has one.
    [string]$PackagesBranch = 'master',
    [switch]$Firmware,
    [switch]$Demo,
    [string]$DemoUrl = 'https://github.com/dekiengine/deki-demo/archive/refs/heads/master.zip',
    [string]$Root = "",
    [switch]$KeepRoot
)

$ErrorActionPreference = 'Stop'

$Archive = (Resolve-Path $Archive).Path
$root = if ($Root) { $Root } else { Join-Path ([System.IO.Path]::GetTempPath()) "deki-first-install-$PID" }
if (Test-Path $root) { throw "$root already exists; give a new folder." }
$userProfile = Join-Path $root 'user'
# Under a folder called tests, as people keep projects (D:\deki\tests\<name>):
# a build that matched tests/ on the whole path once left out every package.
$projects = Join-Path $root 'tests'
New-Item -ItemType Directory -Force -Path $userProfile, $projects | Out-Null

# Windows' own tar.exe, as a user's Explorer "Extract all" needs nothing else.
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
& $tar -x -f $Archive -C $root
if ($LASTEXITCODE -ne 0) { throw "$tar could not unpack $Archive" }
$editor = Get-ChildItem $root -Filter DekiEditor.exe -Recurse -Depth 1 | Select-Object -First 1
if (-not $editor) { throw "No DekiEditor.exe in $Archive" }

$git = Get-Command git -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $git) { throw 'No git: Deki needs it, as its Setup screen says. Install it first.' }
# git.exe's own folder only: Git for Windows' usr\bin would also bring a shell and Perl.
$gitDir = Split-Path -Parent $git.Source

$saved = @{ PATH = $env:PATH; USERPROFILE = $env:USERPROFILE; HOME = $env:HOME; MSYSTEM = $env:MSYSTEM }
$failure = $null
try {
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\Wbem;" +
                "$env:SystemRoot\System32\WindowsPowerShell\v1.0;$gitDir"
    $env:USERPROFILE = $userProfile
    $env:HOME = $userProfile
    Remove-Item Env:MSYSTEM, Env:DEKI_GXX16 -ErrorAction SilentlyContinue

    $reachable = @('cmake', 'ninja', 'python', 'python3', 'g++', 'gcc') |
        Where-Object { Get-Command $_ -CommandType Application -ErrorAction SilentlyContinue }
    if ($reachable) { throw "Not a clean machine: $($reachable -join ', ') still on PATH." }

    # The editor is a GUI-subsystem program, which the call operator does not wait for.
    function Invoke-Editor([string[]]$EditorArgs) {
        $line = ($EditorArgs | ForEach-Object { "`"$_`"" }) -join ' '
        $p = Start-Process -FilePath $editor.FullName -ArgumentList $line -NoNewWindow -Wait -PassThru
        if ($p.ExitCode -ne 0) { throw "DekiEditor $($EditorArgs[0]) failed (exit $($p.ExitCode))." }
        Write-Host "    $($EditorArgs[0]): ok"
    }

    # Adding a package rebuilds the project, which fails while a package it
    # needs is still the released one (deki-2d's new code before the deki-input
    # it calls; tools/ci/add-packages.sh). Only a package that did not go in
    # fails here: --build-code below checks that they work together.
    function Add-Package([string]$Name, [string]$Branch) {
        $line = (@('--packages-add', $Name, '--version', "branch:$Branch", $project) | ForEach-Object { "`"$_`"" }) -join ' '
        $out = Join-Path $root "packages-add-$Name.txt"
        Start-Process -FilePath $editor.FullName -ArgumentList $line -NoNewWindow -Wait -RedirectStandardOutput $out | Out-Null
        Get-Content $out | Write-Host
        if (-not (Select-String -Path $out -Pattern "^Installed $([regex]::Escape($Name)) @ branch:" -Quiet)) {
            throw "$Name did not go in at branch:$Branch."
        }
        Write-Host "    --packages-add ${Name}: ok"
    }

    Write-Host "==> First install from $(Split-Path -Leaf $Archive) (only git on PATH; no CMake or Python)"
    $project = Join-Path $projects 'first-project'
    Invoke-Editor @('--new-project', 'first-project', $projects)
    if ($Master) {
        $names = (Get-Content (Join-Path $project 'deki-packages.json') -Raw | ConvertFrom-Json).packages.PSObject.Properties.Name
        foreach ($name in $names) {
            $branch = 'master'
            if ($PackagesBranch -ne 'master') {
                $headers = @{}
                if ($env:GH_TOKEN) { $headers['Authorization'] = "Bearer $env:GH_TOKEN" }
                try {
                    Invoke-RestMethod -Uri "https://api.github.com/repos/dekiengine/$name/branches/$PackagesBranch" -Headers $headers | Out-Null
                    $branch = $PackagesBranch
                } catch {
                    $branch = 'master'
                }
            }
            Add-Package $name $branch
        }
    }
    Invoke-Editor @('--build-code', $project)
    if ($Firmware) {
        Invoke-Editor @('--build-firmware', '--platform', 'native_simulator', $project)
    }
    if ($Demo) {
        Write-Host "==> The Deki Demo, as downloaded from GitHub"
        # A space in the path, as "My Projects" or a user's own name has.
        $demoRoot = Join-Path $root 'My Projects'
        New-Item -ItemType Directory -Force -Path $demoRoot | Out-Null
        $demoZip = Join-Path $root 'deki-demo.zip'
        $ProgressPreference = 'SilentlyContinue'
        Invoke-WebRequest -Uri $DemoUrl -OutFile $demoZip -UseBasicParsing
        & $tar -x -f $demoZip -C $demoRoot
        if ($LASTEXITCODE -ne 0) { throw "$tar could not unpack the demo from $DemoUrl" }
        $demoProject = Get-ChildItem $demoRoot -Directory | Select-Object -First 1
        if (-not $demoProject) { throw "No project folder in the demo's ZIP ($DemoUrl)" }
        Invoke-Editor @('--build-code', $demoProject.FullName)
    }
} catch {
    $failure = $_.Exception.Message
    $log = Join-Path $env:APPDATA 'DekiEditor\Editor.log'
    if (Test-Path $log) {
        Get-Content $log -Tail 80 | Write-Host
        # The plain-words reason last, where a reader of the job's output looks first.
        Get-Content $log | Where-Object { $_ -match 'Build failed: ' } |
            Select-Object -Last 3 | Write-Host
    }
} finally {
    foreach ($name in $saved.Keys) {
        if ($null -eq $saved[$name]) { Remove-Item "Env:$name" -ErrorAction SilentlyContinue }
        else { Set-Item "Env:$name" $saved[$name] }
    }
    if (-not $KeepRoot) { Remove-Item -Recurse -Force $root -ErrorAction SilentlyContinue }
}
if ($failure) { throw $failure }
Write-Host "    a new project built with nothing installed"
