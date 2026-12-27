#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-2.0-only
"""Stage a runtime overlay for the next boot. Never detach a live DRM device."""
import contextlib
import fcntl
import os
from pathlib import Path
import platform
import pwd
import re
import shutil
import signal
import subprocess
import sys
import tarfile
import tempfile

SOURCE = Path(__file__).resolve().parents[1]
LIB = Path('/usr/local/lib/turbospi')
UNINSTALL = Path('/usr/local/sbin/turbospi-uninstall')
UNITS = Path('/etc/systemd/system')
STATE = Path('/var/lib/turbospi')
SERVICE = 'turbospi.service'
LEGACY = 'turbospi.timer'
SERVICES = (SERVICE, 'turbospi-rollback.service')
KERNEL = platform.release()
SYS = Path('/sys')
SPI = Path('/sys/bus/spi/devices/spi0.0')
DT = Path('/proc/device-tree')
SPEEDS = ('20000000', '25000000', '34000000', '50000000', '100000000')


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(*args, capture=False):
    return subprocess.run(args, check=True, text=True,
                          stdout=subprocess.PIPE if capture else None).stdout


def ctl(*args):
    run('systemctl', *args)


def installed(package):
    p = subprocess.run(['dpkg-query', '-W', '-f=${db:Status-Status}', package],
                       text=True, capture_output=True, check=False)
    return p.returncode == 0 and p.stdout == 'installed'


def board(model, machine, distro, kernel):
    require(model.startswith('Raspberry Pi 5 Model B '), 'Requires Raspberry Pi 5 Model B')
    require(machine == 'aarch64' and distro == ('debian', '13', 'arm64'),
            'Requires Raspberry Pi OS 64-bit Trixie')
    require(re.fullmatch(r'6\.18\.\d+\+rpt-rpi-2712', kernel),
            'Unsupported kernel. Requires the Pi 2712 6.18.y kernel and matching headers')


def display():
    node = DT / (DT / 'aliases/spi0').read_bytes().rstrip(b'\0').decode().lstrip('/')
    require(b'snps,dw-apb-ssi' in (node / 'compatible').read_bytes() and
            (node / 'dmas').is_file(), 'Missing RP1 SPI0 or DMA binding')
    if ((SYS / 'module/turbospi').exists() or (SPI / 'metrics').exists()):
        require((SPI / 'driver').resolve().name == 'turbospi' and
                (SPI / 'of_node/compatible').read_bytes() == b'turbospi,mhs35\0' and
                any('480x320' in f.read_text().splitlines()
                    for f in (SYS / 'class/drm').glob('card*-SPI-1/modes')) and
                'errors=0' in (SPI / 'metrics').read_text().split(),
                'Active panel check failed. Leaving it attached')
        return True
    require(not (SYS / 'class/spi_master/spi0').exists() and
            (node / 'status').read_bytes().rstrip(b'\0') == b'disabled',
            'SPI0 already enabled. Resolve the conflicting boot overlay first')
    return False


def check():
    os_info = platform.freedesktop_os_release()
    board((DT / 'model').read_text(), platform.machine(),
          (os_info['ID'], os_info['VERSION_ID'],
           run('dpkg', '--print-architecture', capture=True).strip()), KERNEL)
    require(Path('/etc/rpi-issue').exists() and installed('raspberrypi-sys-mods'),
            'Raspberry Pi OS image markers missing')
    require(Path('/sys/module/v3d').exists() and Path('/sys/module/vc4').exists()
            and any(Path('/dev/dri').glob('renderD*')), 'V3D / VC4 KMS unavailable')
    require(Path('/proc/sys/kernel/modules_disabled').read_text().strip() == '0',
            'Kernel module loading disabled')
    for what in ('is-enabled', 'is-active'):
        ctl(what, '--quiet', 'ssh.service')
    require(not (STATE / 'in-progress').exists(), 'Inspect the previous startup failure first')
    return display()


def backup():
    folder = STATE / 'backups'
    folder.mkdir(mode=0o700, parents=True, exist_ok=True)
    target = Path(tempfile.mkdtemp(prefix='pre-install-', dir=folder))
    boot = Path('/boot/firmware')
    files = {boot / 'config.txt', boot / 'cmdline.txt'}
    require(all(f.is_file() for f in files), 'Missing firmware boot configuration')
    files.update(boot.glob('*.txt'))
    home = Path(pwd.getpwuid(int(os.environ.get('SUDO_UID', os.getuid()))).pw_dir)
    for root in (home / '.config', Path('/etc/xdg')):
        for name in ('labwc/environment', 'labwc/rc.xml', 'kanshi/config',
                     'wayfire.ini', 'monitors.xml', 'wlr-randr/config'):
            files.add(root / name)
    files.update(Path('/etc/X11/xorg.conf.d').glob('*.conf'))
    files.update((Path('/etc/X11/xorg.conf'), Path('/etc/xdg/wayfire.ini')))
    with tarfile.open(target / 'settings.tar', 'x') as archive:
        for f in sorted(files):
            if f.is_file() or f.is_symlink():
                archive.add(f, arcname=str(f).lstrip('/'), recursive=False)
    print('Private backup:', target, flush=True)


def dependencies(live):
    packages = ['build-essential', 'device-tree-compiler', 'kmod', 'raspi-utils-dt',
                'gpiod', 'linux-headers-' + KERNEL]
    missing = [name for name in packages if not installed(name)]
    if missing:
        run('apt-get', 'update')
        args = ['--no-install-recommends', '--no-remove', '--no-upgrade', 'install', *missing]
        plan = run('apt-get', '-s', *args, capture=True)
        require(not re.search(r'^(Remv |Inst \S+ \[|Inst (linux-image|raspi-firmware))',
                              plan, re.M), 'APT would modify existing system packages. Aborting')
        run('apt-get', '-y', *args)
    tree = Path('/lib/modules') / KERNEL / 'build'
    require((tree / 'include/config/kernel.release').read_text().strip() == KERNEL,
            'Header release mismatch')
    for name in ('dtoverlay', 'modinfo', 'dtc', 'fdtget', 'systemd-analyze'):
        require(shutil.which(name), 'Missing tool ' + name)
    if not live:
        info = run('gpioinfo', *['GPIO' + str(i) for i in (7, 8, 9, 10, 11, 24, 25)],
                   capture=True)
        require(len(info.splitlines()) == 7 and 'consumer=' not in info and
                'output' not in info, 'SPI0, D/C or reset GPIOs already in use')


def prepare():
    live = check()
    if not live:
        with open('/dev/tty', 'r') as tty:
            print('No readable LCD ID. Confirm Display-G / MHS35 480x320, 16-bit commands,'
                  ' CE0, D/C GPIO24, reset GPIO25. Type MHS35 to continue:', file=sys.stderr, flush=True)
            require(tty.readline().strip() == 'MHS35', 'Display unconfirmed')
    backup()
    dependencies(live)
    print('Preflight passed on', KERNEL, flush=True)


def contents(speed):
    result = {UNINSTALL: (Path(__file__).read_bytes(), 0o755),
              LIB / 'kernel': ((KERNEL + '\n').encode(), 0o644),
              LIB / 'speed': ((speed + '\n').encode(), 0o644)}
    for name in ('turbospi.ko', 'turbospi.dtbo'):
        result[LIB / name] = ((SOURCE / 'driver' / name).read_bytes(), 0o644)
    for name in ('activate', 'rollback.sh'):
        result[LIB / name] = ((SOURCE / 'scripts' / name).read_bytes(), 0o755)
    for name in SERVICES:
        result[UNITS / name] = ((SOURCE / 'scripts' / name).read_bytes(), 0o644)
    return result


def write(path, item):
    if item is None:
        path.unlink(missing_ok=True)
        return
    data, mode = item
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        try:
            tmp.write(data)
            tmp.flush()
            os.fchmod(tmp.fileno(), mode)
            os.fsync(tmp.fileno())
            os.replace(tmp.name, path)
        finally:
            Path(tmp.name).unlink(missing_ok=True)


def transaction(changes, removing):
    old = {}
    for path in changes:
        require(not path.is_symlink(), 'Unexpected symlink ' + str(path))
        if path.exists():
            require(path.is_file(), 'Unexpected object ' + str(path))
            old[path] = (path.read_bytes(), path.stat().st_mode & 0o777)
        else:
            old[path] = None
    enabled = (UNITS / 'multi-user.target.wants' / SERVICE).is_symlink()
    timer = (UNITS / LEGACY in changes and
             (UNITS / 'timers.target.wants' / LEGACY).is_symlink())
    modified = []
    try:
        if timer:
            ctl('disable', '--now', LEGACY)
        if removing and enabled:
            ctl('disable', SERVICE)
        for path, item in changes.items():
            modified.append(path)
            write(path, item)
        ctl('daemon-reload')
        if not removing:
            run('systemd-analyze', 'verify', *SERVICES)
            ctl('enable', SERVICE)
            ctl('is-enabled', '--quiet', SERVICE)
            ctl('is-active', '--quiet', 'ssh.service')
    except BaseException:
        print('Restoring previous TurboSPI files and boot settings', file=sys.stderr)
        if not enabled and (UNITS / SERVICE).exists():
            subprocess.run(['systemctl', 'disable', SERVICE], check=False)
        for path in reversed(modified):
            write(path, old[path])
        ctl('daemon-reload')
        if enabled:
            ctl('enable', SERVICE)
        if timer:
            ctl('enable', LEGACY)
        raise


def install(speed):
    require(speed in SPEEDS, 'Unsupported SPI speed')
    check()
    module = SOURCE / 'driver/turbospi.ko'
    require(run('modinfo', '-F', 'vermagic', module, capture=True).split()[0] == KERNEL,
            'Wrong module version')
    require(run('modinfo', '-F', 'name', module, capture=True).strip() == 'turbospi',
            'Wrong module')
    require(run('fdtget', SOURCE / 'driver/turbospi.dtbo',
                '/fragment@0/__overlay__/display@0', 'compatible', capture=True).strip()
            == 'turbospi,mhs35', 'Wrong overlay')
    for helper in ('drm_mipi_dbi', 'drm_dma_helper', 'drm_client_lib'):
        run('modprobe', '-n', helper)
    payload = contents(speed)
    if any(p.exists() for p in payload):
        require((LIB / 'kernel').is_file() and (UNITS / 'turbospi.service').is_file()
                and 'ExecStart=/usr/local/lib/turbospi/activate' in
                (UNITS / 'turbospi.service').read_text(), 'Conflicting installation files')
    if (UNITS / LEGACY).exists():
        require('Description=Delayed TurboSPI activation' in
                (UNITS / LEGACY).read_text(), 'Conflicting timer')
        payload[UNITS / LEGACY] = None
    transaction(payload, False)
    print('Installed for the next boot at', speed, 'Hz. Reboot when ready.')


def uninstall():
    paths = [UNITS / n for n in SERVICES] + [LIB / n for n in
             ('kernel', 'speed', 'turbospi.dtbo', 'turbospi.ko', 'activate', 'rollback.sh')]
    paths += [STATE / 'in-progress', UNINSTALL]
    if any(f.exists() for f in paths):
        transaction(dict.fromkeys(paths), True)
        with contextlib.suppress(OSError):
            LIB.rmdir()
    print('Removed. Reboot when ready to release any active overlay. Backups retained.')


def interrupted(signum, frame):
    raise InterruptedError('Installation interrupted')


def main():
    require(os.geteuid() == 0, 'Run via the installer or sudo')
    os.environ.update(PATH='/usr/sbin:/usr/bin:/sbin:/bin', LC_ALL='C')
    os.umask(0o022)
    for sig in (signal.SIGTERM, signal.SIGHUP):
        signal.signal(sig, interrupted)
    with open('/run/turbospi-install.lock', 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if Path(__file__) == UNINSTALL and len(sys.argv) == 1:
            uninstall()
        elif sys.argv[1:] == ['prepare']:
            prepare()
        elif len(sys.argv) == 3 and sys.argv[1] == 'install':
            install(sys.argv[2])
        elif sys.argv[1:] == ['uninstall']:
            uninstall()
        else:
            raise SystemExit('Invalid operation')


if __name__ == '__main__':
    try:
        main()
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        sys.exit(f'TurboSPI: {error}')
