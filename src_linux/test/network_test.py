"""Validate NM profiles and transitions without changing any host interface."""
import configparser
import hashlib
import importlib.machinery
import importlib.util
from pathlib import Path
import stat
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

path = Path(__file__).resolve().parents[1] / 'packaging/protoface-network'
loader = importlib.machinery.SourceFileLoader('protoface_network', str(path))
spec = importlib.util.spec_from_loader(loader.name, loader)
module = importlib.util.module_from_spec(spec)
loader.exec_module(module)


class Network(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        module.ROOT = Path(self.temp.name) / 'run'
        module.PROFILES = Path(self.temp.name) / 'profiles'
        self.config = {'HOME_WIFI_SSID': 'A "test" Wi-Fi', 'HOME_WIFI_PASSWORD': 'secret-passphrase',
                       'BACKUP_WIFI_SSID': '1;2;3;', 'AP_SSID': 'Alan-Protogen', 'AP_PASSWORD': '',
                       'DEVICE_HOSTNAME': module.socket.gethostname()}
        self.calls = []
        self.status = ''

    def command(self, *args, **kwargs):
        self.calls.append(args)
        return self.status if kwargs.get('capture') else ''

    def test_station_uses_private_profile_and_never_puts_credentials_in_argv(self):
        with patch.object(module, 'command', side_effect=self.command):
            module.apply(self.config, 'station-main')
        path = module.PROFILES / 'protoface-station-main.nmconnection'
        self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o600)
        data = path.read_text()
        self.assertNotIn('secret-passphrase', data)
        self.assertIn('autoconnect=false', data)
        self.assertIn(hashlib.pbkdf2_hmac('sha1', b'secret-passphrase', self.config['HOME_WIFI_SSID'].encode(), 4096, 32).hex(), data)
        self.assertNotIn('secret-passphrase', str(self.calls))
        self.assertNotIn(self.config['HOME_WIFI_SSID'], str(self.calls))
        self.assertEqual(self.calls[0], ('nmcli', 'connection', 'load', str(path)))
        self.assertIn('up', self.calls[1])

    def test_ap_off_and_profile_health(self):
        with patch.object(module, 'command', side_effect=self.command):
            module.apply(self.config, 'ap')
            identity = (module.ROOT / 'network.uuid').read_text().strip()
            self.status = '100 (connected)\n' + identity
            module.apply(self.config, 'check')
            self.status = '100 (connected)\nwrong-uuid'
            with self.assertRaises(RuntimeError):
                module.apply(self.config, 'check')
            module.apply(self.config, 'off')
        self.assertFalse((module.ROOT / 'network.uuid').exists())
        self.assertEqual(self.calls[-1], ('nmcli', '--wait', '3', 'device', 'disconnect', 'wlan0'))
        data = (module.PROFILES / 'protoface-ap.nmconnection').read_text()
        self.assertIn('method=shared', data)
        self.assertIn('address1=192.168.4.1/24', data)
        self.assertNotIn('[wifi-security]', data)
        self.assertFalse(any('delete' in call for call in self.calls))

    def test_invalid_credentials_do_not_change_live_connection(self):
        for change in ({'AP_SSID': 'bad\ninterface=eth0'}, {'AP_PASSWORD': 'short'}, {'AP_SSID': 'x' * 33}):
            with self.subTest(change=change), patch.object(module, 'command', side_effect=self.command):
                with self.assertRaises(ValueError):
                    module.apply(dict(self.config, **change), 'ap')
        self.assertEqual(self.calls, [])

    def test_nm_keyfiles_roundtrip_with_real_libnm_when_available(self):
        try:
            import gi
            gi.require_version('NM', '1.0')
            from gi.repository import GLib, NM
        except (ImportError, ValueError) as error:
            # PyGObject may be installed without the separate NM typelib.
            # require_version raises ValueError for that missing namespace.
            self.skipTest('Optional libnm Python introspection unavailable: ' + str(error))
        for mode in module.MODES:
            identity, data = module.profile(self.config, mode)
            keyfile = GLib.KeyFile.new()
            keyfile.load_from_data(data, len(data), GLib.KeyFileFlags.NONE)
            connection = NM.keyfile_read(keyfile, '/run/NetworkManager/system-connections', 0, None, None)
            self.assertTrue(connection.verify())
            expected = self.config['AP_SSID' if mode == 'ap' else 'HOME_WIFI_SSID' if mode == 'station-main' else 'BACKUP_WIFI_SSID']
            self.assertEqual(bytes(connection.get_setting_wireless().get_ssid().get_data()), expected.encode())
            self.assertEqual(connection.get_uuid(), identity)

    def test_missing_nm_typelib_skips_optional_roundtrip(self):
        gi_without_nm = Mock()
        gi_without_nm.require_version.side_effect = ValueError('Namespace NM not available')
        with patch.dict(sys.modules, {'gi': gi_without_nm}):
            with self.assertRaises(unittest.SkipTest):
                self.test_nm_keyfiles_roundtrip_with_real_libnm_when_available()

    def test_load_flat_toml(self):
        path = Path(self.temp.name) / 'settings.toml'
        path.write_text('AP_SSID="Alan-Protogen" # comment\nMIC_ON=true\n')
        self.assertEqual(module.load_config(path)['AP_SSID'], 'Alan-Protogen')


if __name__ == '__main__':
    unittest.main(verbosity=2)
