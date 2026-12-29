# Writes src/RingsRoutes.h: the boxes and flight points of the Rings maps that have something in the way, or no walls.
# Run from the repository root: python tools/Build-RingsRoutes.py
# The boxes are C++ initializers {x0, y0, x1, y1, bottom, top}. A line is (name, start x y, points x y z).
# A run does not fly one line. The points of the lines, their mirror images and more around them are gates, each with
# the direction it is flown through, and every gentle, clear curve from one gate to another is a way. Each run picks
# its own way from gate to gate (see Course::extend). RingsTrainingTests flies many runs on every map and fails on
# anything a ring would touch or a turn a car could not make.
import math
import random


def v(p):
    return "{%s}" % ", ".join(str(int(round(c))) for c in p)


maps = []
maps.append(('pillars', 'Pillars: two D-shaped columns, flat side inward, reaching the roof.', [
    "{-2150.f, -1750.f, -1580.f, 1750.f, deep, roof}", "{-2550.f, -1150.f, -2150.f, 1150.f, deep, roof}",
    "{-2900.f, -600.f, -2550.f, 600.f, deep, roof}", "{1580.f, -1750.f, 2150.f, 1750.f, deep, roof}",
    "{2150.f, -1150.f, 2550.f, 1150.f, deep, roof}", "{2550.f, -600.f, 2900.f, 600.f, deep, roof}",
], [
    ('Round one column, back down the middle', (-600, -2900), [
        (-856, -981, 1085), (-840, 667, 1018), (-108, 2384, 1116), (952, 3097, 1253), (2127, 3019, 1075),
        (3176, 2103, 910), (3528, 382, 1030), (3300, -1800, 1050), (2357, -2992, 1133), (994, -3210, 1256),
        (-300, -2400, 1000),
    ]),
    ('Round the outside of both', (-2300, -2997), [
        (-45, -3349, 1040), (1710, -3033, 1104), (3052, -1858, 868), (3490, 141, 1029), (3113, 1771, 1152),
        (1900, 2900, 1100), (30, 3175, 1163), (-1819, 3000, 915), (-3087, 1672, 1148), (-3547, -393, 1081),
        (-3115, -2043, 1110), (-1988, -2999, 1011),
    ]),
]))

maps.append(('hourglass', 'Hourglass: a column at each end of the middle, and side walls that pinch in.', [
    "{-330.f, -2300.f, 330.f, -1640.f, deep, roof}", "{-330.f, 1640.f, 330.f, 2300.f, deep, roof}",
    "{-9000.f, -300.f, -2620.f, 300.f, deep, roof}", "{-9000.f, -800.f, -2850.f, 800.f, deep, roof}",
    "{-9000.f, -1250.f, -3100.f, 1250.f, deep, roof}", "{-9000.f, -1650.f, -3350.f, 1650.f, deep, roof}",
    "{2620.f, -300.f, 9000.f, 300.f, deep, roof}", "{2850.f, -800.f, 9000.f, 800.f, deep, roof}",
    "{3100.f, -1250.f, 9000.f, 1250.f, deep, roof}", "{3350.f, -1650.f, 9000.f, 1650.f, deep, roof}",
], [
    ('A figure eight round both columns', (-1360, -955), [
        (-224, -86, 1104), (1711, 754, 912), (2239, 2021, 1011), (1529, 3212, 1250), (-266, 3650, 1245),
        (-1510, 3198, 1233), (-2035, 2110, 1050), (-1500, 950, 900), (345, 72, 1135), (1787, -901, 1048),
        (2132, -2107, 999), (1508, -3174, 1207), (-46, -3661, 1053), (-1565, -3132, 828), (-2134, -2020, 886),
        (-1707, -891, 1094),
    ]),
    ('The long way round', (-1700, -3100), [
        (-138, -3481, 823), (1303, -2777, 835), (1897, -1725, 689), (1982, -71, 910), (2394, 1837, 1189),
        (1723, 3121, 1047), (-105, 3645, 709), (-1522, 3300, 928), (-2176, 2165, 1131), (-1988, 224, 1088),
        (-2475, -1775, 1210), (-1826, -3050, 1076),
    ]),
]))

maps.append(('barricade', 'Barricade: four round columns in a diamond.', [
    "{-2900.f, -340.f, -2220.f, 340.f, deep, roof}", "{2220.f, -340.f, 2900.f, 340.f, deep, roof}",
    "{-340.f, -2900.f, 340.f, -2220.f, deep, roof}", "{-340.f, 2220.f, 340.f, 2900.f, deep, roof}",
], [
    ('In and out between the columns', (-1500, -3300), [
        (49, -3582, 1050), (1400, -2697, 1101), (1712, 12, 1122), (1481, 2640, 1378), (117, 3530, 1331),
        (-1333, 2684, 1139), (-1708, -58, 1070), (-1325, -2726, 928),
    ]),
    ('Outside all four', (-1700, -3200), [
        (0, -3460, 900), (1907, -3165, 1081), (2996, -1730, 900), (3531, 111, 1220), (2947, 1853, 1131),
        (1322, 3055, 1030), (0, 3460, 900), (-1494, 3177, 1014), (-2748, 1855, 1236), (-3460, 0, 1300),
        (-2791, -1582, 1180), (-1462, -3048, 842),
    ]),
    ('Inside all four', (-1500, -1700), [
        (0, -1700, 800), (1186, -1198, 889), (1700, 0, 800), (1230, 1133, 964), (89, 1582, 984),
        (-1134, 1100, 793), (-1644, -16, 711), (-1188, -1170, 891),
    ]),
]))

maps.append(('colossus', 'Colossus: two thick round columns, each as a plus of boxes.', [
    "{-2600.f, -400.f, -1300.f, 400.f, deep, roof}", "{-2350.f, -650.f, -1550.f, 650.f, deep, roof}",
    "{1300.f, -400.f, 2600.f, 400.f, deep, roof}", "{1550.f, -650.f, 2350.f, 650.f, deep, roof}",
], [
    ('A figure eight round both columns', (-649, -1402), [
        (-41, 111, 903), (620, 1663, 925), (1645, 2204, 758), (2765, 1798, 923), (3545, 345, 945),
        (3042, -1690, 887), (1866, -2386, 711), (622, -1809, 971), (-116, 308, 1357), (-892, 1926, 1445),
        (-2083, 2353, 1273), (-3157, 1681, 1452), (-3556, -85, 1262), (-3136, -1750, 1082), (-1996, -2372, 816),
        (-807, -1825, 668),
    ]),
    ('The long way round', (-1700, -3100), [
        (-131, -3456, 965), (1626, -3150, 1073), (2943, -1768, 803), (3407, 42, 958), (3253, 1787, 1169),
        (1900, 2900, 1100), (0, 3100, 800), (-1900, 2900, 1100), (-3184, 1868, 1253), (-3532, -102, 928),
        (-2843, -2144, 1219), (-1852, -3196, 1054),
    ]),
]))

maps.append(('quadron', 'Quadron: four square platforms with a cross of open air between them, and small ones hanging above.', [
    "{-5850.f, -5850.f, -750.f, -750.f, deep, 1030.f}", "{-5850.f, 750.f, -750.f, 5850.f, deep, 1030.f}",
    "{750.f, -5850.f, 5850.f, -750.f, deep, 1030.f}", "{750.f, 750.f, 5850.f, 5850.f, deep, 1030.f}",
    "{-5300.f, -3500.f, -4700.f, -2900.f, 1930.f, 2230.f}", "{-3500.f, -5300.f, -2900.f, -4700.f, 1930.f, 2230.f}",
    "{-2200.f, -5300.f, -1600.f, -4700.f, 1930.f, 2230.f}", "{-5300.f, 2900.f, -4700.f, 3500.f, 1930.f, 2230.f}",
    "{-3500.f, 4700.f, -2900.f, 5300.f, 1930.f, 2230.f}", "{-2200.f, 4700.f, -1600.f, 5300.f, 1930.f, 2230.f}",
    "{4700.f, -3500.f, 5300.f, -2900.f, 1930.f, 2230.f}", "{2900.f, -5300.f, 3500.f, -4700.f, 1930.f, 2230.f}",
    "{1600.f, -5300.f, 2200.f, -4700.f, 1930.f, 2230.f}", "{4700.f, 2900.f, 5300.f, 3500.f, 1930.f, 2230.f}",
    "{2900.f, 4700.f, 3500.f, 5300.f, 1930.f, 2230.f}", "{1600.f, 4700.f, 2200.f, 5300.f, 1930.f, 2230.f}",
], [
    ("Down the gaps and round each platform's far side", (5597, 2130), [
        (5225, 879, 1793), (3587, -191, 1457), (1797, -245, 1209), (104, 174, 958), (-1610, 210, 1076),
        (-3830, -9, 1457), (-5538, -1186, 1766), (-6313, -3708, 2214), (-5232, -6529, 2663), (-3145, -7447, 2364),
        (-681, -6431, 1793), (304, -4477, 1617), (95, -1968, 1175), (144, -169, 1027), (-307, 1630, 1338),
        (-478, 3637, 1587), (486, 5569, 1630), (2621, 6560, 2094), (4660, 5811, 2456), (5933, 3245, 2259),
    ]),
    ('Right round the outside', (-5017, -5551), [
        (-3241, -6284, 1794), (687, -6211, 1819), (3932, -5738, 1736), (5863, -3630, 1939), (6349, -338, 2441),
        (6448, 3794, 1791), (4286, 6759, 1689), (260, 6932, 1634), (-4824, 5351, 1828), (-6423, 2561, 1634),
        (-6768, 88, 1991), (-6375, -3050, 1976),
    ]),
]))

maps.append(('carbon', 'Carbon: one square platform with two corners cut off, a spiked tower at each cut.', [
    "{-5400.f, -5400.f, 5400.f, 2500.f, deep, 1285.f}", "{-5000.f, 2500.f, 5400.f, 3000.f, deep, 1285.f}",
    "{-4500.f, 3000.f, 5400.f, 3500.f, deep, 1285.f}", "{-4000.f, 3500.f, 5400.f, 4000.f, deep, 1285.f}",
    "{-3500.f, 4000.f, 5400.f, 4500.f, deep, 1285.f}", "{-3000.f, 4500.f, 5400.f, 5000.f, deep, 1285.f}",
    "{-2500.f, 5000.f, 5400.f, 5400.f, deep, 1285.f}", "{-5600.f, 3700.f, -3700.f, 5600.f, deep, 3850.f}",
    "{4600.f, -6400.f, 6400.f, -4600.f, deep, 3830.f}", "{-5300.f, 1600.f, -4700.f, 2200.f, 2160.f, 2460.f}",
    "{-2200.f, 4700.f, -1600.f, 5300.f, 2160.f, 2460.f}", "{1000.f, 4700.f, 1600.f, 5300.f, 2160.f, 2460.f}",
    "{-5300.f, -1600.f, -4700.f, -1000.f, 2160.f, 2460.f}", "{4600.f, 4600.f, 5200.f, 5200.f, 2160.f, 2460.f}",
    "{-5200.f, -5200.f, -4600.f, -4600.f, 2160.f, 2460.f}", "{4700.f, -2600.f, 5300.f, -2000.f, 1660.f, 1960.f}",
    "{2000.f, -5300.f, 2600.f, -4700.f, 1660.f, 1960.f}",
], [
    ('Round the outside, diving off the edges', (2878, 4875), [
        (860, 3377, 1825), (-1388, 1522, 2184), (-4892, 1102, 1851), (-6684, 3, 1771), (-7411, -2053, 1549),
        (-6352, -5140, 1374), (-3488, -7306, 1693), (-723, -7184, 2052), (1676, -5822, 2486), (3850, -4393, 2369),
        (6087, -2682, 2028), (6825, -219, 1665), (7482, 4102, 1942), (6078, 6158, 2216), (3658, 6149, 1879),
    ]),
    ('A figure eight across the platform', (793, -2477), [
        (139, -902, 2526), (-761, 2495, 2412), (220, 4615, 2821), (2615, 5354, 3231), (4504, 4416, 3128),
        (5134, 2452, 2906), (4261, 482, 2683), (2406, -347, 2384), (-472, 152, 2691), (-2981, 181, 2644),
        (-4486, -900, 2933), (-4968, -2863, 3140), (-4066, -4568, 2870), (-2313, -5185, 2735), (-631, -4530, 2589),
        (303, -2961, 2328),
    ]),
]))

maps.append(('calavera', "Calavera: a skull's worth of platforms, two round ones off to the sides, spiked towers at the top.", [
    "{-6600.f, -6200.f, 6800.f, -250.f, deep, 830.f}", "{-3550.f, -250.f, 3400.f, 750.f, deep, 830.f}",
    "{-2400.f, 750.f, 2600.f, 4000.f, deep, 830.f}", "{-1800.f, 4000.f, -1000.f, 6000.f, deep, 830.f}",
    "{-200.f, 4000.f, 450.f, 6000.f, deep, 830.f}", "{1200.f, 4000.f, 2000.f, 6000.f, deep, 830.f}",
    "{-3600.f, 6000.f, 3600.f, 9100.f, deep, 1350.f}", "{-5000.f, -7000.f, 5000.f, -6200.f, deep, 950.f}",
    "{-5300.f, -8000.f, 5300.f, -7000.f, deep, 1600.f}", "{-5800.f, -8500.f, 5800.f, -8000.f, deep, 2100.f}",
    "{-6500.f, -9100.f, 6500.f, -8500.f, deep, 2950.f}", "{2600.f, 4400.f, 4000.f, 5600.f, deep, 3700.f}",
    "{-4000.f, 4600.f, -2800.f, 5600.f, deep, 4400.f}", "{-1900.f, 8100.f, -1100.f, 8900.f, deep, 2500.f}",
    "{1100.f, 8100.f, 1900.f, 8900.f, deep, 2500.f}", "{-7000.f, 1900.f, -3900.f, 3900.f, deep, 830.f}",
    "{-6400.f, 1300.f, -4400.f, 4500.f, deep, 830.f}", "{3900.f, 1900.f, 7000.f, 3900.f, deep, 830.f}",
    "{4400.f, 1300.f, 6400.f, 4500.f, deep, 830.f}", "{-6500.f, -1700.f, -5900.f, -1100.f, 1780.f, 2080.f}",
    "{5900.f, -1700.f, 6500.f, -1100.f, 1780.f, 2080.f}", "{-2300.f, 2300.f, -1700.f, 2900.f, 1780.f, 2080.f}",
    "{1700.f, 2300.f, 2300.f, 2900.f, 1780.f, 2080.f}", "{-6100.f, -5600.f, -5500.f, -5000.f, 1780.f, 2080.f}",
    "{5500.f, -5600.f, 6100.f, -5000.f, 1780.f, 2080.f}",
], [
    ('Dipping between the skull and its round platforms', (-2939, -5288), [
        (-500, -5743, 1953), (3560, -4677, 1683), (4986, -2654, 1357), (4972, -595, 1637), (4200, 1033, 1799),
        (3293, 2699, 1564), (2069, 4084, 1534), (345, 4770, 1702), (-1540, 4351, 1736), (-3204, 2656, 1472),
        (-4482, 675, 1620), (-5247, -962, 1364), (-5206, -3215, 1548), (-3789, -5003, 1886),
    ]),
    ('The wide lap, past every edge', (-1203, -5295), [
        (677, -5756, 1897), (5119, -6426, 1789), (7495, -4884, 1425), (8191, -793, 684), (8052, 2509, 1147),
        (6827, 6032, 1592), (3694, 7556, 1897), (-117, 7239, 1936), (-3733, 7627, 1956), (-6761, 5879, 1710),
        (-7733, 1884, 1004), (-8182, -1380, 859), (-6939, -5507, 1627), (-4177, -6849, 2155),
    ]),
]))

# Per map: the floor a car rests on, whether it is in open air, which ways it is the same mirrored, the longest way
# between two gates, how far apart the gates added around the lines are, and the tightest a way may bend (uu): Easy's
# rings have to be able to follow it, and they are farther apart on the big maps.
SETTINGS = {
    "pillars": (17.05, False, (True, True), 4200, 1000, 1290), "hourglass": (17.05, False, (True, True), 4200, 1100, 1260),
    "barricade": (17.05, False, (True, True), 3800, 750, 1200), "colossus": (17.05, False, (True, True), 3800, 1100, 1260),
    "quadron": (1041, True, (True, True), 6000, 2300, 2100), "carbon": (1297, True, (False, False), 6500, 1300, 2000),
    "calavera": (835, True, (True, False), 6500, 1100, 1950),
}
CLEAR = 480     # How far a way stays from anything solid: the widest ring and a little.
SHORTEST = 900  # No way shorter than this.
MERGE = 450     # Gates closer than this, flown the same way, are one.
CLIMB = .34     # The steepest a way gets, height over distance.
MOST_WAYS = 5   # Out of a gate, each way through it: enough to vary, few enough to keep the file small.
MOST_STARTS = 24
SAMPLES = 24


def numbers(box):
    words = {"deep": -1e5, "roof": 1e5}
    return [words[w.strip()] if w.strip() in words else float(w.strip().rstrip("f").rstrip("."))
            for w in box.strip("{}").split(",")]


def gap(p, boxes):
    """How far a point is from the nearest box."""
    least = 1e18
    for x0, y0, x1, y1, bottom, top in boxes:
        x = x0 - p[0] if p[0] < x0 else p[0] - x1 if p[0] > x1 else 0
        y = y0 - p[1] if p[1] < y0 else p[1] - y1 if p[1] > y1 else 0
        z = bottom - p[2] if p[2] < bottom else p[2] - top if p[2] > top else 0
        least = min(least, x * x + y * y + z * z)
    return math.sqrt(least)


def inside(p, open_map):
    if open_map:
        return abs(p[0]) <= 7400 and abs(p[1]) <= 7400
    return abs(p[0]) <= 3550 and abs(p[1]) <= 3650 and abs(p[0]) + abs(p[1]) <= 5850


def curve(a, b, c, d):
    """A cubic Bezier, as Course::extend draws it."""
    out = []
    for i in range(SAMPLES + 1):
        t = i / SAMPLES
        u = 1 - t
        w = (u * u * u, 3 * u * u * t, 3 * u * t * t, t * t * t)
        out.append(tuple(a[k] * w[0] + b[k] * w[1] + c[k] * w[2] + d[k] * w[3] for k in range(3)))
    return out


def controls(a, b, ha, hb, ka, kb):
    """The handles of the way from gate a to gate b, flown in directions ha and hb. Level at both ends."""
    far = math.dist(a[:2], b[:2])
    return (a, (a[0] + ha[0] * far * ka, a[1] + ha[1] * far * ka, a[2]),
            (b[0] - hb[0] * far * kb, b[1] - hb[1] * far * kb, b[2]), b)


def flyable(path, open_map, boxes, radius):
    last = None
    for p, q in zip(path, path[1:]):
        flat = math.dist(p[:2], q[:2])
        if flat < 1 or abs(q[2] - p[2]) > CLIMB * flat:
            return False
        way = math.atan2(q[1] - p[1], q[0] - p[0])
        if last is not None and abs(math.remainder(way - last[0], 2 * math.pi)) > (flat + last[1]) / 2 / radius:
            return False
        last = (way, flat)
    return all(inside(p, open_map) and gap(p, boxes) >= CLEAR for p in path)


def web(name, solids, lines):
    floor, open_map, flips, longest, apart, radius = SETTINGS[name]
    boxes = [numbers(s) for s in solids]
    mirrors = [(sx, sy) for sx in ([1, -1] if flips[0] else [1]) for sy in ([1, -1] if flips[1] else [1])]
    gates = []  # (position, direction)

    def gate(p, h):
        for q, g in gates:
            if math.dist(p, q) < MERGE and abs(h[0] * g[0] + h[1] * g[1]) > .86:
                return
        gates.append((p, h))

    def heading(x, y):
        length = math.hypot(x, y)
        return (x / length, y / length)

    # The lines' own points, flown as drawn there, and their mirror images.
    for sx, sy in mirrors:
        for _, _, points in lines:
            for i, p in enumerate(points):
                before, after = points[i - 1], points[(i + 1) % len(points)]
                q = (p[0] * sx, p[1] * sy, p[2])
                if inside(q, open_map) and gap(q, boxes) >= CLEAR:
                    gate(q, heading((after[0] - before[0]) * sx, (after[1] - before[1]) * sy))
    # More gates in the air around them, so that there are more ways through: the same ones on every build.
    chance = random.Random(name)
    for _ in range(5000):
        if open_map:
            x, y = chance.uniform(-7300, 7300), chance.uniform(-7300, 7300)
            z = floor + chance.uniform(250, 1700)
            # Not far out in empty air: within reach of something to fly past.
            if gap((x, y, z), boxes) > 1800:
                continue
        else:
            x, y, z = chance.uniform(-3500, 3500), chance.uniform(-3600, 3600), chance.uniform(650, 1450)
        angle = chance.uniform(0, 2 * math.pi)
        h = (math.cos(angle), math.sin(angle))
        images = [((x * sx, y * sy, z), (h[0] * sx, h[1] * sy)) for sx, sy in mirrors]
        if all(inside(q, open_map) and gap(q, boxes) >= CLEAR + 120 and all(math.dist(q, g) >= apart for g, _ in gates)
               for q, _ in images):
            for q, g in images:
                gate(q, g)

    # Every way that can be flown. A state is a gate and which way through it: forward (1) or back (-1).
    ways = {}
    for a, (p, h) in enumerate(gates):
        for b, (q, g) in enumerate(gates):
            far = math.dist(p[:2], q[:2])
            if a >= b or not SHORTEST <= far <= longest or abs(q[2] - p[2]) > CLIMB * far * .7:
                continue
            for sa in (1, -1):
                ha = (h[0] * sa, h[1] * sa)
                if ha[0] * (q[0] - p[0]) + ha[1] * (q[1] - p[1]) < -.5 * far:
                    continue
                for sb in (1, -1):
                    hb = (g[0] * sb, g[1] * sb)
                    for ka, kb in ((.4, .4), (.55, .55), (.3, .3), (.55, .3), (.3, .55)):
                        if flyable(curve(*controls(p, q, ha, hb, ka, kb)), open_map, boxes, radius):
                            ways[(a, sa, b, sb)] = (ka, kb)
                            # Flown the other way round it is the same curve.
                            ways[(b, -sb, a, -sa)] = (kb, ka)
                            break

    onward = {}
    back = {}
    for a, sa, b, sb in ways:
        onward.setdefault((a, sa), []).append((b, sb))
        back.setdefault((b, sb), []).append((a, sa))

    def reach(start, edges):
        seen, todo = {start}, [start]
        while todo:
            for n in edges.get(todo.pop(), ()):
                if n not in seen:
                    seen.add(n)
                    todo.append(n)
        return seen

    # Only what a run can go on from forever.
    core, left = set(), set(onward)
    while left:
        state = left.pop()
        ring = reach(state, onward) & reach(state, back)
        left -= ring
        if len(ring) > len(core):
            core = ring
    # A few ways out of each, as different from each other as there are.
    kept = []
    for state in sorted(core):
        a = state[0]
        nexts = [n for n in onward[state] if n in core]
        chosen = []
        while nexts and len(chosen) < MOST_WAYS:
            far = max(nexts, key=lambda n: min((math.dist(gates[n[0]][0], gates[c[0]][0]) for c in chosen),
                                               default=math.dist(gates[a][0], gates[n[0]][0])))
            chosen.append(far)
            nexts.remove(far)
        kept += [(a, state[1], b, sb) + ways[(a, state[1], b, sb)] for b, sb in chosen]
    # Trimming may have cut a way back: keep what is still joined up.
    onward, back = {}, {}
    for a, sa, b, sb, _, _ in kept:
        onward.setdefault((a, sa), []).append((b, sb))
        back.setdefault((b, sb), []).append((a, sa))
    core, left = set(), set(onward)
    while left:
        state = left.pop()
        ring = reach(state, onward) & reach(state, back)
        left -= ring
        if len(ring) > len(core):
            core = ring
    kept = [w for w in kept if (w[0], w[1]) in core and (w[2], w[3]) in core]
    used = sorted({w[0] for w in kept} | {w[2] for w in kept})
    index = {n: i for i, n in enumerate(used)}
    gates_out = [gates[n] for n in used]
    ways_out = [(index[a], sa, index[b], sb, ka, kb) for a, sa, b, sb, ka, kb in kept]

    # The first rings of a run are shifted toward their takeoff height, easing out over 4,000 uu (see Course::point),
    # so a run only begins where every way on stays clear flown like that.
    def takes_off(a, sa, gate_z, flown):
        for w in kept:
            if (w[0], w[1]) != (a, sa):
                continue
            _, _, b, sb, ka, kb = w
            (p, h), (q, g) = gates[a], gates[b]
            path = curve(*controls(p, q, (h[0] * sa, h[1] * sa), (g[0] * sb, g[1] * sb), ka, kb))
            at = flown
            for one, two in zip(path, path[1:]):
                at += math.dist(one, two)
                t = min(at / 4000, 1)
                for radius in (430, 176):  # Easy and Advanced.
                    z = two[2] + (floor + radius + 90 - gate_z) * (1 - t * t * (3 - 2 * t))
                    if gap((two[0], two[1], z), boxes) < radius + 40:
                        return False
            if at < 4000 and not takes_off(b, sb, gate_z, at):
                return False
        return True

    # Where a run can begin: a car on the floor behind a gate, already facing the way through it.
    starts = []
    for a, sa in sorted(core):
        p, h = gates[a]
        ux, uy = h[0] * sa, h[1] * sa
        for back_by in (1900, 1500, 2300):
            spot = (p[0] - ux * back_by, p[1] - uy * back_by, floor)
            if open_map:
                # On a platform, well in from its edge.
                if not any(x0 + 150 <= spot[0] <= x1 - 150 and y0 + 150 <= spot[1] <= y1 - 150 and floor - 30 <= top <= floor
                           for x0, y0, x1, y1, _, top in boxes):
                    continue
            elif not inside(spot, open_map):
                continue
            first = (p[0], p[1], floor + 520)
            if gap((spot[0], spot[1], floor + 200), boxes) < 150 or gap(first, boxes) < CLEAR:
                continue
            steps = 20
            if any(gap([(spot[0], spot[1], floor + 150)[k] * (1 - i / steps) + first[k] * i / steps for k in range(3)],
                       boxes) < 100 for i in range(steps + 1)):
                continue
            # In open air a run begins at a low gate, so that taking off from the floor changes little of the way there.
            if open_map and (p[2] > floor + 950 or not takes_off(a, sa, p[2], 0)):
                continue
            starts.append(((spot[0], spot[1]), index[a], sa))
            break
    assert starts, name + ": nowhere to start a run"
    step = max(1, len(starts) // MOST_STARTS)
    return gates_out, ways_out, starts[::step][:MOST_STARTS]


out = ["""#pragma once

// Written by tools/Build-RingsRoutes.py. Change the maps and lines there, not here.
// The maps with something in the way, or with no walls at all. Their rings fly from gate to gate along a web drawn for
// each one (see Course::extend) instead of wandering. Included by RingsTraining.h.
//
// What stands where was read off the maps in the game on December 26, 2026, by firing balls at them (the probe in
// LiveTest.inl). Boxes are kept a little simpler and larger than the real thing. A run starts behind a gate and picks
// one of the ways on from each gate it reaches. Heights are the game's own.

namespace training::rings {
namespace routes {

inline constexpr float deep = -1e5f, roof = 1e5f;
"""]


def rows(items, per):
    return ["    " + ", ".join(items[i:i + per]) + "," for i in range(0, len(items), per)]


for name, comment, solids, lines in maps:
    gates, ways, starts = web(name, solids, lines)
    out_of = {}
    for a, sa, *_ in ways:
        out_of[(a, sa)] = out_of.get((a, sa), 0) + 1
    print("%s: %d gates, %d ways (%.1f on from each), %d starts" % (name, len(gates), len(ways), len(ways) / len(out_of), len(starts)))
    out.append("// %s\ninline constexpr std::array<Solid, %d> %sSolids{{" % (comment, len(solids), name))
    out += rows(solids, 2)
    out.append("}};")
    out.append("inline constexpr std::array<Gate, %d> %sGates{{" % (len(gates), name))
    out += rows(["{%s, %.3ff, %.3ff}" % (v(p), h[0], h[1]) for p, h in gates], 3)
    out.append("}};")
    out.append("inline constexpr std::array<Way, %d> %sWays{{" % (len(ways), name))
    out += rows(["{%d, %d, %d, %d, %d, %d}" % (a, b, sa, sb, round(ka * 100), round(kb * 100)) for a, sa, b, sb, ka, kb in ways], 5)
    out.append("}};")
    out.append("inline constexpr std::array<Start, %d> %sStarts{{" % (len(starts), name))
    out += rows(["{%s, %d, %d}" % (v(spot), a, sa) for spot, a, sa in starts], 4)
    out.append("}};")
    out.append("inline constexpr Network %sWeb{%sGates, %sWays, %sStarts};\n" % (name, name, name, name))
out.append("} // namespace routes\n} // namespace training::rings\n")
open("src/RingsRoutes.h", "w", encoding="utf-8", newline="").write("\n".join(out).replace("\n", "\r\n"))
