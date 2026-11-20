#!/usr/bin/env python3
import argparse
import json
import os
import sys

MARKER = '<!-- pluviometer-ci -->'
SHOWN = 25


def load(path):
    if not path or not os.path.exists(path):
        return None
    with open(path) as f:
        return json.load(f)


def count(results):
    return sum(1 for r in results.values() if r['ok'])


def signed(n):
    return '%+d' % n if n else '0'


def bullets(names, head, base):
    lines = []
    for name in names[:SHOWN]:
        r = head[name]
        detail = '' if r['ok'] else ' (%d px off)' % r['bad']
        if base and name in base and not base[name]['ok'] and not r['ok'] and base[name]['bad'] != r['bad']:
            detail = ' (%d px off, was %d)' % (r['bad'], base[name]['bad'])
        lines.append('- `%s`%s' % (name, detail))
    if len(names) > SHOWN:
        lines.append('- and %d more' % (len(names) - SHOWN))
    return lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('head')
    ap.add_argument('--base')
    ap.add_argument('--base-sha', default='')
    ap.add_argument('--head-sha', default='')
    args = ap.parse_args()

    head = load(args.head)
    base = load(args.base)
    out = [MARKER]
    title = 'Pluviometer'
    if args.base_sha and args.head_sha:
        title += ' (`%s` - `%s`)' % (args.base_sha[:7], args.head_sha[:7])
    out.append('### ' + title)
    out.append('')

    if head is None:
        out.append('The run produced no results. Check the job log.')
        print('\n'.join(out))
        return 1

    total = len(head)
    passed = count(head)
    regressed = []
    fixed = []
    if base is not None:
        regressed = sorted(n for n, r in head.items() if not r['ok'] and n in base and base[n]['ok'])
        fixed = sorted(n for n, r in head.items() if r['ok'] and n in base and not base[n]['ok'])
        out.append('| | Base | Head | Change |')
        out.append('|---|---:|---:|---:|')
        out.append('| Runs passing | %d | %d | %s |' % (count(base), passed, signed(passed - count(base))))
        out.append('| Runs total | %d | %d | %s |' % (len(base), total, signed(total - len(base))))
        out.append('| Newly failing | 0 | %d | %s |' % (len(regressed), signed(len(regressed))))
    else:
        out.append('| | Head |')
        out.append('|---|---:|')
        out.append('| Runs passing | %d of %d |' % (passed, total))
        out.append('')
        out.append('No results from the base commit, so there is nothing to compare against.')
    out.append('')

    if regressed:
        out.append('**Newly failing** (%d)' % len(regressed))
        out.append('')
        out += bullets(regressed, head, base)
        out.append('')
    if fixed:
        out.append('**Newly passing** (%d)' % len(fixed))
        out.append('')
        out += bullets(fixed, head, base)
        out.append('')
    if base is not None and not regressed and not fixed:
        out.append('No scene changed result.')
        out.append('')

    print('\n'.join(out).rstrip())
    return 1 if regressed else 0


if __name__ == '__main__':
    sys.exit(main())
