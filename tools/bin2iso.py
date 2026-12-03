"""Raw CD data track (2352-byte sectors) to a 2048-byte ISO: python tools/bin2iso.py track.bin out.iso
The mode is read from each sector header (mode 1: data at 16; mode 2 form 1: data at 24)."""
import sys
src, dst = sys.argv[1], sys.argv[2]
with open(src, 'rb') as f, open(dst, 'wb') as o:
    while (s := f.read(2352)):
        if len(s) < 2352: break
        o.write(s[16:2064] if s[15] == 1 else s[24:2072])
