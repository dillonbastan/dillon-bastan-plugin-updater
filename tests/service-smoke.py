import contextlib
import os
import pathlib
import socket
import struct
import subprocess
import sys
import time

binary = str(pathlib.Path(sys.argv[1]).resolve())
windows = sys.platform == 'win32'
name = 'DillonBastanPluginUpdater'
process = None
created = False

def command(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True, timeout=20)

def connect():
    if windows:
        deadline = time.monotonic() + 3
        while True:
            try:
                return open(r'\\.\pipe\DillonBastanPluginUpdater', 'r+b', buffering=0)
            except OSError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.05)
    client = socket.socket(socket.AF_UNIX)
    client.settimeout(4)
    client.connect('/run/dillon-bastan-plugin-updater.sock' if os.geteuid() == 0 else
                   os.environ['XDG_RUNTIME_DIR'] + '/dillon-bastan-plugin-updater.sock')
    return client

def send(client, data):
    if windows:
        client.write(data)
    else:
        client.sendall(data)

def receive(client, size):
    result = b''
    while len(result) < size:
        part = client.read(size - len(result)) if windows else client.recv(size - len(result))
        if not part:
            raise RuntimeError('Incomplete service response')
        result += part
    return result

def status():
    request = struct.pack('>IIB', 0x44554231, 1, 3) + b'immanence-plugin\0\0'
    with contextlib.closing(connect()) as client:
        send(client, struct.pack('<I', len(request)) + request)
        length = struct.unpack('<I', receive(client, 4))[0]
        assert 13 <= length <= 524288
        response = receive(client, length)
        assert response[:9] == struct.pack('>II', 0x44554231, 1) + b'\1'

try:
    if windows:
        command('sc.exe', 'create', name, 'binPath=', '"' + binary + '"')
        created = True
        command('sc.exe', 'start', name)
    else:
        process = subprocess.Popen([binary])
    deadline = time.monotonic() + 15
    while True:
        try:
            status()
            break
        except (OSError, RuntimeError):
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.1)
    with contextlib.closing(connect()) as stalled:
        send(stalled, b'\x20\x00')
        time.sleep(2)
        status()
    with contextlib.closing(connect()) as stalled:
        send(stalled, b'\x20\x00')
        started = time.monotonic()
        if windows:
            command('sc.exe', 'stop', name)
            while 'STOPPED' not in command('sc.exe', 'query', name).stdout:
                assert time.monotonic() - started < 5, 'Service stop timed out'
                time.sleep(0.1)
        else:
            process.terminate()
            process.wait(timeout=5)
        assert time.monotonic() - started < 5
    print('Service recovers from incomplete clients and stops promptly.')
finally:
    if process is not None and process.poll() is None:
        process.kill()
        process.wait()
    if created:
        subprocess.run(['sc.exe', 'stop', name], capture_output=True, timeout=20)
        subprocess.run(['sc.exe', 'delete', name], capture_output=True, timeout=20)
