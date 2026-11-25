"""Blind spots: ACAPI_* symbols the coverage snapshot does not know about.

    python tools/api_blindspots.py --ac 27

A symbol declared in the DevKit headers but absent from the coverage item list is either not a
function at all (a mask macro, an include guard, a mention in a doc comment or an obsolete
declaration from ACAPI_MigrationHeader.hpp), or a real function the snapshot missed. The second
kind is what this script looks for; open the header to tell which one a symbol is.
"""

import argparse
import glob
import json
import os
import re
import sys
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SYMBOL = re.compile(r'\bACAPI_[A-Za-z0-9_]+')


def read_text(path):
    with open(path, encoding='utf-8', errors='ignore') as f:
        return f.read()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--coverage', default=os.path.join(ROOT, 'docs', 'data', 'api-coverage-2026-11-11.json'))
    ap.add_argument('--devkit', default=os.environ.get('AC_DEVKIT',
                    r'C:\Program Files\Graphisoft\API Development Kit 27.6003'))
    args = ap.parse_args()

    report = json.load(open(args.coverage, encoding='utf-8'))
    known = set()
    for item in report['items']:
        known.add(item['id'])
        known.update(item.get('olderNames') or [])

    inc = os.path.join(args.devkit, 'Support', 'Inc')
    declared = set()
    for p in glob.glob(os.path.join(inc, '*.h')) + glob.glob(os.path.join(inc, '*.hpp')):
        declared |= set(SYMBOL.findall(read_text(p)))

    unknown = sorted(s for s in declared if s not in known)
    print('DevKit:', args.devkit)
    print('declared symbols not present in the snapshot:', len(unknown))
    groups = defaultdict(list)
    for u in unknown:
        parts = u.split('_')
        groups[parts[1] if len(parts) > 1 else '?'].append(u)
    for g, lst in sorted(groups.items(), key=lambda kv: -len(kv[1])):
        print('  %-24s %4d  %s' % (g, len(lst), ', '.join(lst)))


if __name__ == '__main__':
    sys.exit(main())
