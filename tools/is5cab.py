"""Lists or extracts an InstallShield 5 cabinet whose header is inside the .cab (single volume, as on the
Super Taxi Driver European re-release).

Usage: python tools/is5cab.py data1.cab            list
       python tools/is5cab.py data1.cab outdir     extract (keeps the directories of the cabinet)

Format (as read by unshield): a 20-byte common header ('ISc(', version, volume info, descriptor offset, size);
the cabinet descriptor holds the file table offset and the directory and file counts; the file table is
directory_count + file_count offsets (relative to the table) to directory names and file descriptors.
Compressed files are a run of chunks, each a 16-bit length then raw deflate data."""
import pathlib
import struct
import sys
import zlib

FILE_SPLIT, FILE_OBFUSCATED, FILE_COMPRESSED, FILE_INVALID = 1, 2, 4, 8


def u32(d, p): return struct.unpack_from('<I', d, p)[0]
def u16(d, p): return struct.unpack_from('<H', d, p)[0]
def cstr(d, p): return d[p:d.index(b'\0', p)].decode('latin1')


def entries(d):
    assert d[:4] == b'ISc(', 'not an InstallShield cabinet'
    desc = u32(d, 12)
    table = desc + u32(d, desc + 0xc)
    ndirs, nfiles = u32(d, desc + 0x1c), u32(d, desc + 0x28)
    offs = struct.unpack_from('<%dI' % (ndirs + nfiles), d, table)
    dirs = [cstr(d, table + o) for o in offs[:ndirs]]
    for i in range(nfiles):
        p = table + offs[ndirs + i]
        name_off, dir_index, flags, size, csize = struct.unpack_from('<IIHII', d, p)
        data_off = u32(d, p + 18 + 0x14)
        if flags & FILE_INVALID or not name_off: continue
        yield dirs[dir_index], cstr(d, table + name_off), flags, size, csize, data_off


def unpack(d, flags, size, csize, off):
    assert not flags & (FILE_SPLIT | FILE_OBFUSCATED), 'split or obfuscated files are not supported'
    raw = d[off:off + csize]
    if not flags & FILE_COMPRESSED: return raw
    out, p = bytearray(), 0
    while p < len(raw) and len(out) < size:
        n = u16(raw, p); p += 2
        out += zlib.decompressobj(-15).decompress(raw[p:p + n]); p += n
    assert len(out) == size, 'size mismatch'
    return bytes(out)


def extract(cab, out):
    """unpacks every file of the cabinet into the folder out"""
    d = pathlib.Path(cab).read_bytes()
    for folder, name, flags, size, csize, off in entries(d):
        dst = pathlib.Path(out) / pathlib.PureWindowsPath((folder + '\\' + name).lstrip('\\'))
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(unpack(d, flags, size, csize, off))


def main():
    if len(sys.argv) > 2:
        extract(sys.argv[1], sys.argv[2])
        return
    d = pathlib.Path(sys.argv[1]).read_bytes()
    for folder, name, flags, size, csize, off in entries(d):
        print('%10d %10d %02x %s' % (size, csize, flags, (folder + '\\' + name).lstrip('\\')))


if __name__ == '__main__':
    main()
