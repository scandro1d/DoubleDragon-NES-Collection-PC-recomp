"""Packs the release zip (source + builder.exe + the box art, no ROM and nothing derived from it).
usage: python tools/make_release.py [version]   -> ../DoubleDragonNESCollection-v<version>.zip"""
import os
import sys
import zipfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
VERSION = sys.argv[1] if len(sys.argv) > 1 else '1.1'
TOP = 'DoubleDragonNESCollection'
OUT = os.path.join(os.path.dirname(ROOT), 'DoubleDragonNESCollection-v%s.zip' % VERSION)

FILES = ['builder.exe', 'README.md', '.gitignore', '.gitattributes',
         'double dragon 1.png', 'double dragon 2.png', 'double dragon iii.png', 'logo.png',
         'Double Dragon SFX (29).wav', 'build.bat', 'CMakeLists.txt',
         'third_party/SDL2/lib/x64/SDL2.dll', 'third_party/SDL2/lib/x64/SDL2.lib',
         'third_party/SDL2/lib/x64/SDL2main.lib', 'third_party/SDL2/COPYING.txt', 'third_party/SDL2/README-SDL.txt']
DIRS = ['config', 'res', 'src', 'tools', 'extras', 'docs', 'third_party/SDL2/include']
SKIP_EXT = ('.pyc', '.obj', '.res', '.exe', '.nes', '.ini', '.state')


def main():
    entries = set(FILES)
    for d in DIRS:
        for dp, dn, fn in os.walk(os.path.join(ROOT, d)):
            dn[:] = [x for x in dn if x != '__pycache__']
            for f in fn:
                if not f.endswith(SKIP_EXT):
                    entries.add(os.path.relpath(os.path.join(dp, f), ROOT).replace(os.sep, '/'))
    for e in entries:
        if not os.path.isfile(os.path.join(ROOT, e)):
            sys.exit('missing: ' + e)
    with zipfile.ZipFile(OUT, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for e in sorted(entries):
            z.write(os.path.join(ROOT, e), TOP + '/' + e)
    names = zipfile.ZipFile(OUT).namelist()
    print('%s: %d files, %d KB' % (OUT, len(names), os.path.getsize(OUT) // 1024))
    bad = [n for n in names if n.endswith(('.nes', '.ini', '.state')) or '/gen/' in n or '/build/' in n or 'roms.txt' in n]
    if bad:
        sys.exit('ROM-derived or personal files in the zip: %s' % bad)


if __name__ == '__main__':
    main()
