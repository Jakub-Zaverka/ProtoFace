"""Fetch the official Debian slim OCI root filesystem for isolated host checks."""
import hashlib
import json
from pathlib import Path
import sys
import urllib.request

target = Path(sys.argv[1])
base = 'https://registry-1.docker.io/v2/library/debian/'
with urllib.request.urlopen('https://auth.docker.io/token?service=registry.docker.io&scope=repository:library/debian:pull') as reply:
    token = json.loads(reply.read().decode())['token']


def manifest(reference):
    request = urllib.request.Request(base + 'manifests/' + reference, headers={
        'Authorization': 'Bearer ' + token,
        'Accept': ', '.join(('application/vnd.oci.image.index.v1+json',
                            'application/vnd.docker.distribution.manifest.list.v2+json',
                            'application/vnd.oci.image.manifest.v1+json',
                            'application/vnd.docker.distribution.manifest.v2+json'))})
    with urllib.request.urlopen(request) as reply:
        return json.loads(reply.read().decode())


index = manifest('trixie-slim')
if 'manifests' in index:
    image = next(entry for entry in index['manifests']
                 if entry.get('platform', {}).get('os') == 'linux'
                 and entry.get('platform', {}).get('architecture') == 'amd64')
    index = manifest(image['digest'])
# Debian slim is a single rootfs layer. Do not silently misapply OCI whiteouts.
if len(index['layers']) != 1:
    raise RuntimeError('Expected a single-layer official Debian rootfs')
digest = index['layers'][0]['digest']
request = urllib.request.Request(base + 'blobs/' + digest, headers={'Authorization': 'Bearer ' + token})
checksum = hashlib.sha256()
with urllib.request.urlopen(request) as reply, target.open('wb') as output:
    while True:
        chunk = reply.read(1024 * 1024)
        if not chunk:
            break
        checksum.update(chunk)
        output.write(chunk)
if 'sha256:' + checksum.hexdigest() != digest:
    raise RuntimeError('Rootfs digest mismatch')
print('Official Debian trixie-slim amd64 rootfs verified: ' + digest)
