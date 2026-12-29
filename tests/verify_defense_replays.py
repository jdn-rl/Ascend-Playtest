"""Extract goal-bound replay shots and check saves with RocketSim 2.2.1.

Pass a directory with Ballchasing match metadata (<id>.json) and rrrocket -cnm
output (<id>.replay.json), then a Soccar collision-mesh directory. Writes the
qualified shots as JSON to stdout. Original replays are not release assets.
"""

import bisect
import json
import math
import sys
from pathlib import Path

import RocketSim as rs


def vector(values):
    return [values[axis] for axis in 'xyz'] if values else [0, 0, 0]


def angles(rotation):
    x, y, z, w = (rotation[axis] for axis in 'xyzw')
    pitch = math.asin(max(-1, min(1, 2 * (x * z - w * y))))
    yaw = math.atan2(2 * (x * y + w * z), 1 - 2 * (y * y + z * z))
    roll = -math.atan2(2 * (y * z + w * x), 1 - 2 * (x * x + y * y))
    return [pitch, yaw, roll]


def body(state, sign):
    def orient(values):
        x, y, z = vector(values)
        return [x * sign, y * sign, z]

    pitch, yaw, roll = angles(state['rotation'])
    if sign < 0:
        yaw = math.remainder(yaw + math.pi, 2 * math.pi)
    return {
        'position': orient(state['location']),
        'velocity': orient(state['linear_velocity']),
        'angular_velocity': [round(v / 100, 4) for v in orient(state['angular_velocity'])],
        'rotation': [round(v * 32768 / math.pi) for v in (pitch, yaw, roll)],
    }


def replay_starts(replay, selected_frame=None):
    objects = replay['objects']
    frames = replay['network_frames']['frames']
    actors, teams, car_team, boost_car, boost, cars, balls = {}, {}, {}, {}, {}, {}, {}
    for index, frame in enumerate(frames):
        for actor in frame['deleted_actors']:
            actors.pop(actor, None)
            boost_car.pop(actor, None)
        for actor in frame['new_actors']:
            kind = objects[actor['object_id']]
            actors[actor['actor_id']] = (kind, index)

        samples = []
        for update in frame['updated_actors']:
            actor = update['actor_id']
            prop = objects[update['object_id']]
            data = update['attribute']
            if prop == 'Engine.PlayerReplicationInfo:Team':
                team = actors.get(data['ActiveActor']['actor'], ('', 0))[0]
                if team in ('Archetypes.Teams.Team0', 'Archetypes.Teams.Team1'):
                    teams[actor] = int(team[-1])
            elif prop == 'Engine.Pawn:PlayerReplicationInfo':
                car_team[actor] = data['ActiveActor']['actor']
            elif prop == 'TAGame.CarComponent_TA:Vehicle' and actors.get(actor, ('', 0))[0].endswith('CarComponent_Boost'):
                boost_car[actor] = data['ActiveActor']['actor']
            elif prop in ('TAGame.CarComponent_Boost_TA:ReplicatedBoost',
                           'TAGame.CarComponent_Boost_TA:ReplicatedBoostAmount') and actor in boost_car:
                vehicle = boost_car[actor]
                if vehicle in actors:
                    amount = data.get('Byte', data.get('ReplicatedBoost', {}).get('boost_amount'))
                    boost[(vehicle, actors[vehicle][1])] = amount
            elif 'RigidBody' in data and actor in actors:
                samples.append((actor, data['RigidBody']))

        for actor, state in samples:
            kind, birth = actors[actor]
            if kind.startswith('Archetypes.Ball.Ball_Default'):
                balls[index] = ((actor, birth), state)
            elif kind == 'Archetypes.Car.Car_Default' and (selected_frame is not None or car_team.get(actor) in teams):
                key = (actor, birth)
                team = teams.get(car_team.get(actor))
                if key in cars and team is not None:
                    cars[key] = (team, cars[key][1])
                cars.setdefault(key, (team, []))[1].append((index, state, boost.get(key)))

    def car_samples(index):
        time = frames[index]['time']
        for key, (team, samples) in cars.items():
            if team is None:
                continue
            left = bisect.bisect_right(samples, index, key=lambda x: x[0]) - 1
            if left < 0 or left + 1 >= len(samples):
                continue
            frame_index, state, amount = samples[left]
            end = samples[left + 1][0]
            age = time - frames[frame_index]['time']
            stationary = math.hypot(*vector(state['linear_velocity'])) < 30
            if age > (0.8 if stationary else 0.19) or frames[end]['time'] - time > (0.8 if stationary else 0.24):
                continue
            position = [p + v * age for p, v in zip(vector(state['location']), vector(state['linear_velocity']))]
            yield team, position, state, amount, frame_index, key

    last_candidate = -120
    for index, (actor, ball) in balls.items():
        if selected_frame is not None and index != selected_frame:
            continue
        if index - 1 not in balls or index - last_candidate < 7:
            continue
        previous_actor, previous = balls[index - 1]
        if actor != previous_actor or ball['sleeping'] or previous['sleeping']:
            continue
        time = frames[index]['time']
        before = vector(previous['linear_velocity'])
        after = vector(ball['linear_velocity'])
        delta = time - frames[index - 1]['time']
        impulse = [after[i] - before[i] for i in range(3)]
        impulse[2] += 650 * delta
        if math.hypot(*impulse) < 235:
            continue
        p = vector(ball['location'])
        q = vector(previous['location'])
        if p[2] < 139 and before[2] < -35 and after[2] >= 0 and math.hypot(*impulse[:2]) < 180:
            continue  # floor bounce
        if abs(p[0]) > 3820 or abs(p[1]) > 4900 or p[2] > 1880:
            continue  # wall, backboard or ceiling impulse is ambiguous
        nearby = sorted((min(math.dist(p, sample[1]), math.dist(q, sample[1])), i, sample)
                        for i, sample in enumerate(car_samples(index)))
        if not nearby or nearby[0][0] > 235 or (len(nearby) > 1 and nearby[1][0] - nearby[0][0] < 42):
            continue
        attacker = nearby[0][2][0]
        sign = -1 if attacker == 0 else 1
        if p[1] * sign > 2600 or after[1] * sign > -500 or (p[1] * sign + 5120) / abs(after[1]) > 5.5:
            continue
        attacker_key = nearby[0][2][-1]
        _, attacker_samples = cars[attacker_key]
        lead_frame = next((f for f in range(index-21, index-40, -1)
                           if f in balls and balls[f][0]==actor), None)
        if selected_frame is not None:
            # Find the last grounded approach at least two seconds before release.
            lead_frame = next((f for f, state, _ in reversed(attacker_samples)
                               if 2 <= time - frames[f]['time'] <= 16 and f in balls
                               and balls[f][0] == actor and (vector(state['location'])[2] < 48 or abs(vector(state['location'])[0]) > 4000)), None)
            if lead_frame is None:
                grounded = [f for f, state, _ in attacker_samples if f < index and f in balls
                            and balls[f][0] == actor and time - frames[f]['time'] < 8
                            and (vector(state['location'])[2] < 48 or abs(vector(state['location'])[0]) > 4000)]
                lead_frame = min(grounded, default=None)
        if lead_frame is None:
            continue
        attack_lead = bisect.bisect_right(attacker_samples, lead_frame, key=lambda x: x[0]) - 1
        if attack_lead < 0:
            continue
        lead_sample, lead_state, _ = attacker_samples[attack_lead]
        lead_attacker = body(lead_state, sign)
        lead_age = frames[lead_frame]['time'] - frames[lead_sample]['time']
        lead_attacker['position'] = [round(p + v * lead_age, 3) for p, v in
                                     zip(lead_attacker['position'], lead_attacker['velocity'])]
        attack_team, attack_position, attack_state, *_ = nearby[0][2]
        strike_attacker = body(attack_state, sign)
        strike_attacker['position'] = [attack_position[0]*sign, attack_position[1]*sign, attack_position[2]]
        sequence = []
        steps = 65 if selected_frame is not None else 8
        for step in range(steps):
            clip_frame = round(lead_frame + (index - lead_frame) * step / (steps - 1))
            recorded_frame = next((f for f in range(clip_frame, max(0,clip_frame-14)-1, -1)
                                   if f in balls and balls[f][0]==actor), lead_frame)
            sample = max(0, bisect.bisect_right(attacker_samples, clip_frame, key=lambda x: x[0])-1)
            car_frame, car_state, _ = attacker_samples[sample]
            attacker_pose = body(car_state, sign)
            age = max(0, frames[clip_frame]['time']-frames[car_frame]['time'])
            attacker_pose['position'] = [round(p+v*age,3) for p,v in
                                         zip(attacker_pose['position'],attacker_pose['velocity'])]
            sequence.append([attacker_pose, body(balls[recorded_frame][1],sign)['position']])
        sequence[-1] = [strike_attacker, body(ball,sign)['position']]
        for distance, _, (team, position, state, amount, sampled_frame, _) in nearby:
            if team == attacker or distance < 280 or amount is None or position[1] * sign > 1300:
                continue
            if not 12 < position[2] < 31 or abs(vector(state['linear_velocity'])[2]) > 90:
                continue  # grounded starts have a reproducible jump state
            defender = body(state, sign)
            if max(abs(defender['rotation'][0]), abs(defender['rotation'][2])) > 1450:
                continue
            defender['position'] = [round(position[0] * sign, 3), round(position[1] * sign, 3), state['location']['z']]
            last_candidate = index
            yield dict(frame=index, defender_frame=sampled_frame, replay_seconds=round(time, 4),
                       playback_seconds=round(time - frames[0]['time'], 4), attacker_team=attacker,
                       contact_distance=round(nearby[0][0], 1), velocity_change=round(math.hypot(*impulse), 1),
                       defender=defender, ball=body(ball, sign), boost=amount,
                       lead_seconds=round(time-frames[lead_frame]['time'],5),
                       lead_attacker=lead_attacker, strike_attacker=strike_attacker,
                       lead_ball=body(balls[lead_frame][1], sign), sequence=sequence)


def initialize(state, data):
    state.pos = rs.Vec(*data['position'])
    state.vel = rs.Vec(*data['velocity'])
    state.ang_vel = rs.Vec(*data['angular_velocity'])
    pitch, yaw, roll = (v * math.pi / 32768 for v in data['rotation'])
    state.rot_mat = rs.Angle(yaw, pitch, roll).as_rot_mat()
    return state


def verify(open_arena, arena, car, shot):
    ball_state = initialize(rs.BallState(), shot['ball'])
    open_arena.reset_kickoff(0)
    open_arena.ball.set_state(ball_state)
    baseline_score = open_arena.orange_score
    trajectory = []
    for tick in range(0, 660, 4):
        ball = open_arena.ball.get_state()
        trajectory.append(ball.pos)
        if open_arena.orange_score > baseline_score:
            goal_tick = tick
            break
        open_arena.step(4)
    else:
        return None
    if goal_tick < 80:
        return None

    def reset():
        arena.reset_kickoff(0)
        arena.ball.set_state(ball_state)
        state = initialize(rs.CarState(), shot['defender'])
        state.is_on_ground = True
        state.boost = shot['boost'] * 100 / 255
        car.set_state(state)
        car.set_controls(rs.CarControls())

    reset()
    baseline_score = arena.orange_score
    arena.step(goal_tick + 8)
    if arena.orange_score == baseline_score or car.get_state().ball_hit_info.is_valid:
        return None

    def clip(value):
        return max(-1, min(1, value))

    # Aim at several intercept points on the untouched flight, retaining a
    # run only if real car contact changes the result through the end of play.
    for fraction in (.68, .86, .95, .52, .75, .38, .59, .81):
        intercept_tick = max(32, round(goal_tick * fraction / 4) * 4)
        target = trajectory[intercept_tick // 4]
        if target.z > 570:
            continue
        for use_boost, reverse in ((False, False), (True, False), (False, True)):
            reset()
            baseline_score = arena.orange_score
            jump_at, save_tick = None, None
            for tick in range(0, max(goal_tick + 440, 690), 4):
                state = car.get_state()
                ball = arena.ball.get_state()
                if arena.orange_score > baseline_score:
                    break
                if ball.pos.y > 1200 and ball.vel.y > 0 and save_tick is not None and 24 <= save_tick < goal_tick:
                    return goal_tick, save_tick, intercept_tick, use_boost, reverse
                if state.ball_hit_info.is_valid and save_tick is None:
                    save_tick = tick
                point = target if tick + 14 < intercept_tick else ball.pos
                dx, dy = point.x - state.pos.x, point.y - state.pos.y
                heading = state.rot_mat.as_angle()
                distance = math.hypot(dx, dy)
                error = math.remainder(math.atan2(dy, dx) - heading.yaw + (math.pi if reverse else 0), 2 * math.pi)
                if tick < 24:
                    control = rs.CarControls()
                else:
                    if jump_at is None and state.is_on_ground and point.z > 140 and distance < 520 and abs(error) < 1.0:
                        jump_at = tick
                    jumping = jump_at is not None and (tick - jump_at < 18 or 26 <= tick - jump_at < 30)
                    control = rs.CarControls(throttle=-1 if reverse else 1, steer=clip(error * (-3 if reverse else 3)), yaw=clip(error * 2.5),
                                             boost=use_boost and abs(error) < .45 and distance > 280,
                                             handbrake=state.is_on_ground and abs(error) > 1.45,
                                             jump=jumping, pitch=-.25 if jumping and tick - jump_at < 24 else 0)
                car.set_controls(control)
                arena.step(4)
            else:
                if save_tick is not None and 24 <= save_tick < goal_tick and arena.ball.get_state().pos.y > -4900:
                    return goal_tick, save_tick, intercept_tick, use_boost, reverse
    return None


def main():
    root = Path(sys.argv[1])
    rs.init(sys.argv[2])
    open_arena, arena = rs.Arena(rs.GameMode.SOCCAR), rs.Arena(rs.GameMode.SOCCAR)
    car = arena.add_car(rs.Team.BLUE)
    results = []
    for path in sorted(root.glob('*.replay.json')):
        metadata = json.loads(path.with_name(path.name.replace('.replay.json', '.json')).read_text(encoding='utf8'))
        ranks = [player['rank'] for team in ('blue', 'orange') for player in metadata[team]['players']]
        shots = starts = 0
        for shot in replay_starts(json.loads(path.read_text(encoding='utf8'))):
            starts += 1
            proof = verify(open_arena, arena, car, shot)
            if proof is None:
                continue
            goal, save, intercept, use_boost, reverse = proof
            results.append(dict(shot, replay_id=metadata['id'], playlist=metadata['playlist_id'],
                                ranks=ranks, no_input_goal_tick=goal, save_tick=save,
                                intercept_tick=intercept, used_boost=use_boost, drove_in_reverse=reverse))
            shots += 1
        print(path.name, metadata['playlist_id'], ranks[0]['tier'], starts, shots, file=sys.stderr)
    print(json.dumps(results, indent=2))


if __name__ == '__main__':
    main()
