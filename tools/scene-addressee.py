# SPDX-License-Identifier: MIT
"""Compare each recorded entry's dialogue roles with the static opening forecast.

Read an isolated scene-ledger directory. All branches count, including conditional
and silent entries. No playback order, gaze timing or line reachability is implied.
"""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path


def decisions(scene, prediction):
    actors = {p['speakerIndex']: p['id'] for p in scene['people']}
    owner = scene.get('owner')
    if owner:
        actors[-1] = owner['id']
        if 'also' in owner:
            actors[owner['also']] = owner['id']
    looks = {p['id']: p for p in prediction.get('looks', [])}
    for index, entry in enumerate(scene['graph']['entries']):
        speaker, listener = entry.get('speaker'), entry.get('listener')
        # Keep owner defaults separate. An owner alias is a real slot.
        inferred = -1 in (speaker, listener)
        actor = actors.get(listener if speaker == -2 else speaker)
        look = looks.get(actor)
        role = 'unknown'
        if actor is not None:
            if speaker == -2:
                role = 'listening-to-player'
            elif listener == -2:
                role = 'addressing-player'
            elif listener in actors and actors[listener] != actor:
                role = 'addressing-other'
        action = 'insufficient-evidence'
        if role != 'unknown' and look is not None:
            if role == 'addressing-other':
                action = 'review-player-look' if look['owed'] else 'retain-other'
            else:
                action = 'retain-player' if look['owed'] else 'review-authored-facing'
        yield dict(scene=scene['id'], entry=index, actor=actor, speaker=speaker,
                   listener=listener, role=role, action=action, ownerDefaultPossible=inferred,
                   mobility=look['mobility'] if look else None)


def read(path):
    with path.open(encoding='utf-8') as f:
        for line in f:
            yield json.loads(line)


def audit(root, output):
    predictions = {}
    for p in read(root / 'predictions.jsonl'):
        if p['id'] in predictions:
            raise ValueError(f"Duplicate prediction {p['id']}")
        predictions[p['id']] = p
    actions = [Counter(), Counter()]
    switching = missing = total = unresolved = 0
    with_people = with_alias = 0
    for scene in read(root / 'scenes.jsonl'):
        total += 1
        with_people += bool(scene['people'])
        with_alias += 'also' in (scene.get('owner') or {})
        targets = defaultdict(set)
        prediction = predictions.get(scene['id'])
        missing += prediction is None
        for row in decisions(scene, prediction or {}):
            actions[row['ownerDefaultPossible']][row['action']] += 1
            unresolved += row['role'] == 'unknown'
            if not row['ownerDefaultPossible'] and row['role'].startswith('addressing-'):
                targets[row['actor']].add(row['role'])
            if output:
                print(json.dumps(row), file=output)
        switching += any(len(t) > 1 for t in targets.values())
    print(root.name, dict(scenes=total, scenesWithOtherActors=with_people, scenesWithOwnerAlias=with_alias,
                          missingPredictions=missing, unknownRoles=unresolved,
                          scenesWithBothExplicitTargets=switching,
                          explicit=dict(actions[0]), possibleDefault=dict(actions[1])))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ledger', type=Path, nargs='+')
    parser.add_argument('--rows', type=argparse.FileType('x', encoding='utf-8'))
    args = parser.parse_args()
    for folder in args.ledger:
        audit(folder, args.rows)
