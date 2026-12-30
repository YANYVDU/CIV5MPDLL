"""Read the pending player menu or atomically answer it by sequence and 1-based option number."""
import argparse
import json
import os
from pathlib import Path
import sys
import tempfile
import time


def pending(run):
    # The host never publishes the next menu until the previous one was consumed.
    requests = run.glob('request-*.json')
    path = max(requests, default=None, key=lambda p: int(p.stem.split('-')[1]))
    if path is None:
        return None
    request = json.loads(path.read_bytes())
    if (run / f"reply-{request['seq']}.txt").exists():
        return None
    return request


def answer(run, seq, choice):
    menu = pending(run)
    if menu is None or menu['seq'] != seq:
        raise ValueError('no matching pending decision')
    if not 1 <= choice <= len(menu['options']):
        raise ValueError('option outside the current menu')
    reply(run, seq, choice)


def stop(run):
    """End the run in the current turn. The server saves the game as after the last turn."""
    menu = pending(run)
    if menu is None:
        raise ValueError('no pending decision, the game computes or has ended')
    reply(run, menu['seq'], 0)


def reply(run, seq, choice):
    with tempfile.NamedTemporaryFile(dir=run, delete=False) as f:
        f.write(str(choice).encode('ascii'))
    try:
        # Atomic and exclusive, including two controllers racing. rename() replaces the target except on Windows.
        (os.rename if os.name == 'nt' else os.link)(f.name, run / f'reply-{seq}.txt')
    finally:
        Path(f.name).unlink(missing_ok=True)


def brief(menu):
    """The menu as short text. It leaves out only the land around units that need no order."""
    def words(tile):
        names = [tile[k].split('_', 1)[1] for k in ('terrain', 'feature', 'resource', 'improvement') if tile.get(k)]
        names += [k for k in ('hills', 'mountain', 'river', 'enemy') if tile.get(k)]
        names += [f"owner {tile['owner']}"] if tile.get('owner', -1) >= 0 else []
        return ' '.join(names if tile['revealed'] else ['unknown']) + ('' if tile['visible'] or not tile['revealed'] else ' (not in sight)')

    s = menu['state']
    out = [f"turn {s['turn']}  player {s['player']}  gold {s['gold']}  science {s['science']}  culture {s['culture']} of "
           f"{s['nextPolicyCost']}  faith {s['faith']}  happiness {s['happiness']}  research {s['tech'] or 'none'}"]
    out[0] += ''.join(f'  {k} {s[k]}' for k in ('freePolicies', 'freeTechs') if s[k])
    for c in s['cities']:
        out.append(f"city {c['id']} {c['name']} ({c['x']},{c['y']})  population {c['population']}  makes "
                   + (f"{c['production']}, {c['turns']} turns" if c['production'] else 'nothing')
                   + (f"  damage {c['damage']}" if c['damage'] else '') + ('  puppet' if c['puppet'] else ''))
    tiles = {}
    offered = {(o['id'], o['x'], o['y']) for o in menu['options'] if o['kind'] in ('move', 'attack')}
    for u in s['units']:
        out.append(f"unit {u['id']} {u['type']} ({u['x']},{u['y']})  moves {u['moves'] / s['moveDenominator']:g}  "
                   f"strength {u['combat']}" + (f"  damage {u['damage']}" if u['damage'] else '')
                   + (f"  {u['build']}" if u.get('build') else '') + ('  needs an order' if u['ready'] else '')
                   + f"  on {words(u['plot'])}")
        near = u['neighbors'] if u['ready'] else []
        tiles.update({(u['id'], t['x'], t['y']): words(t) for t in near})
        closed = [f"({t['x']},{t['y']}) {words(t)}" for t in near if (u['id'], t['x'], t['y']) not in offered]
        if closed:
            out.append('  no way to ' + ', '.join(closed))
    out.append(f"seq {menu['seq']}, choose one:")
    for i, o in enumerate(menu['options'], 1):
        text = [str(i), o['kind']] + ([str(o['id'])] if 'x' in o or o['kind'] not in ('research', 'end') and 'id' in o else [])
        text += [o['type']] if 'type' in o else []
        text += [f"({o['x']},{o['y']})"] if 'x' in o else []
        text += [tiles[o['id'], o['x'], o['y']]] if o['kind'] in ('move', 'attack') else []
        text += [f"reveals {o['fog']}"] if o.get('fog') else []
        text += ['can improve it'] if o.get('canImprove') else []
        out.append(' '.join(text))
    return '\n'.join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('folder', type=Path, help='session folder printed at launch')
    order = ap.add_mutually_exclusive_group()
    order.add_argument('--pick', nargs=2, type=int, metavar=('SEQ', 'CHOICE'))
    order.add_argument('--stop', action='store_true', help='save the game in the current turn and end the run')
    ap.add_argument('--wait', type=float, default=15, help='seconds to wait for the next menu')
    ap.add_argument('--brief', action='store_true', help='print the menu as short text instead of JSON')
    args = ap.parse_args()
    run = args.folder / 'run'
    try:
        if args.pick:
            answer(run, *args.pick)
        if args.stop:
            stop(run)
        deadline = time.monotonic() + args.wait
        while True:
            menu = pending(run)
            if menu:
                print(brief(menu) if args.brief else json.dumps(menu))
                return 0
            if (run / 'server-report.txt').is_file():
                print(json.dumps({'finished': True, 'folder': str(args.folder)}))
                return 0
            if time.monotonic() >= deadline:
                raise ValueError('no menu yet, check the launcher and retry without --pick')
            time.sleep(0.05)
    except (OSError, ValueError) as exc:
        print(str(exc), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
