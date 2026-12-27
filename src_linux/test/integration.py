"""Run the real Linux app on loopback, with explicit virtual hardware only."""
from concurrent.futures import ThreadPoolExecutor
import json
import http.client
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import time
import urllib.parse
import zlib

repo = Path(__file__).resolve().parents[2]
binary = str(Path(sys.argv[1]).resolve())
with socket.socket() as reservation:
    reservation.bind(('127.0.0.1', 0))
    port = reservation.getsockname()[1]

def request(path, fields=None, expected=200):
    data = None if fields is None else urllib.parse.urlencode(fields).encode()
    # Each worker owns and closes its connection; no shared urllib opener or
    # environment proxy handler participates in the concurrent loopback test.
    connection=http.client.HTTPConnection('127.0.0.1',port,timeout=4)
    try:
        connection.request('GET' if fields is None else 'POST',path,body=data,
                           headers={'Connection':'close','Content-Type':'application/x-www-form-urlencoded'})
        response=connection.getresponse();payload=response.read()
        assert response.status == expected, (path,response.status,payload)
        return json.loads(payload) if 'json' in response.getheader('Content-Type','') else payload
    finally:
        connection.close()

with tempfile.TemporaryDirectory(prefix='protoface-integration-') as state:
    config = Path(state)/'settings.toml'
    config.write_text('WIFI_CONNECT_ON=false\nWIFI_BROADCAST_ON=false\nSSD1306_ON=false\n')
    command = [binary, '--headless', '--assets', str(repo/'src_c/data'), '--config', str(config),
               '--state', state, '--port', str(port), '--run-seconds', '45']
    log = open(Path(state)/'app.log', 'w+')
    app = subprocess.Popen(command, stdout=log, stderr=log)
    try:
        for _ in range(100):
            try:
                menu = request('/api/menu')
                break
            except (OSError, AssertionError):
                assert app.poll() is None
                time.sleep(.05)
        else:
            raise AssertionError('HTTP startup timeout')
        assert b'Matrix Portal' in request('/')
        assert request('/api/perf')['fan_percent'] == 0
        request('/api/select', {'screen':'main_menu', 'index':1})
        menu = request('/api/select', {'screen':'settings_menu', 'index':3})
        assert request('/api/perf')['fan_percent'] == 100
        request('/api/select', {'screen':'stale-screen', 'index':3}, 409)
        request('/api/snow/melt-speed', {'percent':0}, 400)
        request('/api/snow/melt-speed', {'percent':175})
        speak=request('/api/speak')['values'];speak['gain']=1.5
        assert request('/api/speak', speak)['values']['gain']==1.5
        request('/api/speak', dict(speak, full=0),400)
        assert request('/api/motion')['valid'] is False
        status = request('/api/mirror')
        assert status['platform']=='linux' and status['panel_refresh_source']=='unavailable'
        assert status['panel_memory'] is None
        assert status['panel_backend']=='headless'
        start = request('/api/mirror/start', {'version':2})
        request('/api/mirror/start', {'version':2}, 409)
        frame = bytes((i*37+11)%256 for i in range(12288))
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
            for index in reversed(range(12)):
                header = struct.pack('<4sBBBBIIII', b'PFM2', 2, 24, index, 12,
                                     start['session'], 1, zlib.crc32(frame), len(frame))
                sender.sendto(header+frame[index*1024:(index+1)*1024], ('127.0.0.1',4242))
        for _ in range(20):
            status = request('/api/mirror')
            if status['received'] == 1:
                break
            time.sleep(.025)
        assert status['received'] == 1 and status['streaming']
        request('/api/mirror/stop', {'session':start['session']+1}, 409)
        request('/api/mirror/stop', {'session':start['session']})
        assert request('/api/mirror')['active'] is False
        with ThreadPoolExecutor(max_workers=6) as pool:
            list(pool.map(lambda i:request('/api/menu?parallel='+str(i)), range(24)))
        app.terminate()
        assert app.wait(timeout=5) == 0
        app = subprocess.Popen(command, stdout=log, stderr=log)
        for _ in range(100):
            try:
                assert request('/api/perf')['fan_percent']==100
                assert request('/api/speak')['values']['gain']==1.5
                break
            except OSError:
                time.sleep(.05)
        else:
            raise AssertionError('Restart timeout')
    except Exception:
        log.flush();log.seek(0);print(log.read(),file=sys.stderr)
        raise
    finally:
        if app.poll() is None:
            app.terminate()
            app.wait(timeout=5)
        log.close()
print('Linux HTTP/menu/persistence, concurrent requests and live UDP v2 loopback passed')
