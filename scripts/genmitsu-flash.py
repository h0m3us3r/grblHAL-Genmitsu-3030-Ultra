#!/usr/bin/env python3
"""Update grblHAL on a Genmitsu 3030-PROVer Ultra over USB - no SD card, Controller or programmer needed.

Works on Windows, macOS and Linux; needs Python 3 and pyserial (pip install pyserial).

  1. Press (trip) the machine's E-stop - grblHAL only accepts $BL then.
  2. python3 genmitsu-flash.py firmware.bin            (port is auto-detected; or add --port COM5 / /dev/ttyUSB0)
  3. When it says "done", release the E-stop and reset/reconnect your sender. Your settings are kept.

What it does: sends $BL (grblHAL hands the MCU to the chip's built-in ROM serial bootloader), then erases and writes
only the application area (0x08006800 onwards), verifies it by reading it back, and starts it. SainSmart's SD-card
bootloader (0x08000000-0x080067FF) and grblHAL's settings page (0x0803F000) are never touched, so the SD-card method
always remains as a fallback.

Only works when grblHAL (this firmware) is already installed - the first install from stock uses the SD card.
"""
import argparse, struct, sys, time

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    sys.exit('pyserial is missing: pip install pyserial')

APP_BASE = 0x08006800
APP_LIMIT = 0x0803F000          # grblHAL settings page - never written
PAGE = 2048
ACK, NACK = 0x79, 0x1F


def find_port():
    ports = [p for p in serial.tools.list_ports.comports() if (p.vid, p.pid) == (0x1A86, 0x7523)]
    if len(ports) == 1:
        return ports[0].device
    if not ports:
        sys.exit('No CH340 USB serial port found - is the machine connected? Use --port to specify it.')
    sys.exit('Several CH340 ports found (%s) - pick one with --port.' % ', '.join(p.device for p in ports))


def check_image(data):
    if len(data) < 1024:
        sys.exit('This does not look like a firmware.bin for this board: only %d bytes.' % len(data))
    sp, reset = struct.unpack_from('<II', data, 0)
    end = APP_BASE + len(data)
    problems = []
    if sp & 0x2FFE0000 != 0x20000000:
        problems.append('initial stack pointer 0x%08x is not in RAM' % sp)
    if not (APP_BASE < (reset & ~1) < end) or not reset & 1:
        problems.append('reset vector 0x%08x is not a Thumb address inside the image' % reset)
    if end > APP_LIMIT:
        problems.append('image too large (ends at 0x%08x, limit 0x%08x)' % (end, APP_LIMIT))
    if problems:
        sys.exit('This does not look like a firmware.bin for this board: ' + '; '.join(problems))


class RomBootloader:
    def __init__(self, ser):
        self.s = ser

    def _ack(self, what, timeout=2.0):
        self.s.timeout = timeout
        r = self.s.read(1)
        if not r or r[0] != ACK:
            raise IOError('%s: expected ACK, got %s' % (what, r.hex() if r else 'nothing'))

    def _cmd(self, c):
        self.s.write(bytes([c, c ^ 0xFF]))
        self._ack('command 0x%02x' % c)

    def _addr(self, a):
        b = struct.pack('>I', a)
        self.s.write(b + bytes([b[0] ^ b[1] ^ b[2] ^ b[3]]))
        self._ack('address 0x%08x' % a)

    def sync(self):
        self.s.reset_input_buffer()
        self.s.write(b'\x7f')
        self.s.timeout = 1.0
        r = self.s.read(1)
        if not r or r[0] not in (ACK, NACK):
            raise IOError('no answer from the ROM bootloader (got %s)' % (r.hex() if r else 'nothing'))

    def get_commands(self):
        self._cmd(0x00)
        n = self.s.read(1)[0]
        data = self.s.read(n + 1)
        self._ack('GET')
        return data[0], set(data[1:])

    def erase_pages(self, pages, extended):
        if extended:
            self._cmd(0x44)
            payload = struct.pack('>H', len(pages) - 1) + b''.join(struct.pack('>H', p) for p in pages)
        else:
            self._cmd(0x43)
            payload = bytes([len(pages) - 1] + pages)
        chk = 0
        for b in payload:
            chk ^= b
        self.s.write(payload + bytes([chk]))
        self._ack('erase', timeout=5.0 + 0.1 * len(pages))

    def write(self, addr, chunk):
        self._cmd(0x31)
        self._addr(addr)
        payload = bytes([len(chunk) - 1]) + chunk
        chk = 0
        for b in payload:
            chk ^= b
        self.s.write(payload + bytes([chk]))
        self._ack('write 0x%08x' % addr)

    def read(self, addr, n):
        self._cmd(0x11)
        self._addr(addr)
        self.s.write(bytes([n - 1, (n - 1) ^ 0xFF]))
        self._ack('read length')
        self.s.timeout = 2.0
        d = self.s.read(n)
        if len(d) != n:
            raise IOError('read 0x%08x: short read' % addr)
        return d

    def go(self, addr):
        self._cmd(0x21)
        self._addr(addr)


def enter_bootloader(port):
    s = serial.Serial(port, 115200, timeout=0.2, dsrdtr=False, rtscts=False)
    s.dtr = False
    s.rts = False
    time.sleep(0.3)
    s.reset_input_buffer()
    s.write(b'\r\n$BL\r\n')
    reply = b''
    t0 = time.time()
    while time.time() - t0 < 1.5 and b'ROM bootloader' not in reply and b'refused' not in reply and b'error' not in reply:
        reply += s.read(256)
    text = reply.decode(errors='replace')
    if 'refused' in text:
        s.close()
        sys.exit('grblHAL refused: press (trip) the E-stop first, then run this again.')
    if 'ROM bootloader' not in text:
        s.close()
        sys.exit('No "$BL" answer from grblHAL (got: %r).\n'
                 'Is this firmware installed and the right port selected? For the first install use the SD card.'
                 % text.strip()[:200])
    # Switch to the bootloader's 8E1 framing now, while grblHAL still owns the line (it waits 1 s before handing over),
    # so the port reconfiguration glitch cannot confuse the ROM's baud-rate detection.
    s.parity = serial.PARITY_EVEN
    time.sleep(1.5)
    return s


def main():
    ap = argparse.ArgumentParser(description='Flash firmware.bin over USB (grblHAL $BL + ROM bootloader).')
    ap.add_argument('firmware', help='firmware.bin from the release page (or build/firmware.bin)')
    ap.add_argument('--port', help='serial port (default: auto-detect the CH340)')
    ap.add_argument('--in-bootloader', action='store_true', help='MCU is already in the ROM bootloader (skip $BL)')
    a = ap.parse_args()

    data = open(a.firmware, 'rb').read()
    check_image(data)
    data += b'\xff' * (-len(data) % 4)
    port = a.port or find_port()
    print('Firmware: %s, %d bytes -> 0x%08x..0x%08x' % (a.firmware, len(data), APP_BASE, APP_BASE + len(data)))
    print('Port:     %s' % port)

    if a.in_bootloader:
        s = serial.Serial(port, 115200, parity=serial.PARITY_EVEN, timeout=1.0, dsrdtr=False, rtscts=False)
    else:
        print('Asking grblHAL to enter the ROM bootloader ($BL)...')
        s = enter_bootloader(port)

    bl = RomBootloader(s)
    try:
        bl.sync()
        version, cmds = bl.get_commands()
        print('ROM bootloader v%d.%d found.' % (version >> 4, version & 0xF))
        first = (APP_BASE - 0x08000000) // PAGE
        last = (APP_BASE + len(data) - 1 - 0x08000000) // PAGE
        pages = list(range(first, last + 1))
        print('Erasing %d pages (0x%08x..0x%08x)...' % (len(pages), 0x08000000 + first * PAGE, 0x08000000 + (last + 1) * PAGE - 1))
        bl.erase_pages(pages, extended=0x44 in cmds and 0x43 not in cmds)
        for off in range(0, len(data), 256):
            bl.write(APP_BASE + off, data[off:off + 256])
            print('\rWriting  %3d%%' % ((off + 256) * 100 // len(data) if off + 256 < len(data) else 100), end='', flush=True)
        print()
        for off in range(0, len(data), 256):
            chunk = data[off:off + 256]
            if bl.read(APP_BASE + off, len(chunk)) != chunk:
                raise IOError('verify failed at 0x%08x' % (APP_BASE + off))
            print('\rVerifying %3d%%' % ((off + 256) * 100 // len(data) if off + 256 < len(data) else 100), end='', flush=True)
        print()
        bl.go(APP_BASE)
    except IOError as e:
        s.close()
        sys.exit('FAILED: %s\nThe board is in the ROM bootloader or has a partial image. Run this again with '
                 '--in-bootloader, or power-cycle and use the SD card (the SD bootloader is untouched).' % e)
    s.close()
    print('Done - grblHAL is starting. Release the E-stop and reset/reconnect your sender.')


if __name__ == '__main__':
    main()
