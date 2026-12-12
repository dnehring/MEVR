# SPDX-License-Identifier: MIT
"""Rules over the stance records of first-person scenes (research/69 "Auditing scenes by rule"; the skill
`first-person-scene-audit`). The mod writes the records (`mevr convo stances on`, %LOCALAPPDATA%\\MEVR\\stances); this judges
them: findings per scene, a scene's numbers, and a baseline to compare a later run with. Used by tools/conversation-stance.py
(`--findings`, `--baseline-write`, `--baseline-compare`) and tests/SceneAuditTests.py.

"You" is where the player's eyes are drawn (`player.eyes`); records without it (before 2026-11-12 19:00) are not judged.
"""
import collections
import datetime
import json
import math
import os

BODY_AWAY_M = 0.3      # Shepard's head bone this far (flat) from the drawn eyes: a look at him is no longer at the player
LOOK_AWAY_M = 0.5      # ... this far: the eyes stand-in should have taken the look (game/ConversationWorld StepEyes)
SETTLE_S = 1.5         # after a scene's start or a dip, the view and Shepard's mesh settle this long before the gap counts
FACE_OFF_DEG = 35.0    # a face meant for the player this far off his eyes, two records running: a finding
BEHIND_DEG = 120.0     # someone speaking to the player this far from where his body faces: he has to turn round
BEHIND_NEAR_UNITS = 150.0  # ... unless this near the eyes, where a bearing means nothing (cw::FaceLimits::behindNearUnits; research/117:
                          # all 29 of ME3's plays with it were the owner 0.4-1.4 m away)
TOO_CLOSE_M = 0.5      # a person's centre this near the eyes
SQUAD_BEHIND_DEG = 150.0
WALK_PAUSES = 4        # a scripted walk that paused this often: the player's pace and the walk's do not match
WALK_LEFT_M = 5.0      # a walk with someone beside Shepard this far from the player and not paused: the pause did not hold
OWNER_WALKED_M = 1.5   # the conversation's owner moved this far from its first place by a walk of the circle (the owner stays)
HANDS_OFF_M = 0.3      # a drawn wrist this far from its controller's grip (player.hands, arm_ik::MeasureHands): the body is not
                       # where the player is (research/69 "Seeing the body in the audit")
PROP_OFF_MOUTH_M = 0.25  # a prop in a hand the scene brings to his face this far from the drawn mouth (player.sceneHands)
UNDRAWN_S = 1.0        # a mesh the player can see that no view drew for this long (its LastRenderTime; research/69 "Obvious bugs,
                       # measured"): the body in view (a drawn wrist inside the head's view), someone of the scene in sight
NEAR_PLANE_MAX = 15    # units: the frame's near plane over this cuts the floor and the body away from the eyes (on foot 10)

# Never excused by a baseline: Shepard's body away from the player's eyes. The council hearing's 0.70 m "known opening
# transient" went into the first baseline (2026-11-12), and in the owner's headset session the same opening left the body up to
# 5.7 m away for 225 of the hearing's 227 seconds (2026-11-13, research/69 "The body that stayed at the mark"): a baseline
# compares a run with the last one, it is no judgement of what the player sees.
ABSOLUTE = ('eyes-off-body', 'hands-off-controllers', 'body-not-drawn', 'near-plane', 'vanished-in-view',
            # The walk guard failed (lane RULES1): a walk through a wall, off a ledge or across the script's trigger is never a
            # scene's own, nor (lane WALK2) one that leaves the drawn eyes over a drop.
            'walk-through-wall', 'walk-off-ledge', 'walk-across-trigger', 'walk-eyes-over-drop')

RULES = {
    'look-at-body': (3, "a look meant for the player lands on Shepard's hidden body"),
    'eyes-off-body': (2, "Shepard's head bone stays away from the player's eyes after the scene settled"),
    # Judged per look since 2026-12-03 (research/110 section 13; the records' `looks`, cw::LookAuditSample on the three games): a look
    # meant for the player whose face never came within 35 degrees of his eyes in the time its turn allows, or settled and then
    # turned off them for a second while the look held. Records without `looks`: a face 35 degrees off in two records running.
    'face-off-you': (2, "a face meant for the player points past him"),
    'face-slow': (1, "a face meant for the player took longer than its turn allows to come onto his eyes"),
    'speaker-behind': (2, 'someone speaking to the player stands behind him'),
    'too-close': (2, "someone stands within half a metre of the player's eyes"),
    'squad-behind': (1, 'a squadmate stands right behind the player'),
    'walk-pauses': (1, 'a scripted walk paused again and again'),
    'walk-left-behind': (3, 'a scripted walk with someone beside Shepard went on without the player'),
    'hands-off-controllers': (3, "Shepard's drawn hands stand away from the player's controllers: his body is not where the player is"),
    'body-not-drawn': (3, "the player's body is in view but no view drew it"),
    'person-not-drawn': (3, 'someone of the scene the player can see was not drawn'),
    'near-plane': (3, "the frame's near plane cuts away what stands near the eyes"),
    # A person of the scene in sight in one record, gone (or hidden) in the next with no dip between (research/conversation-exits.md:
    # Udina popping out after the council hearing's aftermath, 2026-11-19). The live rule (game/ConversationExit) watches every tick.
    'vanished-in-view': (3, 'someone of the scene the player could see vanished without a dip from black'),
    # The conversational circle (ME1's worldCircle, the owner's design of 2026-11-11: "the one the player talks to stays put"): the
    # conversation's owner walked off its place by a walk of ours (the records' `walk.kind`, written by the sequels' circle and
    # squad: game/SequelCircle.inc). A walk the scene authored has no kind and is the scene's own.
    # The scene's hands on a head-driven body (research/le2-conversations-in-world.md section 14): the scene's animation brings a
    # hand to his face (its weight all the face's) but what it holds stands away from the mouth drawn at the player's eyes.
    'prop-off-mouth': (3, "the scene brings a hand to Shepard's face, but what it holds stands away from his drawn mouth"),
    'owner-walked': (2, "the conversation's owner walked off its place into the circle (the one the player talks to stays)"),
    # The formation (the owner, 2026-11-22: "we need to all be forming a type of triangle, octagon, square, where we can all see each
    # other in view ... instead of lines"; research/69 item 46): the player and the conversation's people within LINE_NEAR_M of the
    # eyes, seen from any of them, two others within line_deg of each other's bearing (one behind or right beside the other), in two
    # settled records running. A staged scene's marks are its own (severity 1: reported, research/69 item 46 lists them).
    'in-a-line': (2, "the player and the conversation's people stand in a line: someone can't see another"),
    # The clusters (the owner, 2026-11-22: "the focus is speaker visibility and naturalism"; research/69 item 48): someone of the
    # scene stands within CLEAR_M of the line of sight from the player's eyes to the one speaking, or from the one spoken to (not
    # the player) to the speaker, between them, in two settled records running. A staged scene's or an authored formation the mod
    # kept (`authored.kept`) is its own (severity 1).
    'speaker-hidden': (2, "the one speaking is hidden from the player, or from the one spoken to, by someone standing between"),
    # The level's own light on everyone in a scene held in the world (the owner, 2026-12-06: the director's per-shot key, fill and
    # rim, or an earlier scene's leftover of them, on the squad and the people "is incredibly distracting"; game/SceneLighting).
    'relit': (2, "someone the player sees stands in a director's custom light, not the level's"),
    # The owner's rule (2026-11-20; research/76 section 3.4): with the player's head and hands still (the controllers' grips in the
    # head's axes within STILL_GRIP_M across the stretch), Shepard's drawn chest moved against his drawn head: an animation of his
    # plays on the body the player is (records since 2026-11-21: `player.hands.chestInHead`, `gripsInHead`).
    'authored-motion': (2, "with the player's head and hands still, Shepard's drawn chest moved against his head: his animation plays"),
    # The walk guard failing (docs/scene-confidence-plan.md step 2, lane RULES1; research/98 section 10): the path the player's stick
    # walked, judged after the fact and apart from the guard's own verdict (the records' `player.walk.audit`, written by the sequels'
    # game/SequelWalk.inc AuditWalkStep since 2026-11-28, by ME1's since lane ME1CONT, by the one shared module game/ConversationWalk
    # since lane WALK2: each stretch of 0.25 m walked, traced end to end). Records without the audit are not judged.
    'walk-through-wall': (3, "the player's walk passed through a wall or a closed door"),
    'walk-off-ledge': (3, "the player's walk stepped off a ledge or up a rise past the walk's limit (60 units)"),
    'walk-across-trigger': (3, "the player's walk crossed the edge of a trigger the level's script listens to"),
    # The ledge's edge (lane WALK2, research/le2-conversations-in-world.md section 23): a stretch that ended with the drawn eyes over a
    # floor more than the walk's limit below the pawn's, or over none (ME1's Wrex at Fist's: the guard stopped the pawn at the edge
    # and the eyes, 0.43 m from it, hung over a 1.9 m drop; the live audit's eye-height +1.16 m).
    'walk-eyes-over-drop': (3, "the player's walk left the drawn eyes over a drop past the walk's limit (60 units)"),
    # The owner, of Jacob on Lazarus (2026-11-29; lane POSE1, research/le2-conversations-in-world.md section 21): "characters would
    # almost have discrete animation frames and they wouldn't transition". A person of the scene drawn moving faster than a body
    # could in one tick, a real walk excused (the sequels' records' `motion`, the live audit's counts so far: game/SequelContinuity.inc,
    # cw::JudgeMotion): the facing at once, the place, the pelvis or the head against the pawn. ME1's records have no `motion` yet.
    'pose-jump': (2, "someone of the scene was drawn moving faster than a body could (a snap at a cut or a line's start)"),
    # How a scene flows from line to line (research/110 sections 9 and 11; the owner, 2026-12-03: "people do the walking animation
    # but stay in place"): the records' `motion` walk-in tally (cw::JudgeLineWalkIn, game/SequelContinuity.inc and ME1's
    # ConversationContinuityLe1.inc WalkInAuditFields). A walk-in's legs drawn walking while its place stays (the root lock held it)
    # is the owner's bug back; a walk-in carried to the scene's mark and arriving away from it walks somewhere else than the scene.
    'walk-on-spot': (3, "someone's legs walked on the spot: a walk-in held at its place while its walk played"),
    'walk-in-off-mark': (2, "a walk-in carried to the scene's mark arrived away from it"),
}

POSE_JUMPS = 1  # pose jumps in a scene (the records' motion.poseJumps, the scene's total so far): a finding from this many
WALK_ON_SPOT_S = 0.5      # a walk-in's legs on the spot this long (motion.walkInOnSpotS: under `walk` 0 by construction; under `lock`
                          # Lazarus's two walk-ins 3.85 s, research/110 section 7)
WALK_IN_OFF_MARK_CM = 50  # a carried walk-in's arrival this far from its mark (motion.walkInMaxArrivalCm; the canary aims 2 m off)

WALK_AUDIT = {  # rule: (the audit's count, the name it gives, when, what it says)
    'walk-through-wall': ('throughWall', 'wallBy', 'wallAtS', 'through {by}'),
    'walk-off-ledge': ('offLedge', None, 'ledgeAtS', 'a drop or rise of {ledgeM:.2f} m at most'),
    'walk-across-trigger': ('acrossTrigger', 'triggerBy', 'triggerAtS', 'across the edge of {by}'),
    'walk-eyes-over-drop': ('eyesOverDrop', None, 'eyesDropAtS', 'with the drawn eyes over a drop of {eyesDropM:.2f} m at most'),
}


def walk_audit(st):
    """The walk audit's verdicts in a record (`player.walk.audit`: stretches, auditedM, throughWall, wallBy, offLedge, ledgeM,
    acrossTrigger, triggerBy, and when each first was), else None (ME1's records, the sequels' before 2026-11-28)."""
    audit = (st['player'].get('walk') or {}).get('audit')
    return audit if isinstance(audit, dict) else None


def walk_findings(records):
    """[(rule, record, detail)] of the walk audit: the first record whose count of a rule's stretches is above 0 (the counts are a
    scene's totals so far, so the last record holds them all)."""
    out = []
    for rule, (count, by, when, text) in WALK_AUDIT.items():
        for st in records:
            audit = walk_audit(st)
            if not audit or not audit.get(count):
                continue
            last = walk_audit(records[-1]) or audit
            n = max(audit.get(count, 0), last.get(count, 0))
            guard = (st['player'].get('walk') or {}).get('guard')
            what = text.format(by=audit.get(by) or 'something' if by else '', ledgeM=max(audit.get('ledgeM') or 0.0, last.get('ledgeM') or 0.0),
                               eyesDropM=max(audit.get('eyesDropM') or 0.0, last.get('eyesDropM') or 0.0))
            at = audit.get(when)
            out.append((rule, st, f"{n} of {last.get('stretches', 0)} stretches of the walk {what}"
                        + (f", the first at {at:.1f} s" if isinstance(at, (int, float)) and at >= 0 else '')
                        + (' (the guard off)' if guard is False else '')))
            break
    return out

def motion_findings(records):
    """[(record, detail, who)] of the pose-jump property: the first record whose `motion.poseJumps` (a scene's total so far) reaches
    POSE_JUMPS, with the last record's totals (the sequels' records since lane POSE1); none for records without `motion`."""
    for st in records:
        motion = st.get('motion')
        if not isinstance(motion, dict) or (motion.get('poseJumps') or 0) < POSE_JUMPS:
            continue
        last = records[-1].get('motion') if isinstance(records[-1].get('motion'), dict) else motion
        n = max(motion.get('poseJumps', 0), last.get('poseJumps', 0))
        detail = (f"{n} jumps drawn (the facing {last.get('poseJumpYaw', 0)}, the place {last.get('poseJumpPlace', 0)}, the pose "
                  f"{last.get('poseJumpPose', 0)}; at most {last.get('poseJumpMaxDeg', 0):.0f} deg, {last.get('poseJumpMaxCm', 0):.0f} cm); "
                  f"the first {motion.get('poseJumpWhat') or '?'} at {motion.get('poseJumpAtS', -1):.1f} s")
        return [(st, detail, motion.get('poseJumpWho') or '?')]
    return []


def walk_in_findings(records):
    """[(rule, record, detail)] of the walk-in rules: the first record whose `motion` (a scene's totals so far) reaches each limit,
    told with the last record's totals; none for records without the walk-in tally (builds before 2026-12-03)."""
    out = []
    last = records[-1].get('motion') if records and isinstance(records[-1].get('motion'), dict) else {}
    mode = last.get('walkInMode') or '?'
    for rule, field, limit in (('walk-on-spot', 'walkInOnSpotS', WALK_ON_SPOT_S), ('walk-in-off-mark', 'walkInMaxArrivalCm', WALK_IN_OFF_MARK_CM)):
        for st in records:
            motion = st.get('motion')
            if not isinstance(motion, dict) or (motion.get(field) or 0) < limit:
                continue
            if rule == 'walk-on-spot':
                judged = last.get('walkIns', 0)   # 0 under `lock`, which judges none
                detail = (f"{max(motion.get(field, 0), last.get(field, 0)):.2f} s of legs on the spot (the feet "
                          f"{last.get('walkInOnSpotFootCm', 0):.0f} cm meanwhile)" + (f" of {judged} walk-ins" if judged else '') +
                          f"; worldPoseWalkIn {mode}")
            else:
                detail = (f"the widest arrival {max(motion.get(field, 0), last.get(field, 0)):.0f} cm from its mark, "
                          f"{last.get('walkInsCarried', 0)} carried ({last.get('walkInsArrived', 0)} arrived, "
                          f"{last.get('walkInsCutShort', 0)} cut short); worldPoseWalkIn {mode}")
            out.append((rule, st, detail))
            break
    return out


STILL_GRIP_M = 0.02      # the controllers count as still within 2 cm in the head's axes
AUTHORED_CHEST_U = 0.5   # the chest's largest move against the head over a still stretch (units, about cm)


def authored_motion(records):
    """The largest extent (units) of the drawn chest against the drawn head over a stretch of records with the grips still in the
    head's axes, and the record that ends it; None without such records."""
    best = None
    run = []

    def close(run):
        nonlocal best
        if len(run) < 3:
            return
        ext = math.sqrt(sum((max(c[i] for _, c, _ in run) - min(c[i] for _, c, _ in run)) ** 2 for i in range(3)))
        if best is None or ext > best[0]:
            best = (ext, run[-1][0])

    for st in records:
        hands = st['player'].get('hands') or {}
        chest, grips = hands.get('chestInHead'), hands.get('gripsInHead')
        if not chest or not grips or not hands.get('firstPerson'):
            close(run)
            run = []
            continue
        if run and any(math.dist(g, g0) > STILL_GRIP_M for g, g0 in zip(grips, run[0][2])):
            close(run)
            run = []
        run.append((st, chest, grips))
    close(run)
    return best


def body_undrawn(st):
    """Seconds since a view drew the player's body while a drawn wrist stood inside the head's view (records since
    2026-11-13: `player.bodyDrawnAgoS`, `player.hands`), else None."""
    player = st['player']
    ago = player.get('bodyDrawnAgoS')
    hands = player.get('hands') or {}
    in_view = any(isinstance(h, dict) and h.get('inView') for h in (hands.get('left'), hands.get('right')))
    # (A body hidden by the head drive's fallback, `player.bodyHiddenBy`, is hidden on purpose: research/le2-conversations-in-world.md
    # section 13.)
    return ago if ago is not None and in_view and not player.get('detached') and not player.get('bodyHiddenBy') else None


def prop_off_mouth(st):
    """The nearest prop's distance from the drawn mouth (metres) while the scene's animation has a hand at his face (records
    since 2026-11-20: `player.sceneHands`, arm_ik::SceneHandsJson), else None. Without props, the applied goal's own distance."""
    scene = st['player'].get('sceneHands')
    if not isinstance(scene, dict):
        return None
    sides = {name: scene.get(name) for name in ('left', 'right')}
    faced_names = [n for n, h in sides.items() if isinstance(h, dict) and h.get('faceWeight', 0.0) >= 0.99]
    faced = [sides[n] for n in faced_names]
    if not faced:
        return None
    # Only what that hand holds (`hand`, since the props carry it: ME2's armour hangs on the chest); older records: every prop.
    props = [p['fromMouthM'] for p in scene.get('props') or [] if isinstance(p, dict) and p.get('fromMouthM') is not None
             and ('hand' not in p or p['hand'] in faced_names)]
    if props:
        return min(props)
    if scene.get('applied'):
        return min(h['toDrivenMouthM'] for h in faced)
    return None


def hands_off(st):
    """The drawn wrists' distance from the controllers, the larger of the two (metres), when both were measured (records since
    2026-11-13: `player.hands`, arm_ik::MeasureHands); else None."""
    if st['player'].get('armsScene'):
        return None  # the head drive leaves his arms to the scene's animation (the drink in his hand): not the controllers'
    hands = st['player'].get('hands') or {}
    sides = [hands.get('left'), hands.get('right')]
    if not all(isinstance(h, dict) and h.get('fromGripM') is not None for h in sides):
        return None
    # A hand that hand contact held off its goal (`heldOffM`, records since 2026-12-06) stands at a wall or a person by design, as
    # far as it was held: only the rest of its gap counts (veetor_door: the right hand held 0.35 m at the door's wall, 0.36 m off).
    return max(max(0.0, h['fromGripM'] - (h.get('heldOffM') or 0.0)) for h in sides)


def judges_gap(st, moment):
    """Whether a record's body gap counts for eyes-off-body: the view with Shepard (not detached), his body not hidden by the
    head drive's fallback (`player.bodyHiddenBy`), and in a moment only in records of builds where the player's head drives him
    (`player.headDrive` present, 2026-11-20: research/le2-conversations-in-world.md section 13, research/69 item 45); before
    that a moment's body was the animation's wherever it leaned."""
    player = st['player']
    if player.get('detached') or player.get('bodyHiddenBy'):
        return False
    return not moment or 'headDrive' in player


STALE_HEAD_M = 5.0  # Shepard's head bone this far (flat) from his own pawn's place: a stale readout, not a place


def head_stale(st):
    """Whether the record's Shepard head is a stale bone readout: farther from his own pawn than any body reaches (Tali's return
    at its moment-end record, 2026-11-28 to 12-04, 26 of 26 plays: the head read 178 m from his pawn, the mesh the moment had
    hidden shown that tick and its bones not yet updated; Tali's look aimed at the same stale point). Nothing measured from
    that head (a gap, a look on the body) is the player's."""
    shep = next((q for q in st['people'] if q.get('shepard') and q.get('head') and q.get('at')), None)
    return shep is not None and math.dist(shep['head'][:2], shep['at'][:2]) / 100 > STALE_HEAD_M


def body_gap(st):
    """How far (m, flat) Shepard's head bone stands from the player's eyes: the record's own measure, else (older records:
    the held place) from the people's list. None when the head is a stale readout (head_stale)."""
    if head_stale(st):
        return None
    gap = st['player'].get('bodyFromEyesM')
    if gap is not None:
        return gap
    shep = next((q for q in st['people'] if q.get('shepard') and q.get('head')), None)
    return math.dist(shep['head'][:2], st['player']['at'][:2]) / 100 if shep else None


def looks_at(p, st):
    """Whom a face points at: the game's look-at target when the face points at where it aims (within 20 degrees), the
    player within 20, Shepard's body away from the player within 25 (and nearer it than the player), else None. (Two people
    standing close together are told apart by the game's target, not by the angle alone: Garrus looking at Girard beside
    Shepard's body, 2026-11-12.) A look at Shepard is a look at the player while his head bone is with the player's eyes."""
    face = p.get('face') or {}
    if not face or p.get('hidden') or p.get('shepard') or not p.get('head'):
        return None
    gap = body_gap(st)
    away = gap is not None and gap >= (BODY_AWAY_M if st['player'].get('eyes') else 1.0)
    look = p.get('gameLook') or {}
    aim, target = look.get('aim'), look.get('target')
    if aim and target and math.dist(aim[:2], p['head'][:2]) > 10:
        a = math.degrees(math.atan2(aim[1] - p['head'][1], aim[0] - p['head'][0]))
        if abs((face['yaw'] - a + 180) % 360 - 180) < 20:
            if target == 'you' or target.startswith('BioLookAtTarget'):
                return 'you'
            if target == 'Shepard':
                return "Shepard's body" if away else 'you'
            return target
    you, shep = face.get('toYouDeg'), face.get('toShepardDeg')
    if you is not None and you < 20:
        return 'you'
    if away and shep is not None and shep < 25 and (you is None or shep < you):
        return "Shepard's body"
    return None


def stamp_of(path):
    return datetime.datetime.strptime(os.path.basename(path)[:23], '%Y-%m-%d_%H-%M-%S-%f')


def group(stances):
    """Records (each with '_file') into scenes: by day, game, number and conversation (a moment by its number alone: its first
    record may come before its matinee is named), records more than two minutes apart split (the numbers start again each game).
    The sequels' records say their game (`game`: LE2, LE3; game/SequelConversationWorld writes ME1's records, lane FPC4); ME1's
    say none. Returns {(day, number, name, part): [records by time]}, name the last record's conversation."""
    groups = {}
    for st in stances:
        name = 'moment' if st.get('opening') == 'moment' else st['conversation']
        groups.setdefault((os.path.basename(st['_file'])[:10], st.get('game', 'LE1'), st['number'], name), []).append(st)
    split = {}
    for key, records in groups.items():
        records.sort(key=lambda s: s['_file'])
        part, last = 0, None
        for st in records:
            stamp = stamp_of(st['_file'])
            if last is not None and (stamp - last).total_seconds() > 120:
                part += 1
            last = stamp
            split.setdefault(key + (part,), []).append(st)
    # (The part names a sequel's game too, so an ME2 and an ME3 scene of the same number stay apart; callers ignore it.)
    return {(k[0], k[2], records[-1]['conversation'], k[4] if k[1] == 'LE1' else f'{k[1]}-{k[4]}'): records for k, records in split.items()}


def scene_key(records):
    """A scene's name across runs: the conversation's last part; a moment by its matinee; a sequel's with its game first."""
    name = records[-1]['conversation']
    key = name.split('.')[-1] if records[-1].get('opening') != 'moment' else name
    game = records[-1].get('game')
    return f"{game}:{key}" if game and game != 'LE1' else key


# The set entries the sequels' runner played (tools/sequel-conversation-audit.ps1 appends one line per entry: game, key, its `id`,
# since, until, and `canary` for a broken run): two entries of one conversation (ME2's Tali reintroduction and walk-up) played the
# same conversation, so a baseline by conversation alone kept only the later play (lane RUNS2, research/98 section 12).
ENTRIES = os.path.join(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'audit-entries.jsonl')


def load_entries(path=None):
    """The entry windows: [{game, key, id, canary, since, until}] with since/until as datetimes; none when the file is absent."""
    path = path or ENTRIES
    out = []
    if not path or not os.path.exists(path):
        return out
    with open(path, encoding='utf-8-sig') as f:
        for line in f:
            try:
                row = json.loads(line)
                row['since'] = datetime.datetime.fromisoformat(row['since'])
                row['until'] = datetime.datetime.fromisoformat(row['until'])
            except (ValueError, KeyError, TypeError):
                continue
            out.append(row)
    return out


def entry_of(records, entries):
    """The entry window a scene's first record falls in (the latest such window), else None."""
    if not entries or not records:
        return None
    try:
        t = stamp_of(records[0]['_file'])
    except (KeyError, ValueError):
        return None
    game = records[-1].get('game', 'LE1')
    hits = [e for e in entries if e['since'] <= t <= e['until'] and e.get('game', game) == game]
    return max(hits, key=lambda e: e['since']) if hits else None


def baseline_key(records, entries=None):
    """A scene's key in a baseline: scene_key, and `#<id>` after it when the scene is the conversation of a set entry with an `id`
    (the set gives one to each entry of a conversation it plays more than once); a moment and another conversation keep theirs."""
    key = scene_key(records)
    entry = entry_of(records, entries)
    if not entry or not entry.get('id'):
        return key
    want = str(entry.get('key', '')).split(':', 1)[-1]
    bare = key.split(':', 1)[-1]
    return f"{key}#{entry['id']}" if want and bare.startswith(want) and records[-1].get('opening') != 'moment' else key


def meant_for_you(p):
    target = (p.get('gameLook') or {}).get('target') or ''
    return target in ('Shepard', 'you') or target.startswith('BioLookAtTarget')


GLANCE_DEG = 70.0          # cw::LookOwedToPlayer's glanceDeg (ME1's worldGlanceDeg): a bystander's head reaches this far, its body never turns
ADDRESS_TARGET_DEG = 30.0  # cw::AddressesAnother's maxDeg (worldStageOnceTargetDeg): the facing points at whoever is within this of its ray
ADDRESS_AWAY_DEG = 60.0    # ... and the player (his eyes, Shepard's mark) lies further than this off it
ADDRESS_REACH_UNITS = 3000.0  # ... up to this far (the Council on its platforms 16.5 m from Udina)
FACE_REACH_UNITS = 3000.0  # cw::LookOwedToPlayer's reachUnits: a person farther from the eyes is in no face-to-face exchange (the
                          # Illusive Man's pawn 283 m away in his own set while the player sees his hologram: profre_illusive_d)
AVERSION_S = 5.0          # cw::LookAuditLimits::aversionS: a face on the eyes, then turned away by the person's own performance for
                          # less than this, is gaze aversion, not drifted (records before 2026-12-04 judged it at 1 s)


def _yaw_off(frm, to, yaw):
    return abs((math.degrees(math.atan2(to[1] - frm[1], to[0] - frm[0])) - yaw + 180) % 360 - 180)


def addresses_another(st, p):
    """cw::AddressesAnother's twin (the owner, 2026-12-04: Udina before the Council "is supposed to talk to the council instead of me"):
    the scene faces p to another of its people, away from the player, whatever the game names the line's listener. The mod's own word
    when the record has it (`addressesAnother`, the sequels since 2026-12-04); else, in a staged scene (whose bodies keep its facings: no
    re-face for the player there), by p's body facing."""
    if 'addressesAnother' in p:
        return bool(p['addressesAnother'])
    if not st.get('staged') or p.get('yaw') is None or not p.get('at'):
        return False
    frm = p['at']
    others = [o['at'] for o in st['people'] if o is not p and not o.get('shepard') and not o.get('hidden') and o.get('at')]
    best = None
    for o in others:
        d = math.dist(o[:2], frm[:2])
        if 30.0 <= d <= ADDRESS_REACH_UNITS and _yaw_off(frm, o, p['yaw']) < (best if best is not None else ADDRESS_TARGET_DEG):
            best = _yaw_off(frm, o, p['yaw'])
    if best is None:
        return False
    player = [st['player'].get('eyes') or st['player']['at']]
    player += [s.get('start') or s.get('at') for s in st['people'] if s.get('shepard') and (s.get('start') or s.get('at'))]
    return all(math.dist(q[:2], frm[:2]) < 30.0 or _yaw_off(frm, q, p['yaw']) > ADDRESS_AWAY_DEG for q in player)


SEATED_HEAD_UNITS = 62.0  # cw::MobilityLimits::seatedHeadUnits: a head this near its place's height sits (55 in a chair, 70-82 standing)


def holds_pose(p):
    """The scene holds p in the director's pose (the owner, 2026-12-11: Thane at his window, Samara meditating): the circle can't walk
    it (the records' `walks` false: a stunt actor with no AI, seated, off the ground, on a matinee's track), or, in records without
    `walks`, its head is a seated one's. cw::LookOwedToPlayer's `bodyHeld` (a bystander's or this)."""
    if p.get('walks') is False:
        return True
    head, at = p.get('head'), p.get('at')
    return bool(head and at) and head[2] - at[2] < SEATED_HEAD_UNITS


def owed_look(st, p, at_player=None):
    """cw::LookOwedToPlayer's twin: a look at the player (meant_for_you, or `at_player`: the mod's per-look list says so) owed to him:
    the speaker's or the one spoken to (unless the scene faces it to another, addresses_another), a bystander's or one held in the
    director's pose (holds_pose) only within GLANCE_DEG of its body's facing (its body never turns: standing outside its front is the
    player's choice of place, the owner's 2026-12-11 rule). face-off-you judges these only."""
    if not (meant_for_you(p) if at_player is None else at_player):
        return False
    eyes = st['player'].get('eyes') or st['player']['at']
    if p.get('at') and math.dist(p['at'][:2], eyes[:2]) > FACE_REACH_UNITS:
        return False
    if p.get('role') in ('speaker', 'listener'):
        if addresses_another(st, p):
            return False
        if not holds_pose(p):
            return True
    if p.get('yaw') is None or not p.get('at'):
        return True
    return _yaw_off(p['at'], eyes, p['yaw']) <= GLANCE_DEG


def bearing_off(st, p):
    """Degrees between the facing the scene gave the player (the held yaw without his own right-stick turns, `turnedDeg`: a
    speaker behind a player who turned away is his choice, not the composition's) and the bearing from his eyes to p."""
    e = st['player'].get('eyes') or st['player']['at']
    b = math.degrees(math.atan2(p['at'][1] - e[1], p['at'][0] - e[0]))
    facing = st['player']['yaw'] - (st['player'].get('turnedDeg') or 0)
    return abs((b - facing + 180) % 360 - 180)


LINE_NEAR_M = 6.0      # the conversation's people this near the eyes are its group
LINE_DEG = 20.0        # core/vr/ConversationWorld's CircleSettings::lineDeg
CLEAR_M = 0.4          # core/vr/ConversationWorld's CircleSettings::clearUnits: this near a line of sight, between, hides
AUTHORED_FACE_DEG = 20.0   # core/vr/ConversationWorld's AuthoredSettings: facing one person or the same way within this
AUTHORED_MEMBERS = 3
AUTHORED_FOCUS_M = 12.0
AUTHORED_RANK_M = 5.0
AUTHORED_NEAR_M = 12.0     # the bystanders (`others`) this near the owner count toward one
AUTHORED_YOU_M = 5.0       # a group facing you stands this near the player's eyes


def blocked(points, v, t, clear_units=CLEAR_M * 100):
    """core/vr/ConversationWorld's LineOfSightBlocked: the index of someone within clear_units of the line from points[v] to
    points[t], between them (not within 30 units of either end), else None."""
    a, b = points[v], points[t]
    dx, dy = b[0] - a[0], b[1] - a[1]
    len2 = dx * dx + dy * dy
    if len2 < 1.0:
        return None
    for k, q in enumerate(points):
        if k in (v, t):
            continue
        tt = ((q[0] - a[0]) * dx + (q[1] - a[1]) * dy) / len2
        c = min(1.0, max(0.0, tt))
        d = math.hypot(q[0] - (a[0] + c * dx), q[1] - (a[1] + c * dy))
        if 0.0 < tt < 1.0 and d < clear_units and math.dist(q[:2], a[:2]) > 30 and math.dist(q[:2], b[:2]) > 30:
            return k
    return None


def speaker_hidden(st):
    """(speaker, viewer, by) of the first speaker hidden from the player's eyes or from its listener by someone of the scene,
    else None. Only people of the scene within LINE_NEAR_M of the eyes stand in the way; Shepard's (hidden) body is not one."""
    eyes = st['player'].get('eyes')
    if not eyes:
        return None
    shown = [p for p in st['people'] if not p.get('shepard') and not p.get('hidden') and p.get('at') and not lying(p)
             and math.dist(p['at'][:2], eyes[:2]) <= LINE_NEAR_M * 100]
    names = ['you'] + [p['name'] for p in shown]
    points = [eyes] + [p['at'] for p in shown]
    for i, p in enumerate(shown, start=1):
        if p.get('role') != 'speaker':
            continue
        viewers = [0] + [j for j, q in enumerate(shown, start=1) if q.get('role') == 'listener']
        for v in viewers:
            by = blocked(points, v, i)
            if by is not None:
                return names[i], names[v], names[by]
    return None


NOT_PEOPLE = ('InterpActor', 'SFXPointOfInterest', 'CameraActor', 'SkeletalMeshActor', 'StaticMeshActor')


def is_person(name):
    """Whether a record's name is a person's (ME3's records list found actors of a scene that are props and cameras)."""
    return not any(name.startswith(prefix) for prefix in NOT_PEOPLE)


def authored_formation(st):
    """core/vr/ConversationWorld's AuthoredFormation over a record: (kind, focus or None, [names]) of a group the scene arranged
    on purpose (an audience facing one person, a rank facing the same way; never the squad, never Shepard), else None. The
    people of the conversation and the bystanders (`others`) within AUTHORED_NEAR_M of its owner (else the eyes)."""
    owner = next((p for p in st['people'] if p.get('owner') and p.get('at')), None)
    eyes = st['player'].get('eyes')
    centre = owner['at'] if owner else (eyes or st['player']['at'])
    folks = []
    for p in st['people']:
        if p.get('shepard') or p.get('hidden') or not p.get('at') or p.get('yaw') is None or not is_person(p['name']):
            continue
        seated = bool(p.get('head')) and p['head'][2] - p['at'][2] < SEATED_HEAD_UNITS
        folks.append({'name': p['name'], 'at': p['at'], 'yaw': p['yaw'], 'squad': bool(p.get('squad')), 'seated': seated,
                      'owner': bool(p.get('owner')), 'focus': bool(p.get('owner')) or p.get('role') == 'speaker'})
    for q in st.get('others') or []:
        if q.get('at') and q.get('yaw') is not None and is_person(q['name']) and math.dist(q['at'][:2], centre[:2]) <= AUTHORED_NEAR_M * 100:
            folks.append({'name': q['name'], 'at': q['at'], 'yaw': q['yaw'], 'squad': False, 'seated': False, 'owner': False,
                          'focus': False})

    def off(a, b):
        return abs((a - b + 180.0) % 360.0 - 180.0)

    def bearing(a, b):
        return math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))

    def counts(p):
        return not p['squad'] and not p['seated']

    def faces_you(p):
        return eyes is not None and math.dist(p['at'][:2], eyes[:2]) > 50 and off(p['yaw'], bearing(p['at'], eyes)) <= AUTHORED_FACE_DEG

    if eyes is not None:
        near = [p['name'] for p in folks if counts(p) and not p['owner'] and math.dist(p['at'][:2], eyes[:2]) <= AUTHORED_YOU_M * 100
                and faces_you(p)]
        if len(near) >= AUTHORED_MEMBERS:
            return ('a group facing you', None, near)
    best = None
    for f in folks:
        if not f['focus']:
            continue
        members = [p['name'] for p in folks if p is not f and counts(p)
                   and 50 <= math.dist(p['at'][:2], f['at'][:2]) <= AUTHORED_FOCUS_M * 100
                   and off(p['yaw'], bearing(p['at'], f['at'])) <= AUTHORED_FACE_DEG
                   and not (faces_you(p) and math.dist(p['at'][:2], eyes[:2]) <= AUTHORED_YOU_M * 100
                            and off(p['yaw'], bearing(p['at'], eyes)) < off(p['yaw'], bearing(p['at'], f['at'])))]
        if len(members) >= AUTHORED_MEMBERS and (best is None or len(members) > len(best[2])):
            best = ('an audience', f['name'], members)
    if best:
        return best
    for seed in folks:
        if not counts(seed):
            continue
        group = [seed]
        for q in group:
            for p in folks:
                if not counts(p) or p in group or off(p['yaw'], seed['yaw']) > AUTHORED_FACE_DEG \
                        or math.dist(p['at'][:2], q['at'][:2]) > AUTHORED_RANK_M * 100:
                    continue
                group.append(p)
        mid = [sum(p['at'][0] for p in group) / len(group), sum(p['at'][1] for p in group) / len(group)]
        faced = [f for f in folks if f['focus'] and f not in group and math.dist(f['at'][:2], mid) <= AUTHORED_FOCUS_M * 100
                 and off(seed['yaw'], bearing(mid, f['at'])) <= 2 * AUTHORED_FACE_DEG]
        if (any(p['focus'] for p in group) or faced) and len(group) >= AUTHORED_MEMBERS and (best is None or len(group) > len(best[2])):
            best = ('a rank', None, sorted(p['name'] for p in group))
    return best


def line_deg(people):
    """core/vr/ConversationWorld's FormationLineDeg."""
    return max(1.0, min(LINE_DEG, 0.8 * 180.0 / max(3, people)))


def in_a_line(points, skip=None):
    """core/vr/ConversationWorld's SeeEachOther, the other way round: (viewer, a, b) indices of the first three in a line, or None.
    `skip`: the indices of a point no three may count with (the player who walked off his place: group_line)."""
    deg = line_deg(len(points))
    for v, pv in enumerate(points):
        if v == skip:
            continue
        for i, pi in enumerate(points):
            if i == v or i == skip or math.dist(pi[:2], pv[:2]) < 1.0:
                continue
            for j in range(i + 1, len(points)):
                pj = points[j]
                if j == v or j == skip or math.dist(pj[:2], pv[:2]) < 1.0:
                    continue
                bi = math.degrees(math.atan2(pi[1] - pv[1], pi[0] - pv[0]))
                bj = math.degrees(math.atan2(pj[1] - pv[1], pj[0] - pv[0]))
                if abs((bi - bj + 180.0) % 360.0 - 180.0) < deg:
                    return v, i, j
    return None


SILENT_NEAR_M = 3.5  # core/vr/ConversationWorld's CircleSettings::silentNearUnits


def group_line(st, talkers=None):
    """The record's group (the eyes first, then the conversation's people near them) and its first three in a line, or None.
    `talkers`: the names that speak or are spoken to anywhere in the play. One who never does, farther than SILENT_NEAR_M from
    the player and the owner, is not of the group, as the mod's circle has it (it stays where it stands): the block of
    2026-12-06, a silent bystander 3.7-3.9 m behind the player at Illium's contact and Aria's first meeting, the player between it
    and the speaker in every play."""
    eyes = st['player'].get('eyes')
    if not eyes:
        return None
    owner = next((p['at'] for p in st['people'] if p.get('owner') and p.get('at')), None)

    def apart(p):
        if talkers is None or p['name'] in talkers or p.get('owner') or p.get('squad'):  # (the squad is of the group anyway)
            return False
        near = [math.dist(p['at'][:2], eyes[:2])] + ([math.dist(p['at'][:2], owner[:2])] if owner else [])
        return min(near) > SILENT_NEAR_M * 100

    names, points = ['you'], [eyes]
    for p in st['people']:
        if p.get('shepard') or p.get('hidden') or not p.get('at') or lying(p) or math.dist(p['at'][:2], eyes[:2]) > LINE_NEAR_M * 100:
            continue
        if apart(p):
            continue
        if (p.get('walk') or {}).get('phase') in ('walking', 'waiting'):
            return None  # the group is still forming (Tali on her way round the player at Girard's, 2026-11-22)
        names.append(p['name'])
        points.append(p['at'])
    if len(points) < 3:
        return None
    hit = in_a_line(points, skip=0 if player_walked_off(st) else None)
    return (names, hit) if hit else None


PLAYER_OFF_M = 0.75  # the player this far from his place in the scene, by his own walk this far: the place he stands is his


def player_walked_off(st):
    """Whether the player stands where he walked himself, not where the scene put him (the block of 2026-12-06: of the lines found
    since 11-28, the Citadel's first visit 2 of 4 plays, the refugee leader 8 of 8, Lazarus 30, all with the eyes 1.5-7.5 m from
    the circle's place for the player after a stick walk of the runner's wander tests). The circle doesn't follow him (regather
    off, the owner's 2026-11-11 answer), so a line through him there is his own vantage, not the mod's composition: the people
    are judged among themselves. The sequels' records only (`player.walk`: the place and the metres walked by stick)."""
    pl = st.get('player') or {}
    walk = pl.get('walk') or {}
    place = walk.get('circle') or pl.get('boundary')
    eyes = pl.get('eyes')
    if not place or not eyes:
        return False
    return (walk.get('walkedM') or 0.0) >= PLAYER_OFF_M and math.dist(eyes[:2], place[:2]) / 100.0 > PLAYER_OFF_M


def settled_flags(records):
    """For each record: whether the scene has settled (SETTLE_S after its start or its last dip)."""
    out, since = [], None
    for st in records:
        t = st.get('seconds', 0.0)
        if since is None or st.get('tag') in ('begin', 'after-dip', 'moment-begin'):
            since = t
        out.append(t - since >= SETTLE_S)
    return out


def same_person(p, who):
    """Whether a record's person is `who`: by the name the records give (Merchant Opold) or the pawn's id the live audit's per-look
    list gives (BioPawn_2). By name alone the per-look findings never matched a person (2026-12-03: Opold's hanar exemption and
    the lying rule were skipped for every look)."""
    return p.get('name') == who or (p.get('id') is not None and p.get('id') == who)


def person_name(who, records):
    """A person's name in the records for a pawn's id (the per-look list's `who`), else `who` as given."""
    return next((p['name'] for st in records for p in st['people'] if p.get('id') == who and p.get('name')), who)


def face_axis_unknown(name, records):
    """A person whose face reads 80-100 degrees off the player in nearly every record: its head bone's axis is no face (a
    hanar: Opold, 2026-11-12). `name`: the records' name or the pawn's id."""
    offs = [p['face']['toYouDeg'] for st in records for p in st['people']
            if same_person(p, name) and p.get('face') and p['face'].get('toYouDeg') is not None]
    return len(offs) >= 3 and sum(1 for o in offs if 80 <= o <= 100) >= 0.8 * len(offs)


LYING_HEAD_UNITS = -30.0  # a head this far below its pawn's origin lies on the floor (a standing head is ~76 above it, a seated
# one above it too): dead or knocked down, a look the game still gives it turns nothing. Wilson in Miranda's scene (ME2,
# procer_vixen_intro_d, 2026-12-03): shot at 21 s, his head 75 units below his origin, three looks "never turned" from 105-113 deg.


def lying(p):
    """A person lying on the floor in this record (its head well below its pawn's origin)."""
    head, at = p.get('head'), p.get('at')
    return bool(head and at and len(head) == 3 and len(at) == 3 and head[2] - at[2] < LYING_HEAD_UNITS)


def lying_at(name, records, seconds):
    """Whether `name` (the records' name or the pawn's id) lies on the floor in the record nearest that scene time."""
    st = record_at(records, seconds)
    return any(lying(p) for p in st['people'] if same_person(p, name))


def scene_looks(records):
    """The live audit's looks meant for the player, judged per look (the last record's `looks`: {judged, settled, near, slow, off,
    drifted, short, dropped, list}), else None (records before 2026-12-03)."""
    for st in reversed(records):
        looks = st.get('looks')
        if isinstance(looks, dict) and isinstance(looks.get('list'), list):
            return looks
    return None


def record_at(records, seconds):
    """The record nearest a scene time."""
    return min(records, key=lambda st: abs(st.get('seconds', 0.0) - seconds))


def look_findings(records):
    """[(rule, record, who, detail)] of the looks judged per look: off and drifted (face-off-you), slow (face-slow); a person whose
    head bone's axis is no face (face_axis_unknown) left out."""
    looks = scene_looks(records)
    if not looks:
        return []
    out = []
    for look in looks['list']:
        verdict, who = look.get('verdict'), look.get('who') or '?'
        if verdict == 'drifted' and look.get('driftS', 0.0) < AVERSION_S:
            continue  # (gaze aversion: records before 2026-12-04 called it drifted)
        if verdict not in ('off', 'drifted', 'slow') or face_axis_unknown(who, records) \
                or lying_at(who, records, look.get('startS', 0.0) + look.get('durationS', 0.0) / 2):
            continue
        st = record_at(records, look.get('startS', 0.0))
        # (Records before 2026-12-04 listed every look at the player: one not owed to him, a bystander's past a glance or one the scene
        # faces to another, is left out, owed_look.)
        named = person_name(who, records)   # the name the records' own findings give, so the two kinds read alike
        p = next((q for q in st['people'] if q.get('name') in (who, named) or q.get('id') == who), None)
        if p is not None and not owed_look(st, p, at_player=True):
            continue
        who = named
        span = f"a look at {look.get('startS', 0):.1f} s from {look.get('fromDeg', 0):.0f} deg off the eyes"
        if verdict == 'off' and look.get('awayS', 0) >= 1.0:
            out.append(('face-off-you', st, who, f"{span}: past 35 deg for {look.get('awayS', 0):.1f} s after its turn's "
                        f"{look.get('allowedS', 0):.1f} s, never on the eyes (the nearest {look.get('nearestDeg', 0):.0f} deg)"))
        elif verdict == 'off':
            need = max(look.get('fromDeg', 0) - 20.0, 1e-3)
            made = (look.get('fromDeg', 0) - look.get('nearestDeg', 0)) / need
            out.append(('face-off-you', st, who, f"{span}: never turned toward the player ({made:.0%} of its turn in its "
                        f"{look.get('durationS', 0):.1f} s; the nearest {look.get('nearestDeg', 0):.0f} deg)"))
        elif verdict == 'drifted':
            out.append(('face-off-you', st, who, f"{span}: on the eyes, then {look.get('driftS', 0):.1f} s off them (at most "
                        f"{look.get('driftMaxDeg', 0):.0f} deg) while the look held"))
        else:
            out.append(('face-slow', st, who, f"{span}: on the eyes after {look.get('settleS', 0):.1f} s, its turn allows "
                        f"{look.get('allowedS', 0):.1f} s"))
    return out


def findings(records):
    """The findings of one scene: [{rule, severity, what, at, tag, who, detail}], most severe first."""
    out = []
    if not records or not records[-1]['player'].get('eyes'):
        return out
    settled = settled_flags(records)
    moment = records[-1].get('opening') == 'moment'

    authored = records[-1].get('authored') or {}
    staged = bool(records[-1].get('staged')) or (bool(authored.get('kept')) and authored.get('kind') != 'a group facing you')
    talkers = {p['name'] for st in records for p in st.get('people', []) if p.get('role') in ('speaker', 'listener')}

    def add(rule, st, who, detail):
        sev, what = RULES[rule]
        if rule in ('face-off-you', 'face-slow', 'speaker-behind', 'in-a-line', 'speaker-hidden') and staged:
            sev = 1  # a staged scene's facings and marks are its own (the re-face rule leaves them): Udina beside the player, facing
            # the Council; Ashley speaking from 140 degrees behind at Kirrahe's camp (her mark)
        if not any(f['rule'] == rule and f['who'] == who for f in out):
            out.append({'rule': rule, 'severity': sev, 'what': what, 'at': round(st.get('seconds', 0.0), 1), 'tag': st.get('tag', '?'),
                        'who': who, 'detail': detail})

    per_look = scene_looks(records) is not None  # the faces judged per look, not by the records' samples
    off_run = {}
    behind_run = {}
    gap_records = []
    hands_run = 0
    line_run = 0
    hidden_run = {}
    previous = None
    for st, ok in zip(records, settled):
        # A record the mod wrote on a cut (its `cut` counter changed since the record before, research/le2-conversations-in-world.md
        # 9.1): the tick of the teleport, before any frame drew the new view. Who comes into sight by the cut has not been drawn yet
        # (Thane at the table, out of view for 38 s, then "not drawn for 38.4 s" in the record of the dip that sat Shepard facing him:
        # noras_starter_h, lane FIX2, research/96 section 7). The live rule (the mod's audit) counts a second in sight, and is unchanged.
        on_cut = previous is not None and previous.get('cut') is not None and st.get('cut') is not None \
            and previous.get('cut') != st.get('cut')
        # Who the record before had hidden (a moment's records list them since 2026-12-05): a person shown in sight now, and not
        # drawn, was shown by the scene that tick (Jacob at Tali's return: research/119 section 5.2). Named in the detail only.
        was_hidden = {q.get('id') or q['name'] for q in (previous or {}).get('people', []) if q.get('hidden')}
        previous = st
        off = hands_off(st)
        hands_run = hands_run + 1 if ok and off is not None and off >= HANDS_OFF_M else 0
        if hands_run >= 2:
            add('hands-off-controllers', st, 'Shepard', f"his drawn hands {off:.2f} m from the controllers, two records running")
        prop = prop_off_mouth(st)
        if prop is not None and prop > PROP_OFF_MOUTH_M:
            add('prop-off-mouth', st, 'Shepard', f"a hand at his face, the nearest prop {prop:.2f} m from the drawn mouth")
        # (Not the record written as a scene ends: the view may already be the next one's, a merchant's shop screen: Opold.)
        live = ok and st.get('tag') != 'end' and not on_cut
        undrawn = body_undrawn(st)
        if live and undrawn is not None and undrawn >= UNDRAWN_S:
            add('body-not-drawn', st, 'Shepard', f"his body in view, not drawn for {undrawn:.1f} s")
        near = st['player'].get('nearPlane')
        if ok and not moment and near is not None and near > NEAR_PLANE_MAX:
            add('near-plane', st, 'the view', f"drawn with a near plane of {near:.0f} units")
        gap = body_gap(st)
        player = st['player']
        for p in st['people']:
            # The level's light on everyone the player sees in a scene held in the world (the owner, 2026-12-06; the records'
            # `light` since then, game/SceneLighting LightJson): a person in sight, or the player's own body, in custom light.
            light = p.get('light') or {}
            if ok and light.get('custom') and not p.get('hidden') and (p.get('shepard') or p.get('inSight')):
                add('relit', st, p['name'], f"in custom light: key {light.get('key')}, fill {light.get('fill')}, rim "
                    f"{light.get('rim')}" + (', locked' if light.get('locked') else '') + (', a light rig' if light.get('rig') else ''))
            if p.get('shepard') or p.get('hidden'):
                continue
            if lying(p):  # a body on the floor has no look, facing or place in the staging to judge (LYING_HEAD_UNITS); a pop
                if live and p.get('inSight') and (p.get('drawnAgoS') or 0) >= UNDRAWN_S:  # in view is still one
                    add('person-not-drawn', st, p['name'], f"in sight, not drawn for {p['drawnAgoS']:.1f} s")
                off_run[p['name']] = behind_run[p['name']] = 0
                continue
            face = p.get('face') or {}
            target = (p.get('gameLook') or {}).get('target')
            if ok and target == 'Shepard' and gap is not None and gap >= LOOK_AWAY_M:
                add('look-at-body', st, p['name'], f"its look target is Shepard with his head {gap:.2f} m from the eyes")
            if not per_look and ok and owed_look(st, p) and face.get('toYouDeg') is not None and face['toYouDeg'] > FACE_OFF_DEG \
                    and not face_axis_unknown(p['name'], records):
                off_run[p['name']] = off_run.get(p['name'], 0) + 1
                if off_run[p['name']] >= 2:
                    add('face-off-you', st, p['name'], f"{face['toYouDeg']:.0f} deg off the eyes")
            else:
                off_run[p['name']] = 0
            if ok and p.get('role') == 'speaker' and meant_for_you(p) and not addresses_another(st, p) and bearing_off(st, p) > BEHIND_DEG \
                    and math.dist(p['at'][:2], (player.get('eyes') or player['at'])[:2]) >= BEHIND_NEAR_UNITS:
                behind_run[p['name']] = behind_run.get(p['name'], 0) + 1
                if behind_run[p['name']] >= 2:
                    add('speaker-behind', st, p['name'], f"{bearing_off(st, p):.0f} deg from where the player faces")
            else:
                behind_run[p['name']] = 0
            if live and p.get('inSight') and (p.get('drawnAgoS') or 0) >= UNDRAWN_S:
                shown = ' (hidden in the record before: shown in sight)' if (p.get('id') or p['name']) in was_hidden else ''
                add('person-not-drawn', st, p['name'], f"in sight, not drawn for {p['drawnAgoS']:.1f} s{shown}")
            e = player.get('eyes')
            if ok and e and math.dist(p['at'][:2], e[:2]) < TOO_CLOSE_M * 100:
                add('too-close', st, p['name'], f"{math.dist(p['at'][:2], e[:2]) / 100:.2f} m from the eyes")
            if p.get('squad') and st.get('tag') in ('opening', 'settled', 'end') and bearing_off(st, p) > SQUAD_BEHIND_DEG:
                add('squad-behind', st, p['name'], f"{bearing_off(st, p):.0f} deg from where the player faces")
        line = group_line(st, talkers) if ok and not moment and st.get('tag') != 'end' else None
        line_run = line_run + 1 if line else 0
        if line_run >= 2:
            names, (v, a, b) = line
            add('in-a-line', st, names[a] if a else names[b], f"seen from {names[v]}, {names[a]} and {names[b]} stand within "
                f"{line_deg(len(names)):.0f} deg of each other")
        hidden = speaker_hidden(st) if ok and not moment and st.get('tag') != 'end' else None
        key = hidden[:2] if hidden else None
        hidden_run = {key: hidden_run.get(key, 0) + 1} if key else {}
        if key and hidden_run[key] >= 2:
            add('speaker-hidden', st, hidden[0], f"{hidden[2]} stands between {hidden[0]} and {hidden[1]}")
        # The record written on a cut is the teleport's tick under the dip: the eyes at the cut's place, the mesh not yet moved (Liara
        # at the Afterlife, 2026-12-04: 2.8 m for that one record, an eyes-off-body nobody could see).
        if ok and not on_cut and judges_gap(st, moment) and gap is not None and gap >= BODY_AWAY_M:
            gap_records.append((st, gap))
        walk = st.get('walkAlong') or {}
        if moment and walk.get('beside', 0) >= 1 and not walk.get('paused') and (walk.get('gapM') or 0) > WALK_LEFT_M:
            add('walk-left-behind', st, 'the walk', f"{walk['gapM']:.1f} m from Shepard's track place, not paused")
    authored = authored_motion([st for st, ok in zip(records, settled) if ok])
    if authored is not None and authored[0] > AUTHORED_CHEST_U:
        add('authored-motion', authored[1], 'Shepard', f"his chest moved {authored[0]:.1f} units against his head with the controllers still")
    # Someone in sight and shown in a record, gone or hidden in the next, the next not after a dip (an `after-dip` record, or one
    # the mod wrote on a cut: its `cut` counter changed). Bystanders (`others`) count too: a pop in view is a pop.
    for before, after in zip(records, records[1:]):
        if after.get('tag') in ('after-dip',) or (before.get('cut') is not None and before.get('cut') != after.get('cut')):
            continue
        # Keyed by the actor (`id`) where the record has one: a person's name changes once the subtitles name it (BioPawn_7 became
        # "Ambassador Udina" between two records of the council hearing, 2026-11-20, lane FPC5: a vanish that never happened).
        shown_after = {q.get('id') or q['name']: q for q in after['people'] + (after.get('others') or []) if not q.get('hidden')}
        eyes = before['player'].get('eyes') or before['player']['at']
        near = [q for q in (before.get('others') or []) if q.get('at') and math.dist(q['at'][:2], eyes[:2]) < 1500]
        for q in before['people'] + near:  # (the bystanders' list ends at 20 m: one walking out of it is no pop)
            if q.get('shepard') or q.get('hidden') or not q.get('inSight'):
                continue
            if (q.get('id') or q['name']) not in shown_after:
                add('vanished-in-view', after, q['name'], f"in sight at {before.get('seconds', 0.0):.1f} s ({before.get('tag', '?')}), "
                    f"gone at {after.get('seconds', 0.0):.1f} s ({after.get('tag', '?')}) with no dip between")
    if len(gap_records) >= 2:
        st, worst = max(gap_records, key=lambda r: r[1])
        add('eyes-off-body', st, 'Shepard', f"{len(gap_records)} records at {BODY_AWAY_M} m or more, at most {worst:.2f} m")
    first_at = {}
    for st in records:
        for p in st['people']:
            if p.get('shepard') or not p.get('at'):
                continue
            first_at.setdefault(p['name'], p['at'])
            walk = p.get('walk') or {}
            start = walk.get('from') or first_at[p['name']]  # where the walk began (a walk before the first record too)
            if p.get('owner') and walk.get('kind') in ('circle', 'squad') and math.dist(p['at'][:2], start[:2]) >= OWNER_WALKED_M * 100:
                add('owner-walked', st, p['name'], f"{math.dist(p['at'][:2], start[:2]) / 100:.1f} m from where it stood "
                    f"by a walk into the {walk['kind']}")
    for rule, st, detail in walk_findings(records):
        add(rule, st, 'the walk', detail)
    for st, detail, who in motion_findings(records):
        add('pose-jump', st, who, detail)
    for rule, st, detail in walk_in_findings(records):
        add(rule, st, 'a walk-in', detail)
    for rule, st, who, detail in look_findings(records):
        add(rule, st, who, detail)
    last_walk = records[-1].get('walkAlong') or {}
    if moment and last_walk.get('pauses', 0) >= WALK_PAUSES:
        add('walk-pauses', records[-1], 'the walk', f"{last_walk['pauses']} pauses, {last_walk.get('pausedS', 0):.0f} s in all")
    out.sort(key=lambda f: (-f['severity'], f['at']))
    return out


def numbers(records):
    """A scene's numbers, for a baseline: the gap once settled (90th percentile), looks meant for the player and where they
    land, the faces' median angle off the eyes, the findings' rules."""
    settled = settled_flags(records)
    moment = records[-1].get('opening') == 'moment'
    gaps = sorted(g for st, ok in zip(records, settled)
                  if ok and judges_gap(st, moment) and (g := body_gap(st)) is not None)
    meant = at_you = at_body = 0
    offs = []
    for st in records:
        for p in st['people']:
            if p.get('shepard') or p.get('hidden') or not p.get('face') or not meant_for_you(p):
                continue
            meant += 1
            whom = looks_at(p, st)
            at_you += whom == 'you'
            at_body += whom == "Shepard's body"
            if p['face'].get('toYouDeg') is not None and not face_axis_unknown(p['name'], records):
                offs.append(p['face']['toYouDeg'])
    offs.sort()
    looks = scene_looks(records)
    judged = [look for look in (looks or {}).get('list', []) if look.get('verdict') != 'short'
              and not face_axis_unknown(look.get('who') or '?', records)]
    out = {
        'opening': records[-1].get('opening', '-'), 'staged': bool(records[-1].get('staged')), 'moment': moment,
        'records': len(records),
        'gapP90M': round(gaps[int(0.9 * (len(gaps) - 1))], 2) if gaps else None,
        'looksMeant': meant, 'atYou': at_you, 'atBody': at_body,
        'handsOffMaxM': max((o for st, ok in zip(records, settled) if ok and (o := hands_off(st)) is not None), default=None),
        'findings': sorted({f['rule'] for f in findings(records)}),
        'staging': staging(records),
    }
    if looks is None:  # records before the looks were judged per look: the samples' median (staging-dependent)
        out['faceOffMedianDeg'] = offs[len(offs) // 2] if offs else None
    else:
        out['looksJudged'] = len(judged)
        out['looksOff'] = sum(1 for look in judged if look.get('verdict') == 'off' or
                              (look.get('verdict') == 'drifted' and look.get('driftS', 0.0) >= AVERSION_S))
        out['looksSlow'] = sum(1 for look in judged if look.get('verdict') == 'slow')
    return out


STAGING_NEAR_M = 6.0      # the people this near the player's eyes at the scene's end are its staging
STAGING_MOVED_DEG = 45.0  # someone this far round the player from the baseline's bearing ...
STAGING_MOVED_M = 1.0     # ... or this much nearer or further: the staging differs
# Findings that depend on where people stand: a run that staged the scene otherwise than the baseline says so beside them (Lazarus,
# 2026-12-03: Wilson and Jacob swap sides from play to play, and Miranda's face read 38 or 75 degrees off by which side Jacob took).
STAGING_RULES = ('face-off-you', 'face-slow', 'speaker-behind', 'speaker-hidden', 'in-a-line', 'too-close', 'squad-behind',
                 'owner-walked')


def staging(records):
    """Where the scene's people stood at its end, seen from the player's eyes: {name: [bearing in degrees from the facing the scene
    gave him (+ left), metres]}, the people within STAGING_NEAR_M; None without eyes."""
    st = records[-1]
    eyes = st['player'].get('eyes')
    if not eyes:
        return None
    facing = st['player'].get('yaw', 0.0) - (st['player'].get('turnedDeg') or 0.0)
    out = {}
    for p in st['people']:
        if p.get('shepard') or p.get('hidden') or not p.get('at'):
            continue
        d = math.dist(p['at'][:2], eyes[:2]) / 100.0
        if d > STAGING_NEAR_M:
            continue
        bearing = math.degrees(math.atan2(p['at'][1] - eyes[1], p['at'][0] - eyes[0]))
        out[p['name']] = [round((bearing - facing + 180.0) % 360.0 - 180.0), round(d, 1)]
    return out


def staging_moved(base, now):
    """Who stood elsewhere than in the baseline's staging: ["Wilson (84 deg round, 0.3 m)", ...]. `base` may be a list of stagings
    (a baseline written from several plays): the play's staging differs only when it differs from every one of them (the closest
    one's movers are named)."""
    if isinstance(base, list):
        moved = [staging_moved(b, now) for b in base if b]
        return min(moved, key=len) if moved else []
    if not base or not now:
        return []
    out = []
    for name in sorted(set(base) & set(now)):
        turn = abs((now[name][0] - base[name][0] + 180.0) % 360.0 - 180.0)
        moved = abs(now[name][1] - base[name][1])
        if turn >= STAGING_MOVED_DEG or moved >= STAGING_MOVED_M:
            out.append(f"{name} ({turn:.0f} deg round, {moved:.1f} m)")
    return out


NOTES = ('not played in this run', 'not in the baseline, clean', 'not in the baseline: ')


def is_note(what):
    """A compare line that is no regression: a scene the run didn't play, or one the baseline lacks outside a set entry."""
    return what.startswith(NOTES)


def merge_plays(plays):
    """Several plays of one scene (a runner's -Plays N, the scene sweep's repeats; 2026-12-03) as one baseline record: whatever any
    play showed is excused (the findings' union, `findingPlays` how many plays showed each), each number at its worst play (the gap,
    looks at his body, hands off, looks off or slow, the faces' median; the fewest looks meant), every play's staging (`stagings`).
    One play is returned as it is, so a baseline of single plays reads as before."""
    plays = [p for p in (plays if isinstance(plays, list) else [plays]) if p]
    if len(plays) <= 1:
        return plays[0] if plays else None
    out = dict(plays[-1])
    counts = {}
    for p in plays:
        for rule in p['findings']:
            counts[rule] = counts.get(rule, 0) + 1
    out['plays'] = len(plays)
    out['findings'] = sorted(counts)
    out['findingPlays'] = dict(sorted(counts.items()))
    for name, pick in (('gapP90M', max), ('atBody', max), ('handsOffMaxM', max), ('looksOff', max), ('looksSlow', max),
                       ('faceOffMedianDeg', max), ('looksMeant', min)):
        values = [p[name] for p in plays if p.get(name) is not None]
        if values:
            out[name] = pick(values)
    out['stagings'] = [p['staging'] for p in plays if p.get('staging')]
    return out


def _compare_play(b, n):
    """One play against a scene's baseline record: [(what kind, line)] (the kind joins one regression across plays)."""
    out = []
    moved = staging_moved(b.get('stagings') or b.get('staging'), n.get('staging'))
    aside = f" (the staging differs from the baseline's: {', '.join(moved)})" if moved else ''
    for rule in n['findings']:
        if rule not in b['findings']:
            out.append((('new', rule), f"new finding: {rule} ({RULES[rule][1]})" + (aside if rule in STAGING_RULES else '')))
        elif rule in ABSOLUTE:
            out.append((('again', rule), f"{rule} again ({RULES[rule][1]}): never excused by a baseline"))
    if n['gapP90M'] is not None and (b['gapP90M'] is None or n['gapP90M'] > b['gapP90M'] + 0.1):
        out.append(('gap', f"Shepard's head from the eyes {b['gapP90M']} -> {n['gapP90M']} m"))
    elif n['gapP90M'] is not None and n['gapP90M'] >= BODY_AWAY_M:
        out.append(('gap', f"Shepard's head from the eyes {n['gapP90M']} m (90th percentile), {BODY_AWAY_M} m or more whatever the baseline"))
    if n['atBody'] > b['atBody']:
        out.append(('atBody', f"looks at his body {b['atBody']} -> {n['atBody']}"))
    if n.get('looksOff') is not None and b.get('looksOff') is not None and n['looksOff'] > b['looksOff']:
        out.append(('looksOff', f"looks meant for the player that never reached his eyes or turned off them {b['looksOff']} -> "
                    f"{n['looksOff']} (of {n.get('looksJudged', 0)})" + aside))
    elif n.get('faceOffMedianDeg') is not None and b.get('faceOffMedianDeg') is not None \
            and n['faceOffMedianDeg'] > b['faceOffMedianDeg'] + 6:
        # (records without `looks` on both sides: the samples' median, which moves with the staging)
        out.append(('faceOff', f"faces off the eyes, median {b['faceOffMedianDeg']} -> {n['faceOffMedianDeg']} deg" + aside))
    if b['looksMeant'] > 0 and n['looksMeant'] == 0:
        out.append(('noLooks', 'no look meant for the player any more (did the scene play the same way?)'))
    return out


def compare(base, now, played=None):
    """Regressions of a run against a baseline: [(scene, what)]; scenes missing from the run as notes. A scene played that the
    baseline lacks: when it is in `played` (keys the sequels' runner played as a set entry, lane RUNS2) each finding is a regression,
    since nothing excuses it (an entry the set plays twice was hidden behind the other's key until 2026-11-29); else a note naming
    its findings. A scene of `now` may be a list of plays (in play order): each play is compared, and a regression some plays showed
    is reported once, with "(in k of N plays)"."""
    out = []
    for key, n in sorted(now.items()):
        if key in base:
            continue
        n = merge_plays(n)
        rules = ', '.join(n['findings'])
        if not n['findings']:
            out.append((key, 'not in the baseline, clean'))
        elif played is not None and key in played:
            out.append((key, f"a set entry the baseline lacks: {rules} (none excused)"))
        else:
            out.append((key, f"not in the baseline: {rules}"))
    for key, b in sorted(base.items()):
        n = now.get(key)
        if n is None:
            out.append((key, 'not played in this run'))
            continue
        plays = n if isinstance(n, list) else [n]
        seen = {}   # what kind -> [first line, plays that showed it]
        for p in plays:
            for kind, line in _compare_play(b, p):
                hit = seen.setdefault(kind, [line, 0])
                hit[1] += 1
        for line, k in seen.values():
            out.append((key, line + (f" (in {k} of {len(plays)} plays)" if len(plays) > 1 else '')))
    return out


def replay_reason(plays, base=None, have_baseline=True):
    """Whether a scene's plays so far call for another one (the adaptive replay, research/114 section 9; the owner's yes on
    2026-12-03): the reason, or '' when they are enough. `plays`: the scene's plays in order, each its numbers (numbers(); only
    `findings` is needed without a baseline); `base`: its baseline record, or None.
    After one play, with a baseline (the regression sets): a regression against it, a finding the baseline's own plays split on
    (some showed it, some not), or no record of the scene in it (nothing to trust one play against). Without a baseline (the scene
    sweep): a finding of severity 2 or more. After two plays or more: only plays that disagree (a finding some showed, some not)."""
    plays = [p for p in (plays or []) if p]
    if not plays:
        return ''
    if len(plays) >= 2:
        counts = collections.Counter(r for p in plays for r in set(p.get('findings') or []))
        split = sorted(r for r, k in counts.items() if k < len(plays))
        return f"the plays disagree on {', '.join(split)}" if split else ''
    p = plays[0]
    if not have_baseline:
        heavy = sorted(r for r in p.get('findings') or [] if RULES.get(r, (0,))[0] >= 2)
        return f"found {', '.join(heavy)}" if heavy else ''
    if base is None:
        return 'not in the baseline yet'
    regressed = [line for _kind, line in _compare_play(base, p)]
    if regressed:
        return 'regressed: ' + regressed[0]
    counts = base.get('findingPlays') or {}
    split = sorted(r for r, k in counts.items() if k < (base.get('plays') or 1))
    if split:
        return f"the baseline's plays split on {', '.join(split)}"
    return ''
