"""Boot the packaged kernel on virt. No physical media or LAN forwarding."""
import os
from pathlib import Path
import select
import subprocess
import sys
import tempfile
import time


def wait_for(vm, marker):
    deadline = time.monotonic() + 80
    output = b''
    while marker not in output:
        if not select.select([vm.stdout], [], [], max(0, deadline - time.monotonic()))[0]:
            raise TimeoutError(marker)
        buf = os.read(vm.stdout.fileno(), 4096)
        if not buf:
            raise RuntimeError('QEMU exited')
        sys.stdout.buffer.write(buf)
        sys.stdout.buffer.flush()
        output += buf


with tempfile.TemporaryDirectory() as tmp:
    kernel = Path(tmp) / 'Image'
    kernel.write_bytes(Path(sys.argv[1]).read_bytes()[65536:])
    with subprocess.Popen([
        'qemu-system-aarch64', '-M', 'virt', '-cpu', 'cortex-a53', '-m', '512',
        '-smp', '2', '-nographic', '-monitor', 'none', '-no-reboot',
        '-kernel', str(kernel), '-append', 'console=ttyAMA0 rdinit=/init loglevel=5',
        '-device', 'virtio-rng-device', '-netdev',
        'user,id=n,restrict=on,ipv6-net=fd12:3456::/64,hostfwd=tcp:127.0.0.1:18080-:80,hostfwd=tcp:127.0.0.1:10022-:22',
        '-device', 'virtio-net-device,netdev=n,mac=52:54:00:12:34:60',
        '-netdev', 'user,id=m,restrict=on', '-device', 'virtio-net-device,netdev=m',
    ], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as vm:
        try:
            wait_for(vm, b'# ')
            vm.stdin.write(b'for i in eth0 eth1; do ip link set $i down; '
                           b'if grep -q 34:60 /sys/class/net/$i/address; then p=swp1; else p=swp2; fi; '
                           b'ip link set $i name $p; done; /init network; '
                           b'test -f /run/oc200-recovery && echo console-$(id -u)\n')
            vm.stdin.flush()
            wait_for(vm, b'console-0')
            vm.stdin.write(b'until test -f /run/ssh-ready && ip -4 addr show swp1 | grep -q "inet " && '
                           b'ip -6 addr show swp1 | grep -q "scope global"; do sleep 1; done; '
                           b'ip addr; ip addr show swp2 | grep -q 172.16.0.100/24 && '
                           b'ip addr show swp2 | grep -q fc00::100/64 && '
                           b'wget -qO /dev/null http://[::1]/ && echo ipv6-$(id -u)\n')
            vm.stdin.flush()
            wait_for(vm, b'ipv6-0')
            page = subprocess.check_output(['curl', '-fsS', '--max-time', '10', 'http://127.0.0.1:18080/'])
            if b'OC200' not in page:
                raise RuntimeError('No recovery UI')
            if b'Installation Log' not in page:
                raise RuntimeError('Installation Log missing')
            api = 'http://127.0.0.1:18080/cgi-bin/api?'
            def request(action, post=False):
                flags = ['-X', 'POST', '-H', 'X-OC200-Recovery: 1'] if post else []
                return subprocess.check_output(['curl', '-sS', '--max-time', '10', *flags, api+action]).strip()

            request('begin', True)  # Missing size: must fail before opening storage.
            if b'ERROR Invalid size.' not in request('install-log'):
                raise RuntimeError('Missing failed upload event')
            if request('clear-log', True) != b'OK' or request('install-log'):
                raise RuntimeError('Log clear failed')
            status = subprocess.check_output(['curl', '-fsS', '--max-time', '10', 'http://127.0.0.1:18080/cgi-bin/api?status'])
            print(status.decode())
            for field in (b'kernel 7.3.11-oc200-recovery', b'addr swp1 fd12:', b'addr swp2 172.16.0.100/24', b'addr swp2 fc00::100/64'):
                if field not in status:
                    raise RuntimeError(field)
            uid = subprocess.check_output([
                'ssh', '-F', '/dev/null', '-oBatchMode=yes', '-oStrictHostKeyChecking=no',
                '-oUserKnownHostsFile=/dev/null', '-oIdentityAgent=none', '-oPubkeyAuthentication=no',
                '-p', '10022', 'root@127.0.0.1',
                'test -r /proc/mtd && command -v mtd_debug >/dev/null && flashcp -V >/dev/null 2>&1 && id -u'], timeout=15)
            if uid.strip() != b'0':
                raise RuntimeError('SSH root login failed')
            print('PASS: serial, HTTP, passwordless SSH')
        finally:
            vm.kill()
