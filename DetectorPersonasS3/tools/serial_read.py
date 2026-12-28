#!/usr/bin/env python3
"""Lee el monitor serie N segundos SIN reiniciar la placa. Uso: serial_read.py COM16 25 [reset]"""
import sys, time, serial
port, secs = sys.argv[1], float(sys.argv[2]); reset = len(sys.argv) > 3
s = serial.Serial(); s.port = port; s.baudrate = 115200; s.timeout = 0.2
s.dtr = False; s.rts = False           # fijar ANTES de abrir: si no, abrir el puerto resetea el ESP32
s.open()
if reset:
    s.rts = True; time.sleep(0.1); s.rts = False
t0 = time.time(); buf = b''
while time.time() - t0 < secs:
    buf += s.read(4096)
s.close()
txt = buf.decode('utf-8', 'replace')
print('\n'.join(l for l in txt.splitlines() if not l.startswith(('ESP-ROM','Build:','rst:','SPIWP','mode:','load:','entry','Saved PC'))))
