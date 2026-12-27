"""Deployment transactions on an isolated filesystem; never change host services."""
import hashlib
import importlib.util
import io
import json
import shutil
from pathlib import Path
import subprocess
import tarfile
import tempfile
import unittest
from unittest.mock import Mock, patch

SOURCE = Path(__file__).resolve().parents[1] / 'packaging/deploy.py'
spec = importlib.util.spec_from_file_location('protoface_deploy', SOURCE)
deploy = importlib.util.module_from_spec(spec)
spec.loader.exec_module(deploy)


def archive(path, entries):
    with tarfile.open(path, 'w:gz') as bundle:
        for name, value in entries:
            member = tarfile.TarInfo(name)
            if value is None:
                member.type = tarfile.SYMTYPE
                member.linkname = '/etc/shadow'
                bundle.addfile(member)
            else:
                member.size = len(value)
                bundle.addfile(member, io.BytesIO(value))


class FakeSystem:
    def __init__(self):
        self.calls = []
        self.active = True
        self.fail_build = False
        self.fail_start = 0
        self.fail_stop = False
        self.healthy = True
        self.deployment = None

    def service(self, action, check=True):
        self.calls.append(('service', action))
        if action == 'stop':
            if self.fail_stop:
                if check:
                    raise RuntimeError('stop failed')
                return 1
            self.active = False
        elif action == 'start':
            if self.fail_start:
                self.fail_start -= 1
                raise RuntimeError('start failed')
            self.active = True
        elif action == 'status':
            return 0 if self.active else 3
        return 0

    def run(self, args, **kwargs):
        args = tuple(str(arg) for arg in args)
        self.calls.append(args)
        if args[:2] == ('cmake', '--build') and self.fail_build:
            raise RuntimeError('compiler failed')
        if args[:2] == ('cmake', '--install'):
            payload = Path(args[args.index('--prefix') + 1])
            deploy.atomic_bytes(payload / 'bin/protoface', b'new binary', 0o755)
            deploy.atomic_bytes(payload / 'share/protoface/static/index.html', b'new web')
            deploy.atomic_bytes(payload / 'libexec/protoface-network', b'new helper', 0o755)
        if args == ('systemctl', 'start', 'protoface-deploy-guard.service'):
            self.deployment.tick()
        return 0

    def reload(self):
        self.calls.append(('reload',))

    def health(self, payload, port, panel):
        self.calls.append(('health', str(payload), port, panel))
        if not self.healthy:
            raise RuntimeError('HTTP/panel health check failed')


class Transactions(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.fs = Path(self.temporary.name)
        self.system = FakeSystem()
        self.now = 1000.0
        self.boot = 'boot-a'
        self.d = deploy.Deployment(system_root=self.fs, system=self.system,
                                   clock=lambda: self.now, boot=lambda: self.boot)
        self.system.deployment = self.d
        self.original = {
            'usr/bin/protoface': b'old binary',
            'usr/share/protoface/static/index.html': b'old web',
            'usr/libexec/protoface-network': b'old helper',
            'etc/systemd/system/protoface.service': b'old init',
            'etc/default/protoface': b'PROTOFACE_ARGS="--slowdown 2"',
            'etc/protoface/settings.toml': b'AP_SSID="Alan-Protogen"',
            'var/lib/protoface/pfs': b'old runtime',
        }
        for name, value in self.original.items():
            deploy.atomic_bytes(self.fs / name, value, 0o755 if name.startswith('usr/') else 0o600)
        self.bundle = self.fs / 'upload.tar.gz'
        archive(self.bundle, [('src_linux/packaging/deploy.py', SOURCE.read_bytes()),
                              ('src_linux/CMakeLists.txt', b'# test source')])
        self.sha = hashlib.sha256(self.bundle.read_bytes()).hexdigest()

    def stage(self, release='new'):
        self.d.prepare(release, self.bundle, self.sha)

    def pending(self, release='new'):
        self.stage(release)
        self.d.launch(release)
        self.assertIsNone(self.d.current())
        self.d.tick()
        self.assertEqual(deploy.load(self.d.transaction)['status'], 'pending')
        return deploy.load(self.d.transaction)

    def assert_restored(self):
        for name in deploy.FILES:
            target = self.fs / name
            if name in self.original:
                self.assertEqual(target.read_bytes(), self.original[name], name)
            else:
                self.assertFalse(target.exists(), name)
        self.assertTrue(self.system.active)
        self.assertEqual((self.d.root / 'current/bin/protoface').read_bytes(), b'old binary')
        self.assertEqual((self.d.root / 'current/share/protoface/static/index.html').read_bytes(), b'old web')

    def test_build_keeps_application_running_and_waits_for_explicit_activation(self):
        self.stage()
        self.assertTrue(self.system.active)
        self.assertNotIn(('service', 'stop'), self.system.calls)
        self.assertEqual(deploy.load(self.d.root / 'jobs/new.json')['status'], 'ready')
        self.assertIsNone(self.d.current())
        for name, value in self.original.items():
            self.assertEqual((self.fs / name).read_bytes(), value)

    def test_failed_build_does_not_stop_or_switch_application(self):
        self.system.fail_build = True
        with self.assertRaisesRegex(RuntimeError, 'compiler'):
            self.stage()
        self.assertNotIn(('service', 'stop'), self.system.calls)
        self.assertIsNone(self.d.current())
        self.assertEqual(deploy.load(self.d.root / 'jobs/new.json')['status'], 'failed')

    def test_checksum_is_checked_before_extracting_or_stopping(self):
        with self.assertRaisesRegex(ValueError, 'checksum'):
            self.d.prepare('new', self.bundle, '0' * 64)
        self.assertFalse(self.d.release('new').exists())
        self.assertEqual(self.system.calls, [])

    def test_deadline_restores_binary_assets_config_and_optional_runtime(self):
        transaction = self.pending()
        self.assertTrue(transaction['previous'].startswith('baseline-'))
        for name in deploy.FILES[1:]:
            deploy.atomic_bytes(self.fs / name, b'new version changed this')
        self.now += 121
        self.d.tick()
        self.assertEqual(deploy.load(self.d.transaction)['status'], 'rolled_back')
        self.assert_restored()

    def test_confirmation_retains_release_after_deadline(self):
        self.pending()
        self.d.confirm('new')
        self.now += 200
        self.d.tick()
        self.assertEqual(self.d.current(), 'new')
        self.assertEqual(deploy.load(self.d.transaction)['status'], 'confirmed')
        self.assertEqual(self.system.calls[-1][0], 'health')

    def test_wrong_release_and_failed_health_cannot_confirm(self):
        self.pending()
        with self.assertRaisesRegex(RuntimeError, 'not waiting'):
            self.d.confirm('another')
        self.system.healthy = False
        with self.assertRaisesRegex(RuntimeError, 'health'):
            self.d.confirm('new')
        self.assertEqual(deploy.load(self.d.transaction)['status'], 'pending')

    def test_late_confirmation_rolls_back(self):
        self.pending()
        self.now += 121
        with self.assertRaisesRegex(RuntimeError, 'expired'):
            self.d.confirm('new')
        self.assert_restored()

    def test_monotonic_deadline_survives_wall_clock_moving_backwards(self):
        self.pending()
        transaction = deploy.load(self.d.transaction)
        transaction['monotonic_deadline'] = 1
        deploy.save(self.d.transaction, transaction)
        self.now -= 500
        self.d.tick()
        self.assert_restored()

    def test_guard_restart_during_activation_recovers(self):
        self.pending()
        transaction = deploy.load(self.d.transaction)
        transaction['status'] = 'activating'
        deploy.save(self.d.transaction, transaction)
        restarted = deploy.Deployment(system_root=self.fs, system=self.system,
                                      clock=lambda: self.now, boot=lambda: self.boot)
        restarted.tick()
        self.assert_restored()

    def test_reboot_recovers_without_recursively_starting_systemd_services(self):
        self.pending()
        self.boot = 'boot-b'
        self.system.calls.clear()
        self.d.recover()
        self.assertEqual(self.system.calls, [('reload',)])
        self.assertEqual(deploy.load(self.d.transaction)['status'], 'rolled_back')
        self.assert_restored()

    def test_reboot_before_switch_cancels_queue(self):
        self.stage()
        self.d.launch('new')
        self.boot = 'boot-b'
        self.d.recover()
        self.assertIsNone(self.d.current())
        self.assertEqual(deploy.load(self.d.transaction)['status'], 'cancelled')
        self.assertNotIn(('service', 'stop'), self.system.calls)

    def test_failed_candidate_start_immediately_restores_previous(self):
        self.stage()
        self.d.launch('new')
        self.system.fail_start = 1
        self.d.tick()
        self.assertEqual(deploy.load(self.d.transaction)['status'], 'rolled_back')
        self.assert_restored()

    def test_failed_rollback_is_retried_by_guard(self):
        self.pending()
        self.now += 121
        self.system.fail_stop = True
        self.d.tick()
        self.assertEqual(deploy.load(self.d.transaction)['status'], 'rollback_failed')
        self.assertEqual(self.d.current(), 'new')
        self.system.fail_stop = False
        self.d.tick()
        self.assert_restored()

    def test_manual_rollback_also_available_after_confirmation(self):
        self.pending()
        self.d.confirm('new')
        self.d.manual_rollback('new')
        self.assert_restored()

    def test_operator_can_cancel_a_queued_update_before_switch(self):
        self.stage()
        self.d.launch('new')
        self.d.manual_rollback('new')
        self.d.tick()
        self.assertIsNone(self.d.current())
        self.assertNotIn(('service', 'stop'), self.system.calls)
        self.assertEqual(deploy.load(self.d.transaction)['status'], 'cancelled')

    def test_two_updates_chain_to_the_immediately_previous_release(self):
        self.pending()
        self.d.confirm('new')
        self.stage('next')
        self.d.launch('next')
        self.d.tick()
        self.assertEqual(deploy.load(self.d.transaction)['previous'], 'new')
        self.d.manual_rollback('next')
        self.assertEqual(self.d.current(), 'new')

    def test_busy_transaction_and_missing_guard_reject_new_activation(self):
        self.stage()
        self.now += 6
        with self.assertRaisesRegex(RuntimeError, 'guard'):
            self.d.launch('new')
        self.d.tick()
        self.d.launch('new')
        with self.assertRaisesRegex(RuntimeError, 'unconfirmed'):
            self.d.launch('new')

    def test_another_build_holds_exclusive_staging_lock(self):
        self.stage()
        with self.d.lock('build'):
            with self.assertRaises(BlockingIOError):
                self.d.launch('new')

    def test_systemd_units_are_valid_and_guard_restart_does_not_stop_application(self):
        self.stage()
        guard = self.fs / 'etc/systemd/system/protoface-deploy-guard.service'
        self.assertIn(b'After=network.target NetworkManager.service protoface-deploy-guard.service', self.d.managed_service())
        self.assertNotIn(b'Requires=protoface-deploy-guard', self.d.managed_service())
        self.assertIn(b'--network-helper /opt/protoface/current/libexec/', self.d.managed_service())
        self.assertIn(b'$PROTOFACE_ARGS', self.d.managed_service())
        self.assertIn(b'ExecStartPre=', guard.read_bytes())
        if shutil.which('systemd-analyze'):
            # Static unit verification without executing anything or requiring
            # a real payload binary to be installed in the host's /opt.
            app = self.fs / 'etc/systemd/system/protoface.service'
            data = self.d.managed_service().decode()
            data = data.replace('/opt/protoface/current/bin/protoface', '/bin/true')
            app.write_text(data)
            subprocess.run(['systemd-analyze', 'verify', str(guard), str(app)], check=True)

    def test_invalid_archive_paths_links_and_duplicates_are_rejected(self):
        for entries in ([('../outside', b'x')], [('/src_c/test', b'x')],
                        [('src_c/link', None)], [('etc/shadow', b'x')],
                        [('src_c/test', b'x'), ('src_c/test', b'y')]):
            with self.subTest(entries=entries), tempfile.TemporaryDirectory() as output:
                archive(self.bundle, entries)
                with self.assertRaises(ValueError):
                    deploy.extract(self.bundle, Path(output) / 'source')

    def test_release_ids_and_existing_links_cannot_escape_managed_paths(self):
        with self.assertRaises(ValueError):
            self.d.release('../outside')
        self.d.release('linked').symlink_to(self.fs)
        with self.assertRaises(ValueError):
            self.d.release('linked')
        (self.d.root / 'current').symlink_to(self.fs)
        with self.assertRaises(ValueError):
            self.d.current()


class HealthCheck(unittest.TestCase):
    def test_running_release_http_platform_and_hub75_are_required(self):
        system = deploy.System()
        system.service = Mock(return_value=0)
        payload = Path('/opt/protoface/releases/new/payload')
        exe = Mock()
        exe.resolve.return_value = payload / 'bin/protoface'
        reply = Mock()
        reply.__enter__ = Mock(return_value=reply)
        reply.__exit__ = Mock(return_value=False)
        opener = Mock()
        opener.open.return_value = reply
        with patch.object(Path, 'glob', return_value=[exe]), patch.object(deploy.urllib.request, 'build_opener', return_value=opener):
            for value, panel, ok in (
                    ({'platform': 'linux', 'panel_ready': True, 'panel_backend': 'rpi-rgb-led-matrix'}, True, True),
                    ({'platform': 'linux', 'panel_ready': False}, True, False),
                    ({'platform': 'linux', 'panel_ready': False}, False, True),
                    ({'platform': 'esp32', 'panel_ready': True}, False, False)):
                with self.subTest(value=value, panel=panel):
                    reply.read.return_value = json.dumps(value).encode()
                    if ok:
                        system.health(payload, 8080, panel)
                    else:
                        with self.assertRaises(RuntimeError):
                            system.health(payload, 8080, panel)
        opener.open.assert_called_with('http://127.0.0.1:8080/api/mirror', timeout=3)
        with patch.object(Path, 'glob', return_value=[]):
            with self.assertRaisesRegex(RuntimeError, 'not running'):
                system.health(payload, 8080, False)


if __name__ == '__main__':
    unittest.main(verbosity=2)
