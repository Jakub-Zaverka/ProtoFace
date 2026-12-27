#!/usr/bin/env python3
"""SCP release staging and a persistent systemd rollback guard for Pi OS."""
import argparse
import contextlib
import fcntl
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import signal
import stat
import subprocess
import sys
import tarfile
import time
import urllib.request
import uuid

ID = re.compile(r'[A-Za-z0-9][A-Za-z0-9_-]{0,79}\Z')
BUSY = {'queued', 'activating', 'pending', 'rolling_back', 'rollback_failed'}
FILES = ('etc/systemd/system/protoface.service', 'etc/default/protoface',
         'etc/protoface/settings.toml', 'var/lib/protoface/pfs', 'var/lib/protoface/speak')
PACKAGES = ('build-essential', 'cmake', 'ninja-build', 'pkg-config', 'git', 'ca-certificates',
            'libgpiod-dev', 'libmicrohttpd-dev', 'python3', 'python3-gi', 'gir1.2-nm-1.0', 'iproute2',
            'network-manager', 'wpasupplicant', 'dnsmasq-base', 'nftables', 'hostname', 'avahi-daemon', 'tzdata')


def identifier(value):
    if not ID.fullmatch(value):
        raise ValueError('Invalid release identifier')
    return value


def atomic_bytes(path, data, mode=0o600):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    temporary = path.with_name('.' + path.name + '-' + uuid.uuid4().hex)
    try:
        with temporary.open('xb') as stream:
            os.fchmod(stream.fileno(), mode)
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
        fd = os.open(path.parent, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(fd)
        finally:
            os.close(fd)
    finally:
        temporary.unlink(missing_ok=True)


def save(path, value):
    atomic_bytes(path, (json.dumps(value, indent=2) + '\n').encode())


def load(path):
    return json.loads(path.read_text()) if path.exists() else {}


def extract(archive, destination):
    """Never extract links, devices, duplicate names or paths outside source/."""
    destination.mkdir(parents=True, exist_ok=True, mode=0o700)
    names = set()
    total = 0
    with tarfile.open(archive, 'r:gz') as bundle:
        for member in bundle:
            path = PurePosixPath(member.name)
            if (path.is_absolute() or '..' in path.parts or not path.parts or
                    path.parts[0] not in {'src_c', 'src_linux', 'protocol'} or
                    '\\' in member.name or member.name in names or
                    not (member.isfile() or member.isdir())):
                raise ValueError('Unsafe source archive entry: ' + member.name)
            names.add(member.name)
            total += member.size
            if len(names) > 10000 or total > 64 * 1024 * 1024:
                raise ValueError('Source archive exceeds deployment limits')
            target = destination.joinpath(*path.parts)
            if member.isdir():
                target.mkdir(parents=True, exist_ok=True, mode=0o700)
            else:
                target.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
                with bundle.extractfile(member) as src, target.open('xb') as dst:
                    shutil.copyfileobj(src, dst)
                target.chmod(0o644)


class System:
    def run(self, args, timeout=None, check=True, env=None):
        # A timed-out systemctl/build command must not kill the rollback guard.
        process = subprocess.Popen([str(arg) for arg in args], start_new_session=True, env=env)
        try:
            result = process.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()
            raise RuntimeError('Command timed out: ' + str(args[0]))
        if check and result:
            raise RuntimeError('Command failed: ' + str(args[0]) + ' (' + str(result) + ')')
        return result

    def service(self, action, check=True):
        if action == 'status':
            return self.run(['systemctl', 'is-active', '--quiet', 'protoface.service'], timeout=10, check=check)
        if action == 'start':
            self.run(['systemctl', 'reset-failed', 'protoface.service'], timeout=10, check=False)
        return self.run(['systemctl', action, 'protoface.service'], timeout=30, check=check)

    def reload(self):
        self.run(['systemctl', 'daemon-reload'], timeout=15)

    def dependencies(self):
        environment = dict(os.environ, DEBIAN_FRONTEND='noninteractive')
        self.run(['apt-get', 'update'], timeout=180, env=environment)
        self.run(['apt-get', 'install', '-y', '--no-install-recommends', *PACKAGES], timeout=900, env=environment)

    def health(self, payload, port, panel):
        expected = (payload / 'bin/protoface').resolve()
        found = False
        for exe in Path('/proc').glob('[0-9]*/exe'):
            try:
                if exe.resolve() == expected:
                    found = True
                    break
            except OSError:
                pass
        if not found or self.service('status', check=False):
            raise RuntimeError('The selected release is not running')
        opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        with opener.open('http://127.0.0.1:' + str(port) + '/api/mirror', timeout=3) as reply:
            status = json.loads(reply.read(65536))
        if status.get('platform') != 'linux':
            raise RuntimeError('Unexpected HTTP application')
        if panel and (not status.get('panel_ready') or status.get('panel_backend') != 'rpi-rgb-led-matrix'):
            raise RuntimeError('HUB75 is not ready; confirmation rejected')


class Deployment:
    def __init__(self, root='/opt/protoface', system_root=Path('/'), system=None,
                 clock=time.time, boot=None):
        if not re.fullmatch(r'/opt/[A-Za-z0-9][A-Za-z0-9_-]*', root):
            raise ValueError('Deployment root must be one named directory under /opt')
        self.system_root = Path(system_root).resolve()
        self.root_name = root
        self.root = self.system_root / root.lstrip('/')
        if self.root.is_symlink() or self.root.resolve().parent != (self.system_root / 'opt').resolve():
            raise ValueError('Deployment root cannot be a symlink')
        self.system = system or System()
        self.clock = clock
        self.boot = boot or (lambda: Path('/proc/sys/kernel/random/boot_id').read_text().strip())
        self.root.mkdir(parents=True, exist_ok=True, mode=0o700)
        for name in ('releases', 'jobs', 'logs', 'backups', 'cache'):
            path = self.root / name
            if path.is_symlink():
                raise ValueError('Managed directory cannot be a symlink')
            path.mkdir(exist_ok=True, mode=0o700)
        self.transaction = self.root / 'transaction.json'

    def file(self, name):
        path = self.system_root / name
        if path.is_symlink():
            raise ValueError('Refusing to overwrite a symlink: ' + name)
        return path

    @contextlib.contextmanager
    def lock(self, name='transaction', blocking=True):
        with (self.root / (name + '.lock')).open('a') as stream:
            fcntl.flock(stream, fcntl.LOCK_EX | (0 if blocking else fcntl.LOCK_NB))
            yield

    def release(self, release):
        path = self.root / 'releases' / identifier(release)
        if path.is_symlink():
            raise ValueError('Release directory cannot be a symlink')
        return path

    def current(self):
        path = self.root / 'current'
        if not path.is_symlink():
            if path.exists():
                raise ValueError('current must be a managed symlink')
            return None
        target = path.resolve(strict=True)
        if target.parent.parent != self.root / 'releases' or target.name != 'payload':
            raise ValueError('current points outside the managed releases')
        return target.parent.name

    def switch(self, release):
        target = self.release(release) / 'payload'
        if not (target / 'bin/protoface').is_file():
            raise ValueError('Missing release binary')
        temporary = self.root / ('.current-' + uuid.uuid4().hex)
        temporary.symlink_to(Path('releases') / release / 'payload')
        os.replace(temporary, self.root / 'current')
        fd = os.open(self.root, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(fd)
        finally:
            os.close(fd)

    def ensure_idle(self):
        if load(self.transaction).get('status') in BUSY:
            raise RuntimeError('An unconfirmed deployment already exists; confirm or roll it back first')

    def prepare(self, release, archive, checksum, jobs=1, install_dependencies=False):
        release = identifier(release)
        job = self.root / 'jobs' / (release + '.json')
        try:
            with self.lock('build', blocking=False):
                with self.lock():
                    self.ensure_idle()
                    self.current()
                if self.release(release).exists():
                    raise RuntimeError('Release identifier already exists')
                if not re.fullmatch('[a-f0-9]{64}', checksum):
                    raise ValueError('Invalid SHA256')
                digest = hashlib.sha256()
                with Path(archive).open('rb') as stream:
                    for chunk in iter(lambda: stream.read(1024 * 1024), b''):
                        digest.update(chunk)
                if digest.hexdigest() != checksum:
                    raise ValueError('Uploaded archive checksum mismatch')
                save(job, {'release': release, 'status': 'building', 'pid': os.getpid()})
                if install_dependencies:
                    self.system.dependencies()
                if not self.file('etc/protoface/settings.toml').is_file():
                    raise RuntimeError('Install/configure ProtoFace once before using the updater')
                if self.system.service('status', check=False):
                    raise RuntimeError('Existing ProtoFace must be running before staging an update')
                source = self.release(release) / 'source'
                extract(archive, source)
                build = self.release(release) / 'build'
                self.system.run(['cmake', '-S', source / 'src_linux', '-B', build, '-G', 'Ninja',
                                 '-DCMAKE_BUILD_TYPE=Release', '-DPROTO_MATRIX=ON',
                                 '-DFETCHCONTENT_BASE_DIR=' + str(self.root / 'cache/deps')], timeout=1200)
                self.system.run(['cmake', '--build', build, '-j' + str(jobs)], timeout=3600)
                self.system.run(['ctest', '--test-dir', build, '--output-on-failure'], timeout=180)
                payload = self.release(release) / 'payload'
                self.system.run(['cmake', '--install', build, '--prefix', payload], timeout=120)
                self.system.run([payload / 'bin/protoface', '--help'], timeout=15)
                self.install_guard(source / 'src_linux/packaging/deploy.py')
                save(job, {'release': release, 'status': 'ready', 'sha256': checksum})
        except Exception as error:
            save(job, {'release': release, 'status': 'failed', 'error': str(error)})
            raise

    def install_guard(self, source):
        with self.lock():
            self.ensure_idle()
        self.system.run(['systemctl', 'stop', 'protoface-deploy-guard.service'], timeout=15, check=False)
        (self.root / 'heartbeat.json').unlink(missing_ok=True)
        atomic_bytes(self.root / 'control.py', source.read_bytes(), 0o700)
        script = '''[Unit]
Description=ProtoFace deployment rollback guard
After=local-fs.target
Before=protoface.service
StartLimitIntervalSec=0

[Service]
Type=exec
ExecStartPre=/usr/bin/python3 @ROOT@/control.py --root @ROOT@ recover
ExecStart=/usr/bin/python3 @ROOT@/control.py --root @ROOT@ guard
Restart=always
RestartSec=1
TimeoutStopSec=10
UMask=0077

[Install]
WantedBy=multi-user.target
'''.replace('@ROOT@', self.root_name)
        atomic_bytes(self.file('etc/systemd/system/protoface-deploy-guard.service'), script.encode(), 0o644)
        self.system.reload()
        self.system.run(['systemctl', 'enable', 'protoface-deploy-guard.service'], timeout=15)
        self.system.run(['systemctl', 'start', 'protoface-deploy-guard.service'], timeout=15)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            heartbeat = load(self.root / 'heartbeat.json')
            if heartbeat.get('boot') == self.boot() and abs(self.clock() - heartbeat.get('time', 0)) <= 5:
                return
            time.sleep(0.1)
        raise RuntimeError('Rollback guard started without a heartbeat')

    def baseline(self):
        current = self.current()
        if current:
            return current
        release = 'baseline-' + uuid.uuid4().hex[:12]
        payload = self.release(release) / 'payload'
        for source, target in (('usr/bin/protoface', 'bin/protoface'),
                               ('usr/share/protoface', 'share/protoface'),
                               ('usr/libexec/protoface-network', 'libexec/protoface-network')):
            src = self.file(source)
            dst = payload / target
            dst.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
            if src.is_dir():
                shutil.copytree(src, dst, symlinks=False)
            else:
                shutil.copy2(src, dst)
        self.switch(release)
        return release

    def snapshot(self, release):
        backup = self.root / 'backups' / release
        backup.mkdir(mode=0o700)
        records = []
        for index, name in enumerate(FILES):
            target = self.file(name)
            record = {'path': name, 'exists': target.exists(), 'backup': str(index)}
            if target.exists():
                record['mode'] = stat.S_IMODE(target.stat().st_mode)
                atomic_bytes(backup / str(index), target.read_bytes())
            records.append(record)
        save(backup / 'manifest.json', records)

    def restore(self, release):
        backup = self.root / 'backups' / identifier(release)
        for record in load(backup / 'manifest.json'):
            if record['path'] not in FILES:
                raise ValueError('Invalid backup manifest')
            target = self.file(record['path'])
            if record['exists']:
                atomic_bytes(target, (backup / record['backup']).read_bytes(), record['mode'])
            else:
                target.unlink(missing_ok=True)

    def launch(self, release, seconds=120, port=80, panel=True):
        if not 60 <= seconds <= 900 or not 1 <= port <= 65535:
            raise ValueError('Invalid rollback interval or HTTP port')
        with self.lock('build', blocking=False), self.lock():
            self.ensure_idle()
            job = load(self.root / 'jobs' / (identifier(release) + '.json'))
            if job.get('status') != 'ready':
                raise RuntimeError('Release has not passed staging')
            heartbeat = load(self.root / 'heartbeat.json')
            if heartbeat.get('boot') != self.boot() or abs(self.clock() - heartbeat.get('time', 0)) > 5:
                raise RuntimeError('Rollback guard is not responding; deployment not queued')
            save(self.transaction, {'release': release, 'status': 'queued', 'boot': self.boot(),
                                    'seconds': seconds, 'port': port, 'panel': panel})

    def managed_service(self):
        return '''[Unit]
Description=ProtoFace panels, sensors and web
Wants=NetworkManager.service protoface-deploy-guard.service
After=network.target NetworkManager.service protoface-deploy-guard.service
StartLimitIntervalSec=60
StartLimitBurst=5

[Service]
Type=exec
EnvironmentFile=-/etc/default/protoface
ExecStart=@ROOT@/current/bin/protoface --assets @ROOT@/current/share/protoface --network-helper @ROOT@/current/libexec/protoface-network --config /etc/protoface/settings.toml --state /var/lib/protoface $PROTOFACE_ARGS
Restart=on-failure
RestartSec=3
TimeoutStopSec=15
RuntimeDirectory=protoface
RuntimeDirectoryMode=0700
StateDirectory=protoface
StateDirectoryMode=0700
UMask=0077

[Install]
WantedBy=multi-user.target
'''.replace('@ROOT@', self.root_name).encode()

    def activate(self, transaction):
        release = transaction['release']
        transaction['previous'] = self.baseline()
        self.snapshot(release)
        transaction.update(status='activating', deadline=self.clock() + transaction['seconds'],
                           monotonic_deadline=time.monotonic() + transaction['seconds'])
        save(self.transaction, transaction)  # Armed before stopping anything.
        try:
            self.system.service('stop')
            self.switch(release)
            atomic_bytes(self.file('etc/systemd/system/protoface.service'), self.managed_service(), 0o644)
            self.system.reload()
            self.system.service('start')
            transaction['status'] = 'pending'
            save(self.transaction, transaction)
        except Exception as error:
            self.rollback(transaction, 'activation failed: ' + str(error))

    def rollback(self, transaction, reason, service=True):
        transaction.update(status='rolling_back', reason=reason)
        save(self.transaction, transaction)
        try:
            if service:
                stopped = self.system.service('stop', check=False)
                if stopped and not self.system.service('status', check=False):
                    raise RuntimeError('Cannot stop the current application; rollback will retry')
            self.switch(transaction['previous'])
            self.restore(transaction['release'])
            self.system.reload()
            if service:
                self.system.service('start')
            transaction['status'] = 'rolled_back'
        except Exception as error:
            transaction.update(status='rollback_failed', error=str(error))
        save(self.transaction, transaction)

    def expired(self, transaction):
        return (transaction.get('boot') != self.boot() or self.clock() >= transaction.get('deadline', 0)
                or time.monotonic() >= transaction.get('monotonic_deadline', 0))

    def tick(self):
        with self.lock():
            transaction = load(self.transaction)
            status = transaction.get('status')
            if status == 'queued':
                if transaction['boot'] != self.boot():
                    transaction.update(status='cancelled', reason='reboot before activation')
                    save(self.transaction, transaction)
                else:
                    try:
                        self.activate(transaction)
                    except Exception as error:
                        transaction.update(status='failed', error=str(error))
                        save(self.transaction, transaction)
            elif status in {'activating', 'rolling_back', 'rollback_failed'}:
                self.rollback(transaction, 'interrupted deployment or rollback retry')
            elif status == 'pending' and self.expired(transaction):
                self.rollback(transaction, 'confirmation deadline expired')
            save(self.root / 'heartbeat.json', {'time': self.clock(), 'boot': self.boot()})

    def recover(self):
        with self.lock():
            transaction = load(self.transaction)
            if transaction.get('status') in BUSY and transaction.get('boot') != self.boot():
                if transaction.get('previous'):
                    # During boot systemd has not started ProtoFace yet. Avoid
                    # recursively starting the dependent guard from start_pre.
                    self.rollback(transaction, 'reboot before confirmation', service=False)
                else:
                    transaction['status'] = 'cancelled'
                    save(self.transaction, transaction)

    def confirm(self, release):
        with self.lock():
            transaction = load(self.transaction)
            if transaction.get('release') != identifier(release) or transaction.get('status') != 'pending':
                raise RuntimeError('This release is not waiting for confirmation')
            if self.current() != release or self.expired(transaction):
                self.rollback(transaction, 'late confirmation')
                raise RuntimeError('Confirmation deadline already expired')
            self.system.health(self.release(release) / 'payload', transaction['port'], transaction['panel'])
            if self.expired(transaction):
                self.rollback(transaction, 'late health check')
                raise RuntimeError('Confirmation deadline expired during health check')
            transaction.update(status='confirmed', confirmed_at=self.clock())
            save(self.transaction, transaction)

    def manual_rollback(self, release):
        with self.lock():
            transaction = load(self.transaction)
            if transaction.get('release') == identifier(release) and transaction.get('status') == 'queued':
                transaction.update(status='cancelled', reason='operator cancelled queued deployment')
                save(self.transaction, transaction)
                return
            if transaction.get('release') != identifier(release) or transaction.get('status') not in BUSY | {'confirmed'} or not transaction.get('previous'):
                raise RuntimeError('No rollback record for this release')
            self.rollback(transaction, 'operator requested rollback')
            if load(self.transaction)['status'] != 'rolled_back':
                raise RuntimeError('Rollback failed; guard will retry')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', default='/opt/protoface')
    commands = parser.add_subparsers(dest='action', required=True)
    for action in ('start', 'prepare'):
        command = commands.add_parser(action)
        command.add_argument('--release', required=True)
        command.add_argument('--archive', required=True)
        command.add_argument('--sha256', required=True)
        command.add_argument('--jobs', type=int, default=1, choices=range(1, 5))
        command.add_argument('--install-dependencies', action='store_true')
    for action in ('follow', 'launch', 'confirm', 'rollback', 'status'):
        command = commands.add_parser(action)
        command.add_argument('--release', required=True)
        if action == 'launch':
            command.add_argument('--seconds', type=int, default=120)
            command.add_argument('--port', type=int, default=80)
            command.add_argument('--skip-panel-check', action='store_true')
    commands.add_parser('guard')
    commands.add_parser('recover')
    args = parser.parse_args()
    if os.geteuid() != 0:
        raise RuntimeError('Deployment requires root (use root SSH or non-interactive doas/sudo)')
    if not Path('/etc/debian_version').is_file() or not Path('/run/systemd/system').is_dir():
        raise RuntimeError('This deployment requires Raspberry Pi OS / Debian with systemd')
    deployment = Deployment(args.root)
    if hasattr(args, 'release'):
        identifier(args.release)
    job = deployment.root / 'jobs' / (getattr(args, 'release', '') + '.json')
    if args.action == 'start':
        with deployment.lock():
            deployment.ensure_idle()
            if job.exists():
                raise RuntimeError('Job identifier already exists')
            if not (deployment.root / 'control.py').exists():
                atomic_bytes(deployment.root / 'control.py', Path(__file__).read_bytes(), 0o700)
            save(job, {'release': args.release, 'status': 'starting'})
        command = [sys.executable, str(Path(__file__).resolve()), '--root', args.root, 'prepare',
                   '--release', args.release, '--archive', args.archive, '--sha256', args.sha256,
                   '--jobs', str(args.jobs)]
        if args.install_dependencies:
            command.append('--install-dependencies')
        with deployment.lock():
            try:
                # The build cgroup survives logout and SSH session cleanup.
                logfile = deployment.root / 'logs' / (args.release + '.log')
                atomic_bytes(logfile, b'')
                deployment.system.run(['systemd-run', '--quiet', '--collect',
                    '--unit=protoface-build-' + args.release,
                    '--property=Type=exec', '--property=Nice=10', '--property=UMask=0077',
                    '--property=StandardOutput=append:' + str(logfile),
                    '--property=StandardError=inherit', '--', *command], timeout=15)
            except Exception as error:
                save(job, {'release': args.release, 'status': 'failed', 'error': str(error)})
                raise
        print(json.dumps({'release': args.release, 'status': 'starting'}), flush=True)
    elif args.action == 'prepare':
        deployment.prepare(args.release, args.archive, args.sha256, args.jobs, args.install_dependencies)
    elif args.action == 'follow':
        offset = 0
        logfile = deployment.root / 'logs' / (args.release + '.log')
        while True:
            if logfile.exists():
                with logfile.open('rb') as log:
                    log.seek(offset)
                    data = log.read()
                    offset += len(data)
                    if data:
                        sys.stdout.buffer.write(data)
                        sys.stdout.flush()
            status = load(job)
            if status.get('pid') and status.get('status') in {'starting', 'building'}:
                try:
                    os.kill(status['pid'], 0)
                except ProcessLookupError:
                    # The child may have published ready between our read and
                    # its exit. Never overwrite that terminal result.
                    status = load(job)
                    if status.get('status') in {'starting', 'building'}:
                        status.update(status='failed', error='Background build exited before completion')
                        save(job, status)
            if status.get('status') in {'ready', 'failed'}:
                print(json.dumps(status), flush=True)
                return 0 if status['status'] == 'ready' else 1
            time.sleep(1)
    elif args.action == 'launch':
        deployment.launch(args.release, args.seconds, args.port, not args.skip_panel_check)
        print(json.dumps({'release': args.release, 'status': 'queued'}), flush=True)
    elif args.action == 'confirm':
        deployment.confirm(args.release)
        print(json.dumps(load(deployment.transaction)), flush=True)
    elif args.action == 'rollback':
        deployment.manual_rollback(args.release)
        print(json.dumps(load(deployment.transaction)), flush=True)
    elif args.action == 'status':
        result = {'job': load(job), 'current': deployment.current(), 'transaction': load(deployment.transaction)}
        print(json.dumps(result, indent=2), flush=True)
    elif args.action == 'recover':
        deployment.recover()
    elif args.action == 'guard':
        while True:
            try:
                deployment.tick()
            except Exception as error:
                print('Guard error: ' + str(error), file=sys.stderr, flush=True)
            time.sleep(1)
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except Exception as error:
        print('Deployment: ' + str(error), file=sys.stderr, flush=True)
        sys.exit(1)
