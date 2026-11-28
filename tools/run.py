#!/usr/bin/env python3
"""Headless test runner: drives the ROM in the libretro mGBA core (the one
RetroArch ships; it has its own BIOS replacement, so no BIOS file).

  run.py ROM FRAMES [--shot F,F,...] [--out DIR] [--press F:BUTTONS:LEN ...]
         [--watch SYMBOL] [--every N] [--dump SYMBOL:N] [--wav FILE] [--gf]

BUTTONS: letters from A B s(select) S(start) U D L R l r, e.g. 'R' or 'AR'.
Screenshots are PNG (2x). SYMBOL is looked up in the ELF next to the ROM;
--watch prints
its first 8 halfwords every N frames, --dump N halfwords at the end (IWRAM
works too when the core passes its memory map). With
--gf the --press frames count game frames (diag[7]) and the title screen
is passed with Start by itself (diag[0] == 0x5454).
"""
import ctypes as C, os, struct, subprocess, sys, zlib

CORE = os.environ.get('GBA_CORE', '/Applications/RetroArch.app/Contents/Frameworks/'
                      'mgba.libretro.framework/mgba.libretro')
KEYS = {'B': 0, 's': 2, 'S': 3, 'U': 4, 'D': 5, 'L': 6, 'R': 7, 'A': 8, 'l': 10, 'r': 11}
EWRAM = 0x02000000


def png(path, w, h, rows, scale=2):
    raw = bytearray()
    for row in rows:
        line = bytearray()
        for i in range(w):
            line += row[i * 3:i * 3 + 3] * scale
        for _ in range(scale):
            raw += b'\0' + line
    def chunk(t, d):
        c = t + d
        return struct.pack('>I', len(d)) + c + struct.pack('>I', zlib.crc32(c) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w * scale, h * scale, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(bytes(raw), 6)) + chunk(b'IEND', b''))


def symbols(rom):
    elf = os.path.splitext(rom)[0] + '.elf'
    out = subprocess.run(['arm-none-eabi-nm', elf], check=True, capture_output=True, text=True).stdout
    syms = {}
    for line in out.splitlines():
        p = line.split()
        if len(p) == 3:
            syms[p[2]] = int(p[0], 16)
    return syms


def main():
    args = sys.argv[1:]
    rom, frames = args[0], int(args[1])
    shots, out, presses, watch, every, dumps, wav, gf = set(), '.', [], None, 60, [], None, False
    i = 2
    while i < len(args):
        a = args[i]
        if a == '--shot': shots = {int(x) for x in args[i + 1].split(',')}; i += 2
        elif a == '--out': out = args[i + 1]; i += 2
        elif a == '--press':
            f, b, n = args[i + 1].split(':'); presses.append((int(f), b, int(n))); i += 2
        elif a == '--watch': watch = args[i + 1]; i += 2
        elif a == '--every': every = int(args[i + 1]); i += 2
        elif a == '--dump': dumps.append(args[i + 1]); i += 2
        elif a == '--wav': wav = args[i + 1]; i += 2
        elif a == '--gf': gf = True; i += 1
        else: raise SystemExit('unknown arg ' + a)
    os.makedirs(out, exist_ok=True)
    syms = symbols(rom)
    lib = C.CDLL(CORE)
    ENV = C.CFUNCTYPE(C.c_bool, C.c_uint, C.c_void_p)
    VIDEO = C.CFUNCTYPE(None, C.c_void_p, C.c_uint, C.c_uint, C.c_size_t)
    AUDIO = C.CFUNCTYPE(None, C.c_int16, C.c_int16)
    BATCH = C.CFUNCTYPE(C.c_size_t, C.POINTER(C.c_int16), C.c_size_t)
    POLL = C.CFUNCTYPE(None)
    INPUT = C.CFUNCTYPE(C.c_int16, C.c_uint, C.c_uint, C.c_uint, C.c_uint)
    st = {'pixel': 0, 'frame': 0, 'buttons': set(), 'samples': 0, 'peak': 0}
    sysdir = C.create_string_buffer(os.path.dirname(os.path.abspath(rom)).encode())
    pcm = bytearray()

    class Desc(C.Structure):
        _fields_ = [('flags', C.c_uint64), ('ptr', C.c_void_p), ('offset', C.c_size_t), ('start', C.c_size_t),
                    ('select', C.c_size_t), ('disconnect', C.c_size_t), ('len', C.c_size_t), ('space', C.c_char_p)]

    class Map(C.Structure):
        _fields_ = [('desc', C.POINTER(Desc)), ('n', C.c_uint)]
    regions = []

    @ENV
    def env(cmd, data):
        if cmd == 36:   # SET_MEMORY_MAPS: where IWRAM, EWRAM etc. live
            m = C.cast(data, C.POINTER(Map))[0]
            for k in range(m.n):
                d = m.desc[k]
                if d.ptr and d.len:
                    regions.append((d.start, d.len, d.ptr + d.offset))
            return True
        if cmd == 10: st['pixel'] = C.cast(data, C.POINTER(C.c_int))[0]; return True
        if cmd == 3: C.cast(data, C.POINTER(C.c_bool))[0] = True; return True
        if cmd in (9, 31): C.cast(data, C.POINTER(C.c_char_p))[0] = C.cast(sysdir, C.c_char_p); return True
        return False

    @VIDEO
    def video(data, w, h, pitch):
        if not data or st['frame'] not in shots: return
        raw = C.string_at(data, pitch * h)
        rows = []
        for y in range(h):
            line = bytearray()
            if st['pixel'] == 2:
                for x in range(w):
                    a = raw[y * pitch + x * 2] | raw[y * pitch + x * 2 + 1] << 8
                    line += bytes(((a >> 11 & 31) * 255 // 31, (a >> 5 & 63) * 255 // 63, (a & 31) * 255 // 31))
            elif st['pixel'] == 1:
                for x in range(w):
                    p = raw[y * pitch + x * 4:y * pitch + x * 4 + 4]
                    line += bytes((p[2], p[1], p[0]))
            else:
                for x in range(w):
                    a = raw[y * pitch + x * 2] | raw[y * pitch + x * 2 + 1] << 8
                    line += bytes(((a >> 10 & 31) * 255 // 31, (a >> 5 & 31) * 255 // 31, (a & 31) * 255 // 31))
            rows.append(line)
        png(os.path.join(out, f'frame-{st["frame"]:05d}.png'), w, h, rows)

    @AUDIO
    def one(l, r): pass

    @BATCH
    def batch(data, n):
        if wav:
            pcm.extend(C.string_at(data, n * 4))
            arr = C.cast(data, C.POINTER(C.c_int16 * (n * 2))).contents
            st['peak'] = max(st['peak'], max(abs(v) for v in arr) if n else 0)
        st['samples'] += n
        return n

    @POLL
    def poll(): pass

    @INPUT
    def inp(port, device, index, key):
        return int(port == 0 and device == 1 and key in st['buttons'])

    for name, cb in [('environment', env), ('video_refresh', video), ('audio_sample', one),
                     ('audio_sample_batch', batch), ('input_poll', poll), ('input_state', inp)]:
        getattr(lib, 'retro_set_' + name)(cb)
    lib.retro_init()

    class Game(C.Structure):
        _fields_ = [('path', C.c_char_p), ('data', C.c_void_p), ('size', C.c_size_t), ('meta', C.c_char_p)]
    blob = open(rom, 'rb').read()
    buf = C.create_string_buffer(blob)
    game = Game(None, C.cast(buf, C.c_void_p), len(blob), None)
    lib.retro_load_game.argtypes = [C.POINTER(Game)]
    lib.retro_load_game.restype = C.c_bool
    assert lib.retro_load_game(C.byref(game))

    class Timing(C.Structure):
        _fields_ = [('fps', C.c_double), ('rate', C.c_double)]

    class Geometry(C.Structure):
        _fields_ = [('bw', C.c_uint), ('bh', C.c_uint), ('mw', C.c_uint), ('mh', C.c_uint), ('aspect', C.c_float)]

    class AV(C.Structure):
        _fields_ = [('geometry', Geometry), ('timing', Timing)]
    av = AV()
    lib.retro_get_system_av_info(C.byref(av))
    lib.retro_get_memory_data.restype = C.c_void_p
    ram = lib.retro_get_memory_data(2)

    def at(name):
        a = syms[name]
        for start, n, ptr in regions:
            if start <= a < start + n:
                return ptr + a - start
        assert EWRAM <= a < EWRAM + 0x40000, f'{name} is not in mapped memory ({a:08x})'
        return ram + a - EWRAM

    def words(name, n=8):
        return struct.unpack('<%dh' % n, C.string_at(at(name), 2 * n))
    gaddr = at('diag') if gf else None
    for f in range(frames):
        st['frame'] = f
        st['buttons'] = set()
        t = f
        if gaddr is not None:
            magic, t = struct.unpack('<hxxxxxxxxxxxxh', C.string_at(gaddr, 16))
            t = t + 1 if magic == 0x5252 else -1
            if magic == 0x5454:
                st['buttons'] = {KEYS['S']} if f & 4 else set()
        for pf, b, n in presses:
            if pf <= t < pf + n:
                st['buttons'] |= {KEYS[ch] for ch in b}
        lib.retro_run()
        if watch and f % every == 0:
            print(f, words(watch))
    if watch:
        print('end', words(watch))
    for d in dumps:
        name, n = d.split(':')
        print(name, words(name, int(n)))
    if wav:
        import wave
        w = wave.open(wav, 'wb')
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(int(av.timing.rate))
        w.writeframes(bytes(pcm))
        w.close()
        print('audio', st['samples'], 'samples at', av.timing.rate, 'Hz, peak', st['peak'])
    lib.retro_unload_game()
    lib.retro_deinit()


if __name__ == '__main__':
    main()
