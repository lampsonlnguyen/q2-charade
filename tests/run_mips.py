#!/usr/bin/env python3
"""Runs the built Q2 program itself on an emulated MIPS CPU (needs unicorn), with a stand-in for
the few system calls it makes: a framebuffer, a card folder, a clock and a script of input.

    run_mips.py dist/.charade [picture.png]"""
import errno, os, struct, sys, tempfile
from unicorn import Uc, UC_ARCH_MIPS, UC_MODE_32, UC_MODE_LITTLE_ENDIAN, UC_HOOK_CODE
from unicorn import mips_const as M

APP, CARD = '/mnt/mmc/.charade', tempfile.mkdtemp()
FB, STACK, STRIDE = 0x50000000, 0x7f000000, 320 * 4
elf = open(os.path.join(sys.argv[1], 'q2-charade'), 'rb').read()
os.makedirs(CARD + '/userdata/decks')
open(CARD + '/userdata/decks/b.txt', 'w').write('# Second\nTwo\n')
open(CARD + '/userdata/decks/a.txt', 'w', encoding='utf-8').write('# Nhà Mình\nBà Ngoại\nUncle Bob\n')
open(CARD + '/userdata/decks/notes.md', 'w').write('no\n')
open(CARD + '/q2-charade', 'w').close()


CONFIG = b'[SYSTEM]\nLIGHT=1\n' + b'; long\n' * 900 + b'[IPOD]\r\nLIGHT=0\r\n[Q2POD]\nWHEELSENSITIVITY=50\n'


class Run:
    def __init__(self, script, uid=0, cues=None, child=False):
        """script: (ms to wait, message) pairs. cues: be the buzzer's helper, sent these.
        child: be the fork that becomes it."""
        self.child, self.execed = child, None
        self.uid, self.cues, self.sent, self.clicks, self.steps = uid, cues, b'', 0, []
        self.now, self.script, self.files, self.next_fd = 1000, list(script), {}, 10
        self.at, self.pans, self.frames, self.code, self.log = self.now, 0, [], None, []
        uc = self.uc = Uc(UC_ARCH_MIPS, UC_MODE_32 | UC_MODE_LITTLE_ENDIAN)
        phoff, = struct.unpack_from('<I', elf, 28)
        entry, = struct.unpack_from('<I', elf, 24)
        size, count = struct.unpack_from('<HH', elf, 42)
        pages = set()
        for i in range(count):
            kind, off, va, _, filesz, memsz = struct.unpack_from('<6I', elf, phoff + i * size)
            if kind != 1:
                continue
            for page in range(va & ~4095, va + memsz, 4096):
                if page not in pages:
                    pages.add(page)
                    uc.mem_map(page, 4096)
            uc.mem_write(va, elf[off:off + filesz])
        uc.mem_map(FB, (STRIDE * 750 + 4095) & ~4095)
        uc.mem_map(STACK - 0x100000, 0x101000)
        if cues is not None:
            self.files.update({0: 'mcu', 1: 'cues'})
        args = [b'q2-charade'] + [b'buzzer'] * (cues is not None)
        strings = [s + b'\0' for s in args + [b'Q2_APP_DIR=' + APP.encode()]]
        at, where = STACK, []
        for s in strings:
            uc.mem_write(at, s)
            where.append(at)
            at += len(s)
        sp = STACK - 64
        uc.mem_write(sp, struct.pack(f'<{len(where) + 3}I', len(args), *where[:-1], 0, where[-1], 0))
        uc.reg_write(M.UC_MIPS_REG_29, sp)
        # Each syscall instruction is stepped over by hand.
        at = elf.find(b'\x0c\0\0\0', 0)
        while at >= 0:
            for i in range(count):
                kind, off, va, _, filesz, _, flags = struct.unpack_from('<7I', elf, phoff + i * size)
                if kind == 1 and flags & 1 and off <= at < off + filesz and (at - off) % 4 == 0:
                    uc.hook_add(UC_HOOK_CODE, self.trap, begin=va + at - off, end=va + at - off)
            at = elf.find(b'\x0c\0\0\0', at + 1)
        uc.emu_start(entry, 0)

    def text(self, at):
        out = b''
        while not out.endswith(b'\0'):
            out += bytes(self.uc.mem_read(at + len(out), 1))
        return out[:-1].decode()

    def path(self, at):
        p = self.text(at)
        return CARD + p[len(APP):] if p.startswith(APP) else p if p.startswith('/dev/') else CARD + '/outside' + p.replace('/', '_')

    def trap(self, uc, at, *_):
        r = [uc.reg_read(M.UC_MIPS_REG_2)] + [uc.reg_read(M.UC_MIPS_REG_4 + i) for i in range(4)]
        try:
            result = self.call(*r)
            bad = 0
        except OSError as e:
            result, bad = e.errno, 1
        uc.reg_write(M.UC_MIPS_REG_2, result & 0xffffffff)
        uc.reg_write(M.UC_MIPS_REG_7, bad)
        if self.code is None:
            uc.reg_write(M.UC_MIPS_REG_PC, at + 4)

    def call(self, n, a, b, c, d):
        uc = self.uc
        if n == 4246:
            self.code = a
            uc.emu_stop()
        elif n == 4005:
            p, fd = self.path(a), self.next_fd
            assert self.uid or p.startswith('/dev/'), f'{p} opened as root'
            if p == '/dev/mcu' and self.uid:
                raise OSError(errno.EACCES, '')
            if p in ('/dev/fb0', '/dev/mcu'):
                f = p[5:]
            elif b & 0x10000:
                names = ['.', '..'] + sorted(os.listdir(p), reverse=True)
                f = b''
                for name in names:
                    raw = name.encode() + b'\0'
                    step = (19 + len(raw) + 7) & ~7
                    f += (struct.pack('<QqHB', 1, 0, step, 8) + raw).ljust(step, b'\0')
                f = [f]
            elif p.endswith('_mnt_data_config.ini'):
                import io
                f = io.BytesIO(CONFIG)
            else:
                f = open(p, 'wb' if b & 3 else 'rb')
            self.files[fd] = f
            self.next_fd += 1
            return fd
        elif n == 4006:
            f = self.files.pop(a)
            if hasattr(f, 'close'):
                f.close()
        elif n == 4003:
            if self.files[a] == 'cues':
                data, self.cues = self.cues[:1], self.cues[1:]
            else:
                data = self.files[a].read(c)
            uc.mem_write(b, data)
            return len(data)
        elif n == 4004:
            return self.files[a].write(bytes(uc.mem_read(b, c)))
        elif n == 4118:
            self.files[a].flush()
        elif n == 4038:
            os.rename(self.path(a), self.path(b))
            self.log.append('save')
        elif n == 4039:
            os.mkdir(self.path(a))
        elif n == 4010:
            os.unlink(self.path(a))
        elif n == 4219:
            data, self.files[a][0] = self.files[a][0], b''
            uc.mem_write(b, data)
            return len(data)
        elif n == 4049:
            return self.uid
        elif n in (4081, 4046, 4023, 4192):
            self.steps.append(n)
            if n == 4023:
                assert self.uid == 0
                self.uid = a
        elif n == 4184:
            assert self.uid
            self.files[self.next_fd], self.files[self.next_fd + 1] = 'ours', 'cues'
            assert b & 0x80000, 'the socket would be inherited'
            uc.mem_write(d, struct.pack('<2I', self.next_fd, self.next_fd + 1))
            self.next_fd += 2
        elif n == 4002:
            assert 'socket' not in self.files.values()
            return 0 if self.child else 99
        elif n == 4063:
            assert self.child
            self.files[b] = self.files[a]
            return b
        elif n == 4011:
            self.execed = [self.text(a)] + [self.text(x) for x in struct.unpack('<3I', uc.mem_read(b, 12)) if x]
            self.code = 0
            uc.emu_stop()
        elif n == 4178:
            assert self.files[a] == 'ours'
            self.sent += bytes(uc.mem_read(b, c))
            return c
        elif n == 4166:
            pass
        elif n == 4054 and self.files[a] == 'mcu':
            data, size, timeout = struct.unpack('<3I', uc.mem_read(c, 12))
            assert b == 0x80044d76 and bytes(uc.mem_read(data, size)) == b'buzzer\0' and timeout == 300000
            self.clicks += 1
            return size
        elif n == 4054:
            if b == 0x4600:
                var = [0] * 40
                var[0], var[1], var[2], var[3], var[6], var[8] = 320, 375, 320, 750, 32, 16
                uc.mem_write(c, struct.pack('<40I', *var))
            elif b == 0x4602:
                fix = [0] * 17
                fix[5], fix[11] = STRIDE * 750, STRIDE
                uc.mem_write(c, struct.pack('<17I', *fix))
            else:
                assert b == 0x4606
                row = struct.unpack('<40I', uc.mem_read(c, 160))[5]
                self.pans += 1
                self.last = bytes(uc.mem_read(FB + row * STRIDE, STRIDE * 375))
        elif n == 4090:
            return FB
        elif n == 4183:
            assert self.uid
            self.files[self.next_fd] = 'socket'
            self.next_fd += 1
            return self.next_fd - 1
        elif n in (4169, 4091):
            return 0
        elif n == 4263:
            uc.mem_write(b, struct.pack('<2I', self.now // 1000, self.now % 1000 * 1000000))
        elif n == 4188:
            wait = c - (1 << 32) if c >> 31 else c
            assert self.script or wait >= 0, 'waits for ever'
            due = self.at + self.script[0][0] if self.script else 1 << 60
            if wait >= 0 and self.now + wait < due:
                self.now += max(wait, 1)
                return 0
            self.now = self.at = max(self.now, due)
            self.script[0] = (0, self.script[0][1])
            uc.mem_write(a + 6, struct.pack('<H', 1))
            return 1
        elif n == 4175:
            if not self.script or self.script[0][0]:
                raise OSError(errno.EAGAIN, '')
            data = self.script.pop(0)[1].encode()
            self.frames.append(getattr(self, 'last', b''))
            uc.mem_write(b, data)
            return len(data)
        else:
            raise AssertionError(f'system call {n}')
        return 0


press = lambda wait, key: [(wait, f'k d {key}'), (60, f'k u {key}')]
CENTRE, RETURN = 218, 170
# Play; down to the last built-in deck; a round to its end, one word passed; its results; home; out
script = press(100, CENTRE) + [(100, 'w -4000'), (500, 'w 84')] + press(900, CENTRE) + press(100, CENTRE)
script += press(3500, CENTRE) + [(600, 'w 90')] + press(400, CENTRE)
script += press(70000, CENTRE) + press(300, RETURN) + press(300, RETURN) + press(300, RETURN) + press(300, RETURN)
run = Run(script)
assert run.code == 0, run.code
assert 'save' in run.log and os.path.getsize(CARD + '/userdata/state') > 500
assert os.path.exists(CARD + '/outside_tmp_q2-addon.seen')
assert not os.path.exists(CARD + '/userdata/state.new')
assert run.uid == 1000 and run.steps == [4081, 4046, 4023, 4192] and 'mcu' not in run.files.values()
TICK, START, CORRECT, PASS, BUZZER = 1, 2, 3, 4, 5
assert list(run.sent) == [TICK] * 3 + [START, CORRECT, PASS] + [TICK] * 5 + [BUZZER], list(run.sent)
child = Run([], child=True)
assert child.execed == [APP + '/q2-charade', APP + '/q2-charade', 'buzzer'] and child.uid == 1000
assert child.files[0] == 'mcu' and child.files[1] == 'cues'
helper = Run([], uid=1000, cues=run.sent)
assert helper.code == 0 and helper.clicks == 3 + 3 + 2 + 1 + 5 + 8, helper.clicks
assert 'fb' not in helper.files.values() and 'ours' not in helper.files.values()
again = Run(press(100, RETURN), uid=1000)  # started without root: silent, and it still plays
assert again.code == 0 and again.uid == 1000 and not again.sent
print(f'The Q2 program ran: {run.pans} frames, saved and started again')
if len(sys.argv) > 2:
    from PIL import Image
    shots = [f for i, f in enumerate(run.frames) if f and f != run.frames[i - 1]]
    sheet = Image.new('RGB', (4 * 385, (len(shots) + 3) // 4 * 330))
    for i, f in enumerate(shots):
        im = Image.frombytes('RGB', (320, 375), f, 'raw', 'BGRX').transpose(Image.ROTATE_90)
        sheet.paste(im, (i % 4 * 385, i // 4 * 330))
    sheet.save(sys.argv[2])
