#!/usr/bin/env python3
"""Log a panel's serial output to a file for a fixed time, with the seconds since
the start on every line. For bench measurements: frame times from a
-DDISPLAY_PERF_TRACE=1 build, or a memory soak from a -DDEBUG_DMA_TELEMETRY=1
build. Both switches go on a dev environment (esp32_4inch_dev or
esp32_7inch_dev, see src/dev/README.md).

    python tools/serial_capture.py COM3 out.log 180        # three minutes
    python tools/serial_capture.py COM3 soak.log 10800     # three hours

Opening the port restarts the panel, so every capture starts with a boot log.
The port is reopened if it drops (it goes away for a moment on every restart),
and each reopen is noted in the file.

Requires: pyserial (PlatformIO's own Python has it:
~/.platformio/penv/Scripts/python.exe).
"""
import sys
import time

import serial

port, out, seconds = sys.argv[1], sys.argv[2], float(sys.argv[3])
t0 = time.time()
end = t0 + seconds
opens = 0
lines = 0
with open(out, 'w', encoding='utf-8', newline='\n') as f:
    f.write(f'# capture start {time.strftime("%Y-%m-%d %H:%M:%S")} port {port} for {seconds:.0f}s\n')
    while time.time() < end:
        try:
            s = serial.Serial(port, 115200, timeout=1)
        except (serial.SerialException, OSError):
            time.sleep(1)   # not there yet (still restarting): try again
            continue
        opens += 1
        f.write(f'# {time.time() - t0:9.1f} port opened (#{opens})\n')
        f.flush()
        buf = b''
        try:
            while time.time() < end:
                chunk = s.read(4096)
                if not chunk:
                    continue
                buf += chunk
                while b'\n' in buf:
                    line, buf = buf.split(b'\n', 1)
                    text = line.decode('utf-8', errors='replace').rstrip('\r')
                    f.write(f'{time.time() - t0:9.1f} {text}\n')
                    lines += 1
                f.flush()
        except (serial.SerialException, OSError) as e:
            f.write(f'# {time.time() - t0:9.1f} port lost: {e}\n')
            f.flush()
            time.sleep(1)
        finally:
            # A port that has already gone away (the panel restarted, or the
            # cable was pulled) can fail to close. The capture carries on and
            # reopens it, and the file says what happened.
            try:
                s.close()
            except (serial.SerialException, OSError) as e:
                f.write(f'# {time.time() - t0:9.1f} port close failed: {e}\n')
                f.flush()
    f.write(f'# capture end {time.strftime("%Y-%m-%d %H:%M:%S")} lines {lines} opens {opens}\n')
print(f'captured {lines} lines, port opened {opens} time(s)')
