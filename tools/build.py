"""Builds the playable game folder from the original discs.

Usage: python tools/build.py [--out game]

Needs, in source/ (as downloaded):
  Super-Taxi-Driver_Win_IT_CD.zip                 the Italian CD of 1999: the game, and the music as CD audio
  Super-Taxi-Driver_Win_EN-FR-ES-NL_re-release.zip the European re-release of 2000 (Aludra): the languages
and 7-Zip (C:\\Program Files\\7-Zip\\7z.exe) and ffmpeg (on PATH).

Steps (each skipped when its result is already there; unpacked discs are kept in extracted/):
  1. unpack the discs: zip -> raw data track -> ISO -> files; the re-release's per-language InstallShield cabinets
     (taxiprog/lang*/stdriver/data1.cab) -> extracted/eu_<lang>
  2. <out>/: the game files of the Italian CD (STDriver.exe, 3D, DATA, PICS, SAMPLES) and a default Data/Options.cfg.
     The player's Options.cfg and HighScore.scr are never overwritten.
  3. <out>/music/track02..06.ogg: the CD audio tracks (the 2 s pregap dropped), played by our ddraw.dll
  4. <out>/lang/<code>/: what a language takes from the re-release (see wrapper/src/lang.c): Messages.txt (the
     texts), the voices (radio, passengers, intro), and the pictures and textures with writing that differ from the
     English ones. The art of 1999 stays (the re-release has it at half the resolution).
build.bat then adds ddraw.dll, d3drm.dll and SuperTaxiRevived.ini.
"""
import argparse
import hashlib
import io
import pathlib
import shutil
import struct
import subprocess
import sys
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / 'source'
EXT = ROOT / 'extracted'
SEVENZIP = pathlib.Path(r'C:\Program Files\7-Zip\7z.exe')
sys.path.insert(0, str(ROOT / 'tools'))

IT_ZIP = 'Super-Taxi-Driver_Win_IT_CD.zip'
EU_ZIP = 'Super-Taxi-Driver_Win_EN-FR-ES-NL_re-release.zip'
# our language code -> the re-release's folder name
LANGS = {'en': 'eng', 'es': 'esp', 'fr': 'frz', 'de': 'ger', 'nl': 'nl'}
GAME_PARTS = ['STDriver.exe', '3D', 'DATA', 'PICS', 'SAMPLES']
PLAYER_FILES = {'data/options.cfg', 'data/highscore.scr'}
# Data/Options.cfg as the Italian installer writes it (lights, filter, 3D hardware on; volumes; keys)
OPTIONS_CFG = bytes.fromhex(
    '01000000080000000100000001000000010000000100000000000000480000005000000'
    '04b0000004d0000001d000000360000001c0000000a0000000a0000000000803f03000000')


def log(msg):
    print(msg, flush=True)


def run(*args):
    subprocess.run([str(a) for a in args], check=True, stdout=subprocess.DEVNULL)


def raw_to_iso(src, dst):
    """2352-byte sectors -> 2048 (mode 1: data at 16; mode 2 form 1: at 24)"""
    with open(src, 'rb') as f, open(dst, 'wb') as o:
        while (s := f.read(2352)) and len(s) == 2352:
            o.write(s[16:2064] if s[15] == 1 else s[24:2072])


def unpack():
    zips = EXT / 'zips'
    for name, sub in ((IT_ZIP, 'it'), (EU_ZIP, 'eu')):
        if not (zips / sub).exists():
            log(f'unzip {name}')
            with zipfile.ZipFile(SRC / name) as z:
                z.extractall(zips / sub)
    it_bins = sorted((zips / 'it').rglob('*Track 1).bin'))
    eu_bins = sorted((zips / 'eu').rglob('*.bin'))
    for bins, sub in ((it_bins, 'it'), (eu_bins, 'eu')):
        iso, out = EXT / f'{sub}.iso', EXT / sub
        if not iso.exists():
            log(f'{bins[0].name} -> {iso.name}')
            raw_to_iso(bins[0], iso)
        if not out.exists():
            log(f'{iso.name} -> {out.name}/')
            run(SEVENZIP, 'x', '-y', f'-o{out}', iso)
    import is5cab
    for code, name in LANGS.items():
        out = EXT / f'eu_{name}'
        if not out.exists():
            cab = next((EXT / 'eu' / 'taxiprog').glob(f'lang{name}/stdriver/data1.cab'))
            log(f'{cab.relative_to(EXT)} -> {out.name}/')
            is5cab.extract(cab, out)


def copy_tree(src, dst):
    """copies src into dst; True if anything was written"""
    wrote = False
    for f in [src] if src.is_file() else src.rglob('*'):
        if f.is_dir():
            continue
        rel = f.relative_to(src.parent)
        t = dst / rel
        if rel.as_posix().lower() in PLAYER_FILES and t.exists():
            continue
        if t.exists() and t.stat().st_size == f.stat().st_size and t.read_bytes() == f.read_bytes():
            continue
        t.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(f, t)
        wrote = True
    return wrote


def find(root, rel):
    """case-insensitive path lookup"""
    p = root
    for part in pathlib.PurePosixPath(rel).parts:
        m = [x for x in p.iterdir() if x.name.lower() == part.lower()] if p.is_dir() else []
        if not m:
            return None
        p = m[0]
    return p


def build_game(out):
    it = EXT / 'it'
    for part in GAME_PARTS:
        if copy_tree(find(it, part), out):
            log(f'{out.name}/{part}')
    cfg = out / 'DATA' / 'Options.cfg'
    if not cfg.exists():
        cfg.write_bytes(OPTIONS_CFG)


def build_music(out):
    music = out / 'music'
    music.mkdir(exist_ok=True)
    for n in range(2, 7):
        ogg = music / f'track{n:02d}.ogg'
        if ogg.exists():
            continue
        src = next((EXT / 'zips' / 'it').rglob(f'*(Track {n}).bin'))
        log(f'{src.name} -> music/{ogg.name}')
        run('ffmpeg', '-y', '-loglevel', 'error', '-f', 's16le', '-ar', '44100', '-ac', '2', '-i', src,
            '-ss', '2', '-c:a', 'libvorbis', '-q:a', '6', ogg)


def md5(p):
    return hashlib.md5(p.read_bytes()).hexdigest()


def wav_chunks(d):
    i, out = 12, {}
    while i + 8 <= len(d):
        cid, n = d[i:i + 4], struct.unpack_from('<I', d, i + 4)[0]
        out.setdefault(cid, d[i + 8:i + 8 + n])
        i += 8 + n + (n & 1)
    return out


def wav_is_pcm(p):
    fmt = wav_chunks(p.read_bytes()).get(b'fmt ')
    return fmt is not None and struct.unpack_from('<H', fmt)[0] == 1


def canonical_wav(d):
    """The 1999 exe reads a fixed 44-byte header (data size at 40): 'fmt ' of 16 bytes, then 'data'. Some voices
    of the re-release have an 18-byte 'fmt ' (cbSize): the game took a huge size and crashed."""
    c = wav_chunks(d)
    fmt, data = c[b'fmt '][:16], c[b'data']
    return (b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVE' + b'fmt ' + struct.pack('<I', 16) + fmt +
            b'data' + struct.pack('<I', len(data)) + data)


def lang_files(eu):
    """(path in the game, file in the re-release, kind) for one language"""
    files = []
    # the voices: the radio, the intro and the passengers (the Italian ones are Italian)
    for f in sorted((eu / 'SAMPLES').iterdir()):
        n = f.stem.lower()
        if n.startswith('comm') or n in ('king', 'presents', 'supertax'):
            files.append((f'SAMPLES/{f.name}', f, 'voice'))
    for f in sorted(find(eu, '3D/HUMAN').rglob('*')):
        if f.suffix.lower() == '.wav':
            files.append((f.relative_to(eu).as_posix(), f, 'voice'))
    # writing: what differs between the languages of the re-release
    for rel in ('PICS/Access.bmp', 'PICS/Access5.bmp', 'PICS/LoadProg.bmp', 'PICS/Font2.bmp',
                '3D/BACK/ACCESS/cabside.bmp', '3D/BACK/CITY1/storesd.bmp', '3D/BACK/INTRO/king2.bmp'):
        files.append((rel, find(eu, rel), 'writing'))
    files.append(('PICS/Loading.bmp', find(eu, 'PICS/loading.jpg'), 'writing'))
    return files


def build_langs(out):
    from PIL import Image
    it, en = EXT / 'it', EXT / f'eu_{LANGS["en"]}'
    for code, name in LANGS.items():
        eu = EXT / f'eu_{name}'
        dst = out / 'lang' / code
        n = 0
        for rel, src, kind in lang_files(eu):
            if src is None:
                continue
            mine = find(it, rel)
            if kind == 'voice':
                if mine is not None and md5(mine) == md5(src):
                    continue             # the same recording in 1999
                if not wav_is_pcm(src):
                    log(f'  {code}: {rel} is not PCM, left out')
                    continue
            else:
                english = find(en, src.relative_to(eu).as_posix())
                if english is not None and md5(english) == md5(src):
                    continue             # as in English: the Italian CD has it in English, at full quality
            t = dst / rel
            t.parent.mkdir(parents=True, exist_ok=True)
            if src.suffix.lower() == '.jpg':
                buf = io.BytesIO()
                Image.open(src).convert('RGB').save(buf, 'BMP')
                data = buf.getvalue()
            elif src.suffix.lower() == '.wav':
                data = canonical_wav(src.read_bytes())
            else:
                data = src.read_bytes()
            if not t.exists() or t.read_bytes() != data:
                t.write_bytes(data)
            n += 1
        msg = find(eu, 'DATA/Messages.txt')
        (dst / 'Messages.txt').write_bytes(msg.read_bytes())
        log(f'lang/{code}: Messages.txt and {n} files')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--out', default='game', help='the game folder to build (default game)')
    out = ROOT / ap.parse_args().out
    unpack()
    out.mkdir(parents=True, exist_ok=True)
    build_game(out)
    build_music(out)
    build_langs(out)
    log(f'done: {out}. Run build.bat to add ddraw.dll, d3drm.dll and the ini.')


if __name__ == '__main__':
    main()
