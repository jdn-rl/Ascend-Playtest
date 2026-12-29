"""Find scoring passages with observable touches in local Rocket League replays."""
import argparse
from collections import deque
from concurrent.futures import ThreadPoolExecutor
import json
import math
from pathlib import Path
import subprocess

def vec(v):
    return (v['x'], v['y'], v['z']) if v else (0., 0., 0.)

def car_pose(body):
    return [vec(body['location']), vec(body['linear_velocity']), tuple(body['rotation'][q] for q in 'wxyz')]

def analyze(exe, path):
    replay = json.loads(subprocess.check_output([exe, '-n', path], stderr=subprocess.DEVNULL))
    return analyze_decoded(replay, path)


def analyze_decoded(replay, path):
    props = replay['properties']
    if replay['game_type'] != 'TAGame.Replay_Soccar_TA':
        return []
    frames = replay['network_frames']['frames']
    names = replay['objects']
    goals = {x['frame']: x for x in props.get('Goals', [])}
    if not goals:
        return []
    fields = {
        'TAGame.RBActor_TA:ReplicatedRBState': 'pose',
        'Engine.PlayerReplicationInfo:PlayerName': 'name',
        'Engine.Pawn:PlayerReplicationInfo': 'player',
        'TAGame.CarComponent_TA:Vehicle': 'car',
        'TAGame.CarComponent_TA:ReplicatedActive': 'active',
    }
    active = {}
    ball_id = None
    cars = set()
    components = {}
    states = deque()
    found = []
    seq = 0
    for number, frame in enumerate(frames):
        now = frame['time']
        for actor in frame['deleted_actors']:
            active.pop(actor, None)
            cars.discard(actor)
            components.pop(actor, None)
            if actor == ball_id: ball_id = None
        for x in frame['new_actors']:
            name = names[x['object_id']]
            actor = x['actor_id']
            active[actor] = {}
            if name.startswith('Archetypes.Car.Car_'):
                cars.add(actor)
            if name.startswith('Archetypes.Ball.Ball_'):
                ball_id = actor
            if name.startswith('Archetypes.CarComponents.'):
                components[actor] = name.split('_')[-1]
        changed = set()
        for x in frame['updated_actors']:
            field = fields.get(names[x['object_id']])
            if not field: continue
            actor = x['actor_id']
            payload = next(iter(x['attribute'].values()))
            a = active.get(actor)
            if a is None: continue
            if field == 'pose':
                a[field] = car_pose(payload)
                changed.add(actor)
            elif field in ('player', 'car'):
                a[field] = payload['actor'] if payload['active'] else None
            elif field == 'active':
                a[field] = bool(payload & 1)
            else:
                a[field] = payload
        ball = active.get(ball_id, {}).get('pose')
        if not ball:
            continue
        car_states = {}
        flags = {}
        for actor, name in components.items():
            entry = active[actor]
            if entry.get('active') and 'car' in entry:
                flags.setdefault(entry['car'], set()).add(name)
        for car in cars:
            a = active[car]
            if 'pose' not in a: continue
            nick = active.get(a.get('player'), {}).get('name')
            if nick: car_states[nick] = (a['pose'], tuple(sorted(flags.get(car, ()))))
        while states and now - states[0][0] > 8:
            states.popleft()
        if ball_id in changed or number in goals:
            states.append((now, ball, car_states))
        goal = goals.get(number)
        if goal:
            seq += 1
            nick = goal['PlayerName']
            sign = 1 if goal['PlayerTeam'] == 0 else -1
            timeline = [(t,b,c[nick],c) for t,b,c in states if nick in c]
            candidates = find(timeline, nick, sign)
            for kind, quality, start, split, end in candidates:
                found.append({'kind': kind, 'score': quality, 'path': path.stem,
                              'goal_number': seq, 'goal_frame': number, 'team': goal['PlayerTeam'],
                              'start': start, 'split': split, 'end': end,
                              'samples': [(t,b,c) for t,b,c,_ in timeline if start-.05 <= t <= end+.05]})
    return found

def find(track, name, side):
    if len(track)<24:
        return []
    _, last, _, _ = track[-1]
    if side*last[0][1] < 4800:
        return []
    touches = []
    boards = []
    for i in range(1,len(track)):
        t,b,(car,_),cars=track[i]
        t0,b0,_,_=track[i-1]
        x,y,z=b[0]
        delta=math.dist(b[1], (b0[1][0], b0[1][1], b0[1][2] - 650*(t-t0)))
        near=math.dist(b[0],car[0])
        if side*y>4900 and z>630 and side*b0[1][1]>150 and side*b[1][1]<-100:
            boards.append(i)
        if z<135 or abs(x)>3980 or abs(y)>5050 or z>1960 or t-t0 > .13 or delta < 100 or near > 260:
            continue
        if any(math.dist(b[0], c[0][0])+20 < near for p,c in cars.items() if p!=name):
            continue
        if touches and t-track[touches[-1]][0]<.18:
            continue
        touches.append(i)
    out=[]
    finish=track[-1][0]
    if not touches: return out
    hit=touches[-1]
    for board in reversed(boards):
        before=[i for i in touches if i<board and track[board][0]-track[i][0]<2.2]
        if before and board<hit and track[hit][0]-track[board][0]<1.8 and track[hit][2][0][0][2]>155:
            begin=before[-1]
            if any(track[j][2][0][0][2]<48 for j in range(begin,hit+1)): continue
            start=max(track[0][0],track[begin][0]-1.35)
            out.append(('doubleTap',track[hit][2][0][0][2],start,track[board][0],finish))
            break
    air=[i for i in touches if track[i][1][0][2]>260 and track[i][2][0][0][2]>150 and track[i][0]>=finish-5]
    if len(air)>=3:
        begin=air[-3]
        continuous=all(track[j][2][0][0][2]>125 for j in range(begin,hit+1))
        wall=[t for t,b,c,_ in track if track[begin][0]-2.4<t<track[begin][0]
              and abs(c[0][0][0])>3600 and c[0][0][2]>150 and math.dist(b[0],c[0][0])<275]
        if continuous and wall:
            entry=wall[-1]
            start=max(track[0][0],entry-1.5)
            out.append(('airDribble',len(air)*100+(track[hit][0]-track[begin][0]),start,entry,finish))
    def up(q):
        w,x,y,z=q
        return (2*(x*z+w*y), 2*(y*z-w*x), 1-2*(x*x+y*y))
    def roll_start(i, event):
        return event in track[i][2][1] and (i==0 or event not in track[i-1][2][1])
    dodges = [i for i in range(1,len(track)) if roll_start(i, 'Dodge')]
    landings = [i for i,(_,b,(car,_),_) in enumerate(track) if car[0][2] < 48 or abs(car[0][0]) > 4030
                 or (abs(car[0][1]) > 5050 and car[0][2]>700) or car[0][2] >1980]
    # A ceiling drop retains a dodge. Look for an inverted ceiling approach before the scoring flip and hit.
    roof = [i for i,(_,b,(car,_),_) in enumerate(track[:hit]) if car[0][2]>1950 and up(car[2])[2]<-.78]
    if roof:
        last=roof[-1]
        finish_flips=[i for i in dodges if last<i<=hit and track[hit][0]-track[i][0]<.7
                      and track[i][0]-track[last][0]<3]
        if finish_flips and not any(track[i][2][0][0][2]<65 for i in range(last,hit+1)):
            lead=track[last][0]
            out.append(('ceilingShot',track[hit][2][0][0][2],max(track[0][0],lead-2),lead,finish))
    contacts=[]
    for i in range(1,hit+1):
        t,b,(c,_),_=track[i]
        d=[x-y for x,y in zip(b[0],c[0])]
        separation=math.hypot(*d)
        if not 70<separation<175 or not 315<c[0][2]<1750 or max(abs(c[0][0])/3750,abs(c[0][1])/4700)>1:
            continue
        align=-sum(x*y for x,y in zip(d,up(c[2])))/separation
        if align>.89 and (not contacts or t-track[contacts[-1][0]][0]>.25):
            next_flip=next((f for f in dodges if i<f<=hit and t+.09<track[f][0]<t+2.1
                            and not any(j in landings for j in range(i+1,f+1))),None)
            if next_flip is not None:
                contacts.append((i,next_flip,align))
    if contacts:
        i,f,align=contacts[-1]
        previous_surface=max((j for j in landings if j<i),default=-1)
        if previous_surface>=0 and track[f][0]-track[previous_surface][0]>1.40:
            lead=track[previous_surface][0]
            out.append(('flipReset',align,max(track[0][0],lead-1.5),track[i][0],finish))
            if len(contacts)>1:
                j,g,_=contacts[-2]
                if j>previous_surface and g<i and track[i][0]-track[j][0]>.35:
                    out.append(('doubleReset',align,max(track[0][0],lead-1.5),track[i][0],finish))
            for contact in touches:
                t,b,*_=track[contact]
                _,b0,*_=track[contact-1]
                if f<=contact and t-track[f][0]<.45 and b[1][2]>240 and b[1][2]-b0[1][2]>460:
                    out.append(('popReset',align,max(track[0][0],lead-1.5),track[i][0],finish))
                    break
    def forward(q):
        w,x,y,z=q
        return (1-2*(y*y+z*z), 2*(x*y+w*z), 2*(x*z-w*y))
    def angle(a,b):
        return abs(math.remainder(math.atan2(b[1],b[0])-math.atan2(a[1],a[0]),math.tau))
    # Ground carries before takeoff, a recorded dodge, and a decisive touch after it.
    for flip in dodges:
        t=track[flip][0]
        if flip>=hit or track[hit][0]-t>.40:
            continue
        takeoff=max((i for i in range(flip) if track[i][2][0][0][2]<55), default=-1)
        if takeoff<0 or not .18<t-track[takeoff][0]<1.45:
            continue
        ground=[j for j in range(takeoff+1) if track[takeoff][0]-1.3<track[j][0]
                and track[j][2][0][0][2]<45 and 130<track[j][1][0][2]<250
                and math.dist(track[j][1][0],track[j][2][0][0])<255]
        if len(ground)<3:
            continue
        start=max(track[0][0],track[ground[0]][0]-.35)
        nose=forward(track[flip][2][0][2])
        low=min(forward(track[j][2][0][2])[2] for j in range(takeoff,flip+1))
        end_delta=math.dist(track[hit][1][1], track[hit-1][1][1])
        if end_delta<350 or finish-t>2.3: continue
        q0=track[takeoff][2][0][2]
        turned=angle(forward(q0),nose)
        spin=0.
        for j in range(takeoff+1,flip+1):
            a,b=track[j-1][2][0][2],track[j][2][0][2]
            dot=min(1.,abs(sum(x*y for x,y in zip(a,b))))
            spin+=2*math.acos(dot)
        # A candidate still needs video or a local pose review to distinguish a backflip from a side flip.
        if low<-.60 and turned<.65:
            out.append(('musty',end_delta,start,t,finish))
        elif low<-.48 and spin>3. and turned>.7:
            out.append(('breezi',end_delta,start,t,finish))
        elif turned>1.02 and low>-.45 and spin<3.4:
            out.append(('flick45',end_delta,start,t,finish))
    return out

if __name__ == '__main__':
    p=argparse.ArgumentParser()
    p.add_argument('rrrocket',type=Path); p.add_argument('replays',type=Path); p.add_argument('output',type=Path)
    p.add_argument('--limit',type=int,default=284)
    args=p.parse_args()
    files=sorted(args.replays.glob('*.replay'),key=lambda x:x.stat().st_mtime,reverse=True)[:args.limit]
    def read(path):
        try: return analyze(args.rrrocket,path)
        except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError): return []
    with args.output.open('w',encoding='utf-8') as f, ThreadPoolExecutor(max_workers=4) as threads:
        for count,found in enumerate(threads.map(read,files),1):
            for shot in found:
                f.write(json.dumps(shot)+'\n')
            f.flush()
            if found or count%20==0: print(count, [(x['kind'],round(x['score'])) for x in found], flush=True)
