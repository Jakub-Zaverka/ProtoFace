# Exercise the real package builder and command flow with fake SSH/SCP transports.
# No remote machine is contacted. Run with Windows PowerShell 5.1 or newer.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$deploy = Join-Path $repo 'deploy_pi.ps1'
$global:ProtofaceTransportCalls = New-Object 'System.Collections.Generic.List[object]'
$global:ProtofaceDisconnect = $false
function global:ssh {
    $global:ProtofaceTransportCalls.Add(@('ssh') + @($args))
    $global:LASTEXITCODE = 0
    if ($global:ProtofaceDisconnect -and $args[-1] -match "'launch'") { $global:LASTEXITCODE = 255 }
}
function global:scp {
    $global:ProtofaceTransportCalls.Add(@('scp') + @($args))
    foreach ($path in @($args[-3], $args[-2])) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "SCP source missing: $path" }
    }
    $global:LASTEXITCODE = 0
}
function Assert([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}
try {
    & $deploy -Target test-pi -User alan -Elevation Doas -Port 2222 -Release test-build -BuildOnly -InstallDependencies
    $calls = $global:ProtofaceTransportCalls
    Assert ($calls.Count -eq 4) 'Expected preflight, SCP, detached build, log follow.'
    Assert ($calls[0][-1] -match 'doas -n id -u') 'Preflight must check elevated root.'
    Assert ($calls[1][0] -eq 'scp' -and $calls[1][1] -ceq '-P' -and $calls[1][2] -eq '2222') 'SCP port must use uppercase -P.'
    Assert ($calls[1][-1] -eq 'alan@test-pi:/tmp/protoface-upload-test-build/') 'Unexpected SCP destination.'
    Assert ($calls[2][-1] -match "'start'.*'--sha256' '[a-f0-9]{64}'.*'--install-dependencies'") 'Build must pass checksum and dependency flag.'
    Assert ($calls[3][-1] -match "'follow'") 'Must follow the independent background build.'
    Assert (-not ($calls | Where-Object { $_[-1] -match "'launch'|'confirm'" })) 'BuildOnly must not activate or confirm.'

    $calls.Clear()
    $global:ProtofaceDisconnect = $true
    & $deploy -Target test-pi -Release test-deploy -RollbackSeconds 180 -HttpPort 8080 -SkipPanelCheck
    Assert ($calls.Count -eq 5) 'Deploy must queue activation after a successful build.'
    Assert ($calls[-1][-1] -match "'launch'.*'--seconds' '180'.*'--port' '8080'.*'--skip-panel-check'") 'Activation options were lost.'
    Assert (-not ($calls | Where-Object { $_[-1] -match "'confirm'" })) 'Deployment must require a separate confirmation.'

    $calls.Clear()
    $global:ProtofaceDisconnect = $false
    & $deploy -Target test-pi -Action Confirm -Release test-deploy
    Assert ($calls.Count -eq 1 -and $calls[0][-1] -match "'confirm' '--release' 'test-deploy'") 'Confirm must only run the remote control command.'

    $calls.Clear()
    & $deploy -Target test-pi -Action Activate -Release test-build
    Assert ($calls.Count -eq 1 -and $calls[0][-1] -match "'launch'") 'Activate must use an existing build.'

    foreach ($action in @('Status', 'Rollback')) {
        $calls.Clear()
        & $deploy -Target test-pi -Action $action -Release test-deploy
        Assert ($calls.Count -eq 1 -and $calls[0][-1].Contains("'" + $action.ToLowerInvariant() + "'")) "$action must use the control helper."
    }
    Write-Host 'PowerShell deployment: SCP packaging, ports, build-only, disconnect, activation and confirmation passed.' -ForegroundColor Green
} finally {
    Remove-Item Function:\ssh, Function:\scp
    Remove-Variable ProtofaceTransportCalls, ProtofaceDisconnect -Scope Global
}
