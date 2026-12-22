#!/usr/bin/env python3
"""Writes manager/source/amiibo_db.h from amiiboapi.org's list (N3evin's AmiiboAPI, MIT).

    curl -s https://www.amiiboapi.org/api/amiibo/ -o amiibos.json
    python3 tools/gen_amiibo_db.py amiibos.json manager/source/amiibo_db.h

The id is head<<32 | tail; its last byte is the format (02, or 03 for the larger Kirby Air Riders figures)."""
import json
import sys


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def main(src, dst):
    figures = json.load(open(src, encoding='utf-8'))['amiibo']
    names, series = {}, {}
    for a in figures:
        fid = int(a['head'], 16) << 32 | int(a['tail'], 16)
        names[fid] = a['name']
        series.setdefault(int(a['tail'][4:6], 16), a['amiiboSeries'])
    out = ['// Amiibo names by 64-bit id (head<<32|tail), from amiiboapi.org (N3evin/AmiiboAPI, MIT).',
           '// Made by tools/gen_amiibo_db.py: run it again for newer figures.',
           '#pragma once', '#include <cstdint>', '',
           'struct AmiiboName { uint64_t id; const char* name; };',
           'static const AmiiboName kAmiiboNames[] = {']
    out += ['    {0x%016xULL, %s},' % (k, c_str(names[k])) for k in sorted(names)]
    out += ['};', 'struct AmiiboSeries { uint8_t id; const char* name; };',
            'static const AmiiboSeries kAmiiboSeries[] = {']
    out += ['    {0x%02x, %s},' % (k, c_str(series[k])) for k in sorted(series)]
    out += ['};', '']
    open(dst, 'w', encoding='utf-8').write('\n'.join(out))
    print('%d figures, %d series -> %s' % (len(names), len(series), dst))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
