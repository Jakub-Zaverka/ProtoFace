param([string]$PackageName = 'ProtoFace.Mirror-win-x64')
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $publishDirectory = Join-Path (Join-Path $PSScriptRoot 'artifacts') $PackageName
    dotnet publish ProtoFace.Mirror/ProtoFace.Mirror.csproj -c Release -r win-x64 --self-contained true -p:PublishSingleFile=false -o $publishDirectory
    if ($LASTEXITCODE -ne 0) { throw 'Publish failed.' }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'README.md') -Destination $publishDirectory
    Compress-Archive -Path (Join-Path $publishDirectory '*') -DestinationPath (Join-Path (Join-Path $PSScriptRoot 'artifacts') ($PackageName + '.zip')) -Force
} finally { Pop-Location }
