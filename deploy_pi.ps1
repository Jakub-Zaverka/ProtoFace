<#
.SYNOPSIS
Upload the current Linux sources with SCP, build on Pi, and arm a rollback guard.
.EXAMPLE
.\deploy_pi.ps1 -Target 192.168.1.50
.EXAMPLE
.\deploy_pi.ps1 -Target protogen.local -User alan -Elevation Sudo -IdentityFile "$env:USERPROFILE\.ssh\id_ed25519"
.EXAMPLE
.\deploy_pi.ps1 -Target 192.168.1.50 -Action Confirm -Release 20261227-120000-01234567
.EXAMPLE
.\deploy_pi.ps1 -PackageOnly -ArchivePath .\protoface-update.tar.gz
#>
[CmdletBinding()]
param(
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_.-]*$')][string]$Target,
    [ValidatePattern('^[A-Za-z_][A-Za-z0-9_-]*$')][string]$User = 'pi',
    [ValidateRange(1,65535)][int]$Port = 22,
    [string]$IdentityFile,
    [ValidateSet('None','Doas','Sudo')][string]$Elevation = 'Sudo',
    [ValidateSet('Deploy','Activate','Confirm','Rollback','Status')][string]$Action = 'Deploy',
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_-]{0,79}$')][string]$Release,
    [ValidatePattern('^/opt/[A-Za-z0-9][A-Za-z0-9_-]*$')][string]$RemoteRoot = '/opt/protoface',
    [ValidateRange(60,900)][int]$RollbackSeconds = 120,
    [ValidateRange(1,65535)][int]$HttpPort = 80,
    [ValidateRange(1,4)][int]$Jobs = 1,
    [switch]$InstallDependencies,
    [switch]$SkipPanelCheck,
    [switch]$BuildOnly,
    [switch]$PackageOnly,
    [string]$ArchivePath
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($User -eq 'root' -and -not $PSBoundParameters.ContainsKey('Elevation')) { $Elevation = 'None' }

if (-not $PackageOnly -and -not $Target) { throw 'Specify -Target with the Pi address or SSH alias.' }
if ($Action -ne 'Deploy' -and -not $Release) { throw '-Release is required for Activate/Confirm/Rollback/Status.' }
if ($PackageOnly -and $Action -ne 'Deploy') { throw '-PackageOnly is only supported with Deploy.' }
if ($User -ne 'root' -and $Elevation -eq 'None' -and -not $PackageOnly) {
    throw 'The target needs root privileges: use -User root or -Elevation Doas/Sudo with non-interactive permissions.'
}
if ($IdentityFile) {
    $IdentityFile = (Resolve-Path -LiteralPath $IdentityFile).Path
}
$repo = $PSScriptRoot
$sshArguments = @('-p', "$Port", '-o', 'ConnectTimeout=10', '-o', 'ServerAliveInterval=15', '-o', 'ServerAliveCountMax=3')
$scpArguments = @('-P', "$Port", '-o', 'ConnectTimeout=10')
if ($IdentityFile) { $sshArguments += @('-i', $IdentityFile); $scpArguments += @('-i', $IdentityFile) }
$destination = "$User@$Target"
$elevate = switch ($Elevation) { 'Doas' { 'doas -n ' } 'Sudo' { 'sudo -n ' } default { '' } }

function Quote-Remote([string]$Value) {
    # POSIX shell quoting, including literal single quotes.
    return "'" + $Value.Replace("'", "'" + '"' + "'" + '"' + "'") + "'"
}
function Invoke-Pi([string]$Command, [switch]$MayDisconnect) {
    & ssh @sshArguments $destination $Command
    $code = $LASTEXITCODE
    if ($MayDisconnect -and $code -eq 255) {
        Write-Warning 'SSH disconnected during activation. The independent guard keeps running; check Status or wait for rollback.'
        return
    }
    if ($code -ne 0) { throw "SSH command failed (exit $code)." }
}
function Invoke-Control([string[]]$ControlArguments, [switch]$MayDisconnect) {
    $parts = @('python3', "$RemoteRoot/control.py", '--root', $RemoteRoot) + $ControlArguments
    $command = $elevate + (($parts | ForEach-Object { Quote-Remote $_ }) -join ' ')
    Invoke-Pi -Command $command -MayDisconnect:$MayDisconnect
}
function Show-NextCommands([string]$Id) {
    $connection = "-Target $Target -User $User -Port $Port"
    if ($Elevation -ne 'None') { $connection += " -Elevation $Elevation" }
    if ($IdentityFile) { $connection += ' -IdentityFile "' + $IdentityFile + '"' }
    if ($RemoteRoot -ne '/opt/protoface') { $connection += " -RemoteRoot $RemoteRoot" }
    Write-Host "Release: $Id"
    Write-Host "Status:   .\deploy_pi.ps1 $connection -Action Status -Release $Id"
    Write-Host "Confirm:  .\deploy_pi.ps1 $connection -Action Confirm -Release $Id" -ForegroundColor Yellow
    Write-Host "Rollback: .\deploy_pi.ps1 $connection -Action Rollback -Release $Id"
}

if (-not $PackageOnly) {
    foreach ($tool in @('ssh','scp')) {
        if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "Missing $tool (Windows OpenSSH client)." }
    }
}
if ($Action -ne 'Deploy') {
    if ($Action -eq 'Activate') {
        $arguments = @('launch', '--release', $Release, '--seconds', "$RollbackSeconds", '--port', "$HttpPort")
        if ($SkipPanelCheck) { $arguments += '--skip-panel-check' }
        Invoke-Control -ControlArguments $arguments -MayDisconnect
        Write-Host "Queued. Confirm through SSH within $RollbackSeconds seconds after activation."
        Show-NextCommands $Release
    } else {
        Invoke-Control -ControlArguments @($Action.ToLowerInvariant(), '--release', $Release)
    }
    return
}

if (-not (Get-Command tar -ErrorAction SilentlyContinue)) { throw 'Missing tar (included with modern Windows).' }
if (-not $Release) { $Release = [DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss') + '-' + [Guid]::NewGuid().ToString('N').Substring(0,8) }
Write-Host "Release: $Release"
$tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$temporary = Join-Path $tempRoot ('protoface-deploy-' + [Guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($temporary)
try {
    $files = New-Object 'System.Collections.Generic.List[string]'
    # Explicit public source/data trees only. Never copy .pio, build caches,
    # settings.toml, NVS exports, SSH files or the whole working directory.
    $trees = @('src_linux/src','src_linux/include','src_linux/compat','src_linux/test','src_linux/packaging',
               'src_c/src','src_c/include','src_c/test','src_c/data/faces','src_c/data/transitions','src_c/data/static')
    foreach ($tree in $trees) {
        $directory = Join-Path $repo $tree
        foreach ($file in Get-ChildItem -LiteralPath $directory -File -Recurse) {
            $relative = $file.FullName.Substring($repo.Length + 1).Replace('\','/')
            if ($relative -match '(^|/)(\.git|\.pio|__pycache__|bin|build[^/]*)(/|$)' -or
                $relative -match '\.(pyc|exe|o|a|so)$' -or
                $file.Name -in @('settings.toml','runtime.pfs','pfs','speak')) { continue }
            if (($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) { throw "Refusing to archive a link: $relative" }
            $files.Add($relative)
        }
    }
    foreach ($relative in @('src_linux/CMakeLists.txt','src_linux/install.sh','src_linux/settings.example.toml','src_linux/README.md',
                            'src_linux/wiring.md','src_linux/deploy.md','protocol/README.md','protocol/mirror-v1-vector.txt','protocol/mirror-v2-vector.txt')) {
        if (-not (Test-Path -LiteralPath (Join-Path $repo $relative) -PathType Leaf)) { throw "Missing source: $relative" }
        $files.Add($relative)
    }
    $list = Join-Path $temporary 'files.txt'
    [IO.File]::WriteAllText($list, (($files | Sort-Object -Unique) -join "`n") + "`n", (New-Object Text.UTF8Encoding($false)))
    $archive = Join-Path $temporary 'sources.tar.gz'
    & tar -czf $archive -C $repo -T $list
    if ($LASTEXITCODE -ne 0) { throw 'Creating the source archive failed.' }
    $checksum = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Host "Source package: $($files.Count) files; SHA256 $checksum"
    if ($PackageOnly) {
        if (-not $ArchivePath) { $ArchivePath = Join-Path $tempRoot ("protoface-update-$Release.tar.gz") }
        $output = [IO.Path]::GetFullPath($ArchivePath)
        if (Test-Path -LiteralPath $output) { throw "Archive already exists: $output" }
        Copy-Item -LiteralPath $archive -Destination $output
        Write-Host "Package created: $output" -ForegroundColor Green
        return
    }
    $inbox = "/tmp/protoface-upload-$Release"
    $check = 'test -f /etc/debian_version && test -d /run/systemd/system && command -v python3 >/dev/null && command -v systemd-run >/dev/null && test "$(' + $elevate + 'id -u)" = 0'
    Invoke-Pi -Command ($check + ' && umask 077 && mkdir ' + (Quote-Remote $inbox))
    & scp @scpArguments $archive (Join-Path $repo 'src_linux/packaging/deploy.py') "${destination}:$inbox/"
    if ($LASTEXITCODE -ne 0) { throw 'SCP upload failed. The running application was not changed.' }
    $arguments = @('python3', "$inbox/deploy.py", '--root', $RemoteRoot, 'start', '--release', $Release,
                   '--archive', "$inbox/sources.tar.gz", '--sha256', $checksum, '--jobs', "$Jobs")
    if ($InstallDependencies) { $arguments += '--install-dependencies' }
    # The build runs detached, independently of this log-following SSH session.
    $follow = @('python3', "$inbox/deploy.py", '--root', $RemoteRoot, 'follow', '--release', $Release)
    try {
        Invoke-Pi -Command ($elevate + (($arguments | ForEach-Object { Quote-Remote $_ }) -join ' '))
        Invoke-Pi -Command ($elevate + (($follow | ForEach-Object { Quote-Remote $_ }) -join ' '))
    }
    catch {
        Write-Warning "Build log: $RemoteRoot/logs/$Release.log; the background build may still be running."
        Show-NextCommands $Release
        throw
    }
    if ($BuildOnly) {
        Write-Host 'Build and tests passed. The running application was not switched.' -ForegroundColor Green
        Show-NextCommands $Release
        Write-Host "Activate later with -Action Activate -Release $Release."
        return
    }
    $activate = @('launch', '--release', $Release, '--seconds', "$RollbackSeconds", '--port', "$HttpPort")
    if ($SkipPanelCheck) { $activate += '--skip-panel-check' }
    Invoke-Control -ControlArguments $activate -MayDisconnect
    Write-Host "Activation queued. Wi-Fi/SSH may reconnect; confirm within $RollbackSeconds seconds after the switch."
    Show-NextCommands $Release
} finally {
    # One shell, LiteralPath, and verified absolute containment for Windows cleanup.
    $resolved = [IO.Path]::GetFullPath($temporary)
    $prefix = $tempRoot.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
    if ($resolved.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase) -and
        [IO.Path]::GetFileName($resolved) -match '^protoface-deploy-[0-9a-f]{32}$' -and
        (Test-Path -LiteralPath $resolved)) {
        $item = Get-Item -LiteralPath $resolved
        if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -eq 0) {
            Remove-Item -LiteralPath $resolved -Recurse -Force
        }
    }
}
