#!/usr/bin/env python3
"""Run a standalone BSP-style binary on the emulator: emurun.py DEVICE APP.bin [TIMEOUT]"""
import os, pty, sys, threading, subprocess, tty, time, signal
ROOT = os.path.realpath(os.path.join(os.path.dirname(__file__), '../../pmb887x-emu'))
dev, app = sys.argv[1], sys.argv[2]
timeout = int(sys.argv[3]) if len(sys.argv) > 3 else 300
def bridge(a, b):
	while True:
		try:
			d = os.read(a, 4096)
		except OSError:
			return
		if not d:
			return
		try:
			os.write(b, d)
		except OSError:
			return
qm, qs = pty.openpty(); tm, ts = pty.openpty()
tty.setraw(qs); tty.setraw(ts)
threading.Thread(target=bridge, args=(qm, tm), daemon=True).start()
threading.Thread(target=bridge, args=(tm, qm), daemon=True).start()
emu_args = [f'{ROOT}/build/pmb887x-emu', '--device', dev, '--serial', os.ttyname(qs), '-W', '--headless']
emu = subprocess.Popen(emu_args, cwd=ROOT,
	stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
try:
	boot_args = [f'{ROOT}/bsp/boot.sh', app, '--device', os.ttyname(ts)]
	t = subprocess.run(boot_args, cwd=f'{ROOT}/bsp/unit', timeout=timeout)
except subprocess.TimeoutExpired:
	print('TIMEOUT')
finally:
	os.killpg(emu.pid, signal.SIGTERM)
