#!/usr/bin/env python3
"""Writes common/amiibo_compat.h (which amiibo each Switch / Switch 2 game reads) from amiiboapi.org.

    curl -s 'https://www.amiiboapi.org/api/amiibo/?showgames' -o games.json
    python3 tools/gen_amiibo_compat.py games.json common/amiibo_compat.h

Games are keyed without the id's top byte (a Switch 2 Edition shares it with the Switch 1 game)."""
import collections
import json
import sys


def main(src, dst):
    figures = json.load(open(src, encoding='utf-8'))['amiibo']
    games, names = collections.defaultdict(set), {}
    for a in figures:
        fid = int(a['head'], 16) << 32 | int(a['tail'], 16)
        names[fid] = a['name']
        for system in ('gamesSwitch', 'gamesSwitch2'):
            for g in a.get(system) or []:
                for t in g['gameID']:
                    games[int(t, 16) & 0x00FFFFFFFFFFF000].add(fid)
    used = sorted(set().union(*games.values()))
    index = {fid: i for i, fid in enumerate(used)}
    out = ['// Which amiibo each Switch / Switch 2 game reads, from amiiboapi.org (MIT).',
           '// Made by tools/gen_amiibo_compat.py: run it again for newer games.',
           '#pragma once', '#include <cstdint>', '',
           'struct CompatFigure { uint64_t id; const char* name; };   // head<<32 | tail',
           'static const CompatFigure kCompatFigures[] = {']
    out += ['    {0x%016xULL, %s},' % (f, json.dumps(names[f], ensure_ascii=False)) for f in used]
    out += ['};', '// per game: indices into kCompatFigures, from first to first + count',
            'static const uint16_t kCompatIndex[] = {']
    flat, table = [], []
    for g in sorted(games):
        table.append('    {0x%016xULL, %d, %d},' % (g, len(flat), len(games[g])))
        flat += sorted(index[f] for f in games[g])
    out += ['    ' + ', '.join(map(str, flat[i:i + 20])) + ',' for i in range(0, len(flat), 20)]
    out += ['};', 'struct CompatGame { uint64_t id; uint16_t first, count; };',
            'static const CompatGame kCompatGames[] = {'] + table + ['};', '']
    open(dst, 'w', encoding='utf-8').write('\n'.join(out))
    print(len(used), 'figures,', len(table), 'games,', len(flat), 'pairs')


if __name__ == '__main__':
    main(*sys.argv[1:3])
