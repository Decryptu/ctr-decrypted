"""Did every moving object of a converted track start, and move? (docs/TRACK-CONVERTER.md#checks)

  python tools/tracks/mover_check.py <work folder> <course>

Reads the log of CTR_DEV_MOVER_LOG, which check_track.ps1 sets, against the movers the converter placed.
Exit 1 when one never ran, or stayed in one place and pose over the race, or a kart stood still for
longer than a hit lasts: something holds it. A mover a gate holds until a kart comes near (items.json's
`near`) is not counted as stuck when player 1 was that near for less than two of the log's periods: the
log may have looked at it only while it was shut. Each line ends with the step of its texture pattern it
shows; the count of those whose textures changed is reported.
"""
import collections, csv, json, math, os, sys

STILL = 7  # mkds_movers.STILL, the log's second field
GRASS_PROJECTILE = 12  # fires only when a human kart drives onto off-road grass
VIEW_EFFECT_KINDS = {13, 15}  # MOVER_SKY_SPRITES, MOVER_BURST_SPRITES: viewport-drawn, never world instances
STOPPED = 300  # a kart's speed
LONGEST_STOP = 300  # frames
LOG_EVERY = 293  # frames between the log's lines (Mover_Log)


def longest_stop(trace):
    """The most frames in a row a racing kart stood still, and the frame that ended."""
    best, at, run = 0, 0, 0
    with open(trace) as f:
        for row in csv.DictReader(f):
            run = run + 1 if int(row['raceMS']) > 0 and int(row['end']) == 0 and abs(int(row['speed'])) < STOPPED else 0
            if run > best:
                best, at = run, int(row['frame'])
    return best, at


def frames_near(trace, point, radius):
    """How many frames player 1 raced within radius of a point, over the ground, as Mover.c tests a gate."""
    with open(trace) as f:
        return sum(1 for row in csv.DictReader(f)
                   if int(row['raceMS']) > 0 and math.hypot(int(row['x']) - point[0], int(row['z']) - point[2]) < radius)


def main():
    work, course = sys.argv[1:3]
    with open(os.path.join(work, course + '_items.json')) as f:
        placed = json.load(f)
    movers = placed['movers']
    lists = placed.get('mover_lists', [])
    view_effects = {i for i, recs in enumerate(lists) if recs and recs[0][0] in VIEW_EFFECT_KINDS}
    wanted = len({m['list'] for m in movers if m['list'] not in view_effects})  # a big model's pieces share a list
    near = {m['list']: m['near'] for m in movers if m.get('near')}
    log = os.path.join(work, 'movers.log')
    seen = collections.defaultdict(set)
    steps = collections.defaultdict(set)
    unborn = hits = 0
    if os.path.exists(log):
        with open(log) as f:
            for line in f:
                parts = line.split()
                if parts[0] == 'unborn':
                    unborn += 1
                elif parts[0] == 'hit':
                    hits += 1
                elif parts[0] == 'push':
                    continue
                else:
                    seen[int(parts[0])].add(tuple(parts[1:-1]))
                    steps[int(parts[0])].add(parts[-1])
    # a STILL mover (mkds_movers: a piranha plant, a snowman, a bumper) stays put by design,
    # a GRASS_PROJECTILE only triggers off-road, and one whose texture pattern changes runs where it stands
    still = sorted(i for i, poses in seen.items()
                   if len(poses) < 2 and len(steps[i]) < 2 and next(iter(poses))[0] not in (str(STILL), str(GRASS_PROJECTILE)))
    trace = os.path.join(work, 'trace.csv')
    unreached = [i for i in still if i in near and frames_near(trace, near[i][1], near[i][0]) < 2 * LOG_EVERY]
    still = [i for i in still if i not in unreached]
    missing = wanted - len(seen)
    print(f'movers: {wanted} placed, {len(seen)} ran, {unborn} found no thread, {len(still)} never moved {still[:12]}, {len(unreached)} held by a gate player 1 passed too briefly {unreached[:12]}, {hits} hit a kart')
    print(f'texture patterns: {sum(len(s) > 1 for s in steps.values())} movers changed theirs')
    stop, at = longest_stop(trace)
    print(f'longest stop {stop} frames, to frame {at}')
    sys.exit(1 if missing or unborn or still or stop > LONGEST_STOP else 0)


if __name__ == '__main__':
    main()
