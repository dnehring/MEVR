# SPDX-License-Identifier: MIT
"""The skycab's near-field rebuild (the owner, 2026-12-08): the parts within reach of the driver as clean geometry.

Runs on the skycar lab's handoff scene (`cockpit-handoff-v013\\Illium_Skycar_v013.blend`, local: it holds the game's
cutscene taxi) and saves a new scene; it never writes the input. Each step is a function, applied in order, so the whole
rebuild is re-run from the lab's scene after any change:

    blender -b --factory-startup <v013.blend> --python nearfield.py -- <out.blend> [step ...]

Steps (each step's own docstring says what it does; with none named, DEFAULT_STEPS in that order):
  console   the centre console spine: its faces pulled out of the cabin into their own object, mirrored about the
            console's centreline (so both halves match), smoothed with its hard edges kept; the vent recesses cut into
            it; vent 2 rebuilt as the mirror of vent 1, sunk into its recess.

The car's forward axis is +X, left is +Y (left-hand drive: the driver sits at y = +0.29), metres.
"""
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

CONSOLE_MATERIAL = 'Center console | graphite polymer.001 + source UV pearl trim'
CONSOLE_CENTRE_Y = -0.188      # the console's centreline: the two vents and the three gauges are symmetric about it
CREASE_ANGLE = math.radians(35)
COLLECTION = 'Near-field rebuild'


def log(*parts):
    print('NEARFIELD', *parts)


def rebuild_collection():
    c = bpy.data.collections.get(COLLECTION)
    if c is None:
        c = bpy.data.collections.new(COLLECTION)
        bpy.context.scene.collection.children.link(c)
    return c


def evaluated_world_mesh(obj):
    """The object's mesh as drawn at the current frame, in world space."""
    dg = bpy.context.evaluated_depsgraph_get()
    e = obj.evaluated_get(dg)
    mesh = bpy.data.meshes.new_from_object(e, preserve_all_data_layers=True, depsgraph=dg)
    mesh.transform(e.matrix_world)
    return mesh


def take_faces(car, slot):
    """Moves the cabin's faces of one material slot into a new world-space mesh; deletes them from the cabin."""
    world = evaluated_world_mesh(car)
    bm = bmesh.new()
    bm.from_mesh(world)
    bpy.data.meshes.remove(world)
    keep = [f for f in bm.faces if f.material_index != slot]
    bmesh.ops.delete(bm, geom=keep, context='FACES')
    part = bpy.data.meshes.new('Console | rebuilt')
    bm.to_mesh(part)
    bm.free()
    # Delete them from the cabin's own (rest-pose) mesh: the same faces by index order.
    bm = bmesh.new()
    bm.from_mesh(car.data)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.material_index == slot], context='FACES')
    bm.to_mesh(car.data)
    bm.free()
    return part


def mirror_error(mesh, centre_y):
    """How far the mesh is from symmetric about y = centre_y: the worst and mean distance from a vertex's mirror image
    to the nearest vertex, in metres."""
    tree = KDTree(len(mesh.vertices))
    for i, v in enumerate(mesh.vertices):
        tree.insert(v.co, i)
    tree.balance()
    d = [tree.find(Vector((v.co.x, 2 * centre_y - v.co.y, v.co.z)))[2] for v in mesh.vertices]
    return max(d), sum(d) / len(d)


def finish_hard_surface(obj, bevel=0.003):
    """Keeps the silhouette: a small bevel on the hard edges (they catch a crisp highlight, as a moulded part does),
    then weighted normals so each panel shades flat and clean instead of the low-poly mesh's smeared gradients."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0005)
    bm.to_mesh(obj.data)
    bm.free()
    b = obj.modifiers.new('edge bevel', 'BEVEL')
    b.width, b.segments, b.limit_method, b.angle_limit = bevel, 2, 'ANGLE', CREASE_ANGLE
    b.harden_normals = True
    b.use_clamp_overlap = True
    w = obj.modifiers.new('panels', 'WEIGHTED_NORMAL')
    w.keep_sharp = True
    w.mode = 'FACE_AREA'
    apply_modifiers(obj)
    for p in obj.data.polygons:
        p.use_smooth = True


def apply_modifiers(obj):
    dg = bpy.context.evaluated_depsgraph_get()
    e = obj.evaluated_get(dg)
    mesh = bpy.data.meshes.new_from_object(e, preserve_all_data_layers=True, depsgraph=dg)
    old = obj.data
    obj.modifiers.clear()
    obj.data = mesh
    bpy.data.meshes.remove(old)


def boolean_cut(target, cutter):
    mod = target.modifiers.new('cut ' + cutter.name, 'BOOLEAN')
    mod.object = cutter
    mod.operation = 'DIFFERENCE'
    mod.solver = 'EXACT'
    apply_modifiers(target)


def surface_frame(obj, point):
    """The closest point on obj to `point` and the surface normal there (world space)."""
    inv = obj.matrix_world.inverted()
    ok, loc, normal, _ = obj.closest_point_on_mesh(inv @ point)
    if not ok:
        raise RuntimeError('no surface near ' + str(point))
    return obj.matrix_world @ loc, (obj.matrix_world.to_3x3() @ normal).normalized()


def mirror_object(src, name, centre_y):
    mesh = evaluated_world_mesh(src)
    mesh.transform(Matrix.Translation((0, centre_y, 0)) @ Matrix.Scale(-1, 4, (0, 1, 0)) @ Matrix.Translation((0, -centre_y, 0)))
    mesh.flip_normals()
    obj = bpy.data.objects.new(name, mesh)
    return obj


def step_console():
    scene = bpy.context.scene
    col = rebuild_collection()
    car = bpy.data.objects['Cinematic skycar']
    slot = next(i for i, m in enumerate(car.data.materials) if m and m.name == CONSOLE_MATERIAL)
    mesh = take_faces(car, slot)
    for m in car.data.materials:
        mesh.materials.append(m)
    before = len(mesh.polygons)
    worst, mean = mirror_error(mesh, CONSOLE_CENTRE_Y)
    console = bpy.data.objects.new('Console | rebuilt', mesh)
    col.objects.link(console)
    finish_hard_surface(console)
    log('console', before, 'faces ->', len(console.data.polygons), f'with bevelled edges; mirror error worst {worst * 1000:.1f} mm, mean {mean * 1000:.1f} mm')

    # The vents: vent 1 (the driver's side, +Y of the centreline) stays; vent 2 becomes its mirror.
    parts = bpy.data.collections['Dash inserts - pass 02'].objects
    vent1 = [parts[f'Console vent 1 {k}'] for k in ('rim', 'inset', 'blades')]
    vent2 = [parts[f'Console vent 2 {k}'] for k in ('rim', 'inset', 'blades')]
    rim_mesh = evaluated_world_mesh(vent1[0])
    centre = sum((v.co for v in rim_mesh.vertices), Vector()) / len(rim_mesh.vertices)
    radius = max((v.co - centre).length for v in rim_mesh.vertices)
    bpy.data.meshes.remove(rim_mesh)
    mirror_centre = Vector((centre.x, 2 * CONSOLE_CENTRE_Y - centre.y, centre.z))
    depth = 0.018
    for c in (centre, mirror_centre):
        point, normal = surface_frame(console, c)
        cutter_mesh = bpy.data.meshes.new('vent cutter')
        bm = bmesh.new()
        bmesh.ops.create_cone(bm, cap_ends=True, segments=48, radius1=radius * 0.86, radius2=radius * 0.86, depth=depth * 2)
        bm.to_mesh(cutter_mesh)
        bm.free()
        cutter = bpy.data.objects.new('vent cutter', cutter_mesh)
        scene.collection.objects.link(cutter)
        cutter.matrix_world = Matrix.Translation(point) @ normal.to_track_quat('Z', 'Y').to_matrix().to_4x4()
        bpy.context.view_layer.update()
        boolean_cut(console, cutter)
        bpy.data.objects.remove(cutter)
    # The vent's parts sink so the rim sits in the recess's lip rather than on the surface.
    point, normal = surface_frame(console, centre)
    sink = Matrix.Translation(-normal * depth * 0.45)
    for src in vent1:
        src.matrix_world = sink @ src.matrix_world
    for old in vent2:
        bpy.data.objects.remove(old)
    bpy.context.view_layer.update()
    for src, kind in zip(vent1, ('rim', 'inset', 'blades')):
        twin = mirror_object(src, f'Console vent 2 {kind}', CONSOLE_CENTRE_Y)
        twin.data.materials.clear()
        for m in src.data.materials:
            twin.data.materials.append(m)
        col.objects.link(twin)
    log('vents: recess radius', round(radius * 0.86, 4), 'depth', depth, '; vent 2 mirrored from vent 1 about y =', CONSOLE_CENTRE_Y)


DASH_MATERIAL = 'Dash | recessed steering hub surround'
CENTRE_Y = -0.187              # the cabin's visual centreline: console, gauges, vents and the triangle inserts
NOTCH_HALF = 0.17             # the game's gauge recess spans this far either side of the centreline (sections, 2026-12-08)
FLOOR_X0 = 0.30               # the cabin floor, front to back: a few large triangles, cut by x they left a flat wedge
FLOOR_TOP = 0.42              # floor faces below this: the floor lies at 0.32 m, the long seat cushions over it at 0.50
FLOOR_FACING = 0.8            # facing up at least this much
FLOOR_X1 = 2.70               # forward to under the dash
FLOOR_HALF = 0.75             # out to this far either side of the centreline (the console's own width left out)
FLOOR_FINISHES = {   # name, colour, roughness, rib pitch (m)
    'weave': ('Near-field | woven floor mat', (0.06, 0.058, 0.06), 0.8, 0.006),
    'rib': ('Near-field | ribbed rubber liner', (0.04, 0.04, 0.043), 0.6, 0.008),
}
FLOOR_FINISH = 'weave'        # the owner's pick, 2026-12-09
DOOR_TRIM = 'Left door - fitted inner leading edge'   # the taxi door's inner trim: roof rail, sill rail, ledge
DOOR_CLEAR = 0.03             # the dash keeps this far from it, as the game's dash did (2.6-4 cm)
DOOR_DROP = 0.01              # its end slices run straight on from the last whose crest is still level within this
DOOR_LEVELS = 1               # its subdivision (2 looked the same and cost 8,700 vertices of the game's 65,536)
DOOR_CREASE_ANGLE = 40        # edges sharper than this (degrees) stay crisp, as do the edges marked sharp
SLEEVE_EXPOSE = 0.045         # the hub's metal front left bare this deep, the leather sleeve's lip there: the collar
                              # covers about the back half of what shows of the hub (owner, 2026-12-09)
SLEEVE_BEVEL_OUT = 0.016      # the bevel steps out this far from the housing
SLEEVE_BEVEL_RUN = 0.014      # over this distance back
SLEEVE_FOOT = 0.035           # then flares as a cone onto the dash, its footprint this much wider again
SLEEVE_BURY = 0.006           # and on this far behind the dash's surface
SLEEVE_MAX_BACK = 0.50        # the dash lies about 37 cm behind the cone's footprint over the hub's top
SLEEVE_OUTLINE_FAIR = 40      # Taubin passes that fair the housing's outline into one curve
SLEEVE_OUTLINE_REACH = 6      # over this many outline samples each way
SLEEVE_POINTS = 128           # outline samples round the housing (smooth shading carries the curve between them)
SLEEVE_BEVEL_RINGS = 6
SLEEVE_TUBE_RINGS = 12
SLEEVE_THICKNESS = 0.002
SLEEVE_STITCH_AT = 0.30       # the stitch line this fraction of the way down the bevel
HUB_TINT = (0.42, 0.42, 0.44) # the hub housing's colour times this: a charcoal, not a pale alloy
HUB_ROUGHNESS = 0.72          # satin: no crisp highlights on its edges
HUB_SPECULAR = 0.18
PATCH_PLANE_SLOPE = 0.65      # the spine's top rises at this slope (z over x), as the dash face does near it
PATCH_CLEAR = 0.02            # the leather patch starts this far past the vents and ends this far below the gauge pocket
PATCH_HALF_REAR = 0.060       # its half width on the spine's top (the parting lines are at 0.095)
PATCH_HALF_TOP = 0.034        # and below the gauge pocket
PATCH_NARROW_FROM = 0.30      # it narrows between these fractions of its length
PATCH_NARROW_TO = 0.85
PATCH_HEIGHT = 0.004          # the pillow's height at its middle
PATCH_SINK = 0.0008           # its edge tucked this far under the surface (no gap)
PATCH_ALONG = 80              # the pillow's grid (a 4 mm swell needs no finer)
PATCH_ACROSS = 16
PATCH_STITCH_T = 0.80         # the stitch line, as a fraction of the half width from the middle
PATCH_STITCH_MIN_HALF = 0.012 # no stitching where the rounded ends get narrower than this
PATCH_STITCH_LEN = 0.0035     # each stitch 3.5 mm long, 1 mm wide, 2 mm apart
PATCH_STITCH_WIDTH = 0.001
PATCH_STITCH_GAP = 0.002
PATCH_STITCH_LIFT = 0.0003
PATCH_COLOURWAYS = {          # (leather name, colour, roughness), (stitching name, colour, roughness)
    'pearl': (('Near-field | pearl leather', (0.78, 0.76, 0.72), 0.5), ('Near-field | graphite thread', (0.05, 0.05, 0.055), 0.6)),
    'graphite': (('Near-field | graphite leather', (0.045, 0.045, 0.05), 0.5), ('Near-field | pearl thread', (0.8, 0.78, 0.74), 0.55)),
}
PATCH_COLOURWAY = 'graphite'   # the owner's pick, 2026-12-09
TRIM_TOP_CLEAR = 0.10         # the trim pattern stays off the console's top and the dash face above it (the patch's)
TRIM_REACH = 0.03             # a dash point within this of the game's console or stalk takes its trim pattern
CONSOLE_EDGE_HALF = 0.095     # where the spine's top face turns into its sides (probe, 2026-12-08)
GROOVE_ABOVE_KNEE = 2         # the parting line runs this many samples above where the dash curls under
GROOVE_CORNER = 6             # its corner's radius, in slices and samples (about 8 cm)
GROOVE_WIDTH = 0.007          # 7 mm wide
GROOVE_DEPTH = 0.004          # 4 mm deep
GROOVE_CUTS = 10              # the dash refined round it, so its shoulders are crisp (about 1.2 mm)
GROOVE_DEPTH_SMOOTH = 2       # passes averaging the press depth over neighbours (no stepping along the walls)
GROOVE_BAKE = True            # pressed into a copy and baked into the dash's normal map (step 'bake'), not its geometry:
                              # in the geometry it cost 108,000 of the game mesh's 65,536 vertices
BAKE_SIZE = (2048, 1024)      # the normal map, over the dash's grid UVs (about 1 mm a texel: the groove 7 wide)
BAKE_REACH = 0.008            # the bake's rays: from this far above the dash, this far each way
BAKE_IMAGE = 'Dash_Groove_Normal'
BAKE_ALBEDO = 'Dash_Diffuse'   # the dash's colour with the console's trim pattern, for the game (export_taxi.py)
CONSOLE_TOP_HALF = 0.17       # the console spine, sides and all: its base is 0.167 either side of the centreline (probe, 2026-12-08)
KNEE_DESCENT = 55             # degrees: where a profile dips more steeply than this, the dash's lower edge starts to curl under
CONSOLE_RAYS = 90             # rays down the console's top and front, per slice
CONSOLE_END_X = 2.04          # the game's console block ends on a straight edge across here, at z 0.63 (probe, 2026-12-09)
CONSOLE_END_REACH = 0.03      # a console slice's run is carried on to it when it falls short by less than this
CONSOLE_BOTTOM = math.radians(-70)   # how far down they reach: the console's front meets the floor at about -64 degrees
FILLET_HALF = 0.28            # the fillet's box: this far either side of the centreline (the spine's base is 0.17)
FILLET_TOP = 0.95             # up to this height (below the gauge pocket and the lip)
FILLET_BACK = 2.06            # from this x forward (the spine's rear end and its vents stay as they are)
FILLET_PASSES = 160
STALK_HALF = 0.03             # the stalk on the console's top: this narrow, from x 2.32 up


def is_stalk(p):
    return p.x > 2.32 and abs(p.y - CENTRE_Y) < STALK_HALF


EYE = Vector((1.75, 0, 1.15))  # the sampling rays' origin in each slice (y set per slice): behind and above the dash


def preview_material(name, rgb, roughness):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    bsdf.inputs['Base Color'].default_value = (*rgb, 1)
    bsdf.inputs['Roughness'].default_value = roughness
    m.diffuse_color = (*rgb, 1)
    return m


def smoothstep(e0, e1, x):
    t = min(1.0, max(0.0, (x - e0) / (e1 - e0)))
    return t * t * (3 - 2 * t)


def fillet_join(bm, passes=FILLET_PASSES):
    """Where the console spine meets the dash: the slices leave a crease where the spine's sides and top corners run into
    the dash's underside (a slice can only cut a wall, never round it). A Taubin smoothing in 3D (slices free to bend),
    weighted to the junction's box, turns that crease into a fillet without shrinking the spine or the dash as a whole."""
    weight = {}
    for v in bm.verts:
        if v.is_boundary or not v.link_edges:
            continue
        p = v.co
        w = (1 - smoothstep(FILLET_HALF - 0.08, FILLET_HALF, abs(p.y - CENTRE_Y)))
        w *= 1 - smoothstep(FILLET_TOP - 0.06, FILLET_TOP, p.z)
        w *= smoothstep(FILLET_BACK, FILLET_BACK + 0.06, p.x)
        if w > 0.01:
            weight[v] = w
    for k in range(2 * passes):
        lam = 0.5 if k % 2 == 0 else -0.53
        moved = {}
        for v, w in weight.items():
            ring = [e.other_vert(v).co for e in v.link_edges]
            avg = sum(ring, Vector()) / len(ring)
            moved[v] = v.co + (avg - v.co) * (lam * w)
        for v, p in moved.items():
            v.co = p
    log('dash fillet at the console:', len(weight), 'vertices relaxed over', passes, 'Taubin passes')


def step_dash(stations=70, angles=60, top=math.radians(10), bottom=math.radians(-55), smooth=6, edge_window=21, edge_passes=60):
    """The dash as a symmetric surface: its profile sampled in vertical slices across the passenger half (no hub
    pocket there), smoothed, and mirrored onto the driver's half. The old dash faces leave the cabin."""
    from mathutils.bvhtree import BVHTree
    col = rebuild_collection()
    car = bpy.data.objects['Cinematic skycar']
    slot = next(i for i, m in enumerate(car.data.materials) if m and m.name == DASH_MATERIAL)
    old = take_faces(car, slot)
    ys = [v.co.y for v in old.vertices]
    half_p, half_d = CENTRE_Y - min(ys), max(ys) - CENTRE_Y
    half = min(half_p, half_d)
    tree = BVHTree.FromPolygons([v.co for v in old.vertices], [p.vertices for p in old.polygons])
    bpy.data.meshes.remove(old)
    # The console spine flows into the dash (the owner, 2026-12-08). Its top rises at the dash slope's own angle, so
    # within CONSOLE_TOP_HALF of the centreline the dash's profile carries on down the console's top and front instead
    # of curling under: one moulded surface. The stalk on its top (a 16 mm ridge up to the old gauges) is left out.
    cslot = next(i for i, m in enumerate(car.data.materials) if m and m.name == CONSOLE_MATERIAL)
    world = evaluated_world_mesh(car)
    cpolys = [list(p.vertices) for p in world.polygons if p.material_index == cslot and not is_stalk(p.center)]
    con_tree = BVHTree.FromPolygons([v.co.copy() for v in world.vertices], cpolys)
    bpy.data.meshes.remove(world)

    def junction(y):
        """Off: the centre gauge housing (step 'gauges') replaces the game's notch round the console. Kept as the hook for
        a band that must keep the game's shape: 1 inside it, 0 outside."""
        return 0.0

    def arc(poly):
        acc = [0.0]
        for a, b in zip(poly, poly[1:]):
            acc.append(acc[-1] + (b - a).length)
        return acc

    def at(poly, acc, s):
        s = min(max(s, 0), acc[-1])
        k = max(i for i in range(len(acc)) if acc[i] <= s) if s < acc[-1] else len(acc) - 2
        k = min(k, len(poly) - 2)
        t = (s - acc[k]) / max(acc[k + 1] - acc[k], 1e-9)
        return poly[k].lerp(poly[k + 1], t)

    def nearest_s(poly, acc, q):
        best = (1e9, 0.0)
        for k in range(len(poly) - 1):
            a, b = poly[k], poly[k + 1]
            ab = b - a
            t = max(0, min(1, (q - a).dot(ab) / max(ab.length_squared, 1e-12)))
            d = (a + ab * t - q).length
            if d < best[0]:
                best = (d, acc[k] + t * (acc[k + 1] - acc[k]))
        return best[1]

    def moving_average(points, window=9):
        out = []
        for i in range(len(points)):
            lo, hi = max(0, i - window // 2), min(len(points), i + window // 2 + 1)
            out.append(sum(points[lo:hi], Vector()) / (hi - lo))
        return out

    def half_profiles(slices):
        """One half's slices, outer edge (i = 0) to the centreline (i = stations): each the dash's profile from the
        lip's crest down to its bottom edge, resampled evenly, with both ends smoothed across the slices."""
        runs = []
        for y in slices:
            origin = Vector((EYE.x, y, EYE.z))
            best, cur = [], []
            for j in range(angles + 1):
                t = top + (bottom - top) * j / angles
                hit = tree.ray_cast(origin, Vector((math.cos(t), 0, math.sin(t))), 2.0)[0]
                if hit:
                    cur.append(hit.copy())
                else:
                    best, cur = (cur if len(cur) > len(best) else best), []
            best = cur if len(cur) > len(best) else best
            if len(best) >= 4:
                crest = max(range(len(best) // 2 + 1), key=lambda k: best[k].z)   # the lip: the profile's highest point
                best = best[crest:]
            runs.append(best)
        # A slice that missed the dash (at the door) takes its inner neighbour's profile, moved to its own plane.
        for i in reversed(range(len(runs) - 1)):
            if len(runs[i]) < 4:
                dy = slices[i] - slices[i + 1]
                runs[i] = [Vector((p.x, p.y + dy, p.z)) for p in runs[i + 1]]
        # The gauge recess: inside NOTCH_HALF of the centreline the game's dash dips into a recess round the gauges and
        # the console column. The two halves meet across it instead (the owner, 2026-12-08): those slices take the
        # profile of the nearest slice outside the recess, moved to their own plane; the gauges come through it.
        outside = [i for i, y in enumerate(slices) if abs(y - CENTRE_Y) >= NOTCH_HALF]
        for i, y in enumerate(slices):
            if abs(y - CENTRE_Y) < NOTCH_HALF and outside:
                k = min(outside, key=lambda o: abs(slices[o] - y))
                runs[i] = [Vector((p.x, p.y + y - slices[k], p.z)) for p in runs[k]]
        # Over the console: the profile down to its knee (where the dash's lower edge starts to curl under), then on down
        # the console's top and front. Its first `angles` rows span the same length as an ordinary profile (so the rows
        # line up across the console's edge); the rest are extra rows, at the same spacing, that only these slices have.
        span = {}
        for i, y in enumerate(slices):
            if abs(y - CENTRE_Y) >= CONSOLE_TOP_HALF or len(runs[i]) < 4:
                continue
            prof = runs[i]
            knee = len(prof) - 1
            for k in range(1, len(prof)):
                d = prof[k] - prof[k - 1]
                if math.degrees(math.atan2(-d.z, abs(d.x) + 1e-9)) > KNEE_DESCENT:
                    knee = k - 1
                    break
            kp = prof[knee]
            origin = Vector((EYE.x, y, EYE.z))
            a0 = math.atan2(kp.z - EYE.z, kp.x - EYE.x)
            cont = []
            for j in range(1, CONSOLE_RAYS + 1):
                t = a0 + (CONSOLE_BOTTOM - a0) * j / CONSOLE_RAYS
                hit = con_tree.ray_cast(origin, Vector((math.cos(t), 0, math.sin(t))), 2.0)[0]
                if hit and hit.x < kp.x - 0.005:
                    cont.append(hit.copy())
            if len(cont) >= 3:
                # The game's console block ends on one straight edge across (x CONSOLE_END_X): the last ray that
                # still hits it falls short of that edge by a different amount in each slice, so each run is carried
                # on straight to it (when that is near), and the runs all end on the same line.
                a, b = cont[-2], cont[-1]
                if b.x > CONSOLE_END_X and a.x - b.x > 1e-6:
                    end = b + (b - a) * ((b.x - CONSOLE_END_X) / (a.x - b.x))
                    if (end - b).length < CONSOLE_END_REACH:
                        cont.append(end)
                span[i] = arc(prof)[-1]
                runs[i] = prof[:knee + 1] + cont
        accs = [arc(r) for r in runs]
        ends = [at(r, acc, span[i]) if i in span else r[-1] for i, (r, acc) in enumerate(zip(runs, accs))]
        tops = [t.lerp(r[0], junction(r[0].y)) for t, r in zip(moving_average([r[0] for r in runs], edge_window), runs)]
        bottoms = [b.lerp(e, junction(e.y)) for b, e in zip(moving_average(ends, edge_window), ends)]
        out = []
        starts = [nearest_s(r, acc, t0) for r, acc, t0 in zip(runs, accs, tops)]
        # Every console slice gets the same number of rows down to its end (the rows spaced evenly from where the
        # ordinary profile's length ends to the run's end), so the surface ends on one clean edge, not a sawtooth.
        common = max((int(round((accs[i][-1] - starts[i] - span[i]) / (span[i] / angles))) for i in span), default=0)
        for i, (r, acc, t0, b0) in enumerate(zip(runs, accs, tops, bottoms)):
            s0 = starts[i]
            if i in span:
                length = span[i]
                rest = max(0.0, acc[-1] - s0 - length)
                out.append([at(r, acc, s0 + length * j / angles) for j in range(angles + 1)] +
                           [at(r, acc, s0 + length + rest * k / common) for k in range(1, common + 1)])
            else:
                s1 = nearest_s(r, acc, b0)
                out.append([at(r, acc, s0 + (s1 - s0) * j / angles) for j in range(angles + 1)])
        return out

    step = half / stations
    extra = max(0, math.ceil((half_d - half) / step - 0.25))   # the driver half reaches further (the taxi is asymmetric)
    passenger = half_profiles([CENTRE_Y - half * (1 - i / stations) for i in range(stations + 1)])
    driver = half_profiles([CENTRE_Y + half + step * k for k in range(extra, 0, -1)] +
                           [CENTRE_Y + half * (1 - i / stations) for i in range(stations + 1)])
    outer, driver = driver[:extra], driver[extra:]
    # The driver's half is the passenger's mirrored (symmetric through the middle), blending into the driver side's
    # own profile over the outer 30% so it still meets the taxi's (asymmetric) door and pillar.
    blended = []
    for i in range(stations + 1):
        d = 1 - i / stations
        w = min(1, max(0, (d - 0.7) / 0.3))
        w = w * w * (3 - 2 * w)
        # Round the console the dash stays the game's own shape (not mirrored), so the game's junction faces fit.
        w = max(w, junction(driver[i][0].y))
        row = []
        for j, p in enumerate(passenger[i]):
            q = driver[i][j] if j < len(driver[i]) else None
            m = Vector((p.x, 2 * CENTRE_Y - p.y, p.z))
            v = m.lerp(q, w) if q is not None else m
            v.y = m.y
            row.append(v)
        blended.append(row)
    rows = passenger + [blended[i] for i in reversed(range(stations))] + list(reversed(outer))
    # The door: the game's dash stops short of the driver door's trim, cut back about 3 cm clear of it (so they never
    # meet), and the outer slices above filled that notch in and bulged into the trim (the owner, 2026-12-09). The
    # dash ends instead at the last slice that keeps DOOR_CLEAR from the trim everywhere, capped flat in its plane. Cut
    # before the smoothing below, so the rows next to the end are not drawn toward the cut-away bulge: the end keeps the
    # game's own profile and a crisp edge.
    trim_obj = bpy.data.objects.get(DOOR_TRIM)
    cut = 0
    if trim_obj:
        tm = evaluated_world_mesh(trim_obj)
        trim_tree = BVHTree.FromPolygons([v.co for v in tm.vertices], [p.vertices for p in tm.polygons])
        bpy.data.meshes.remove(tm)
        # The outermost slices graze the game's own chamfered end, so their crest falls away (1.007 to 0.906 m over the
        # last 4 cm) and the end rolled over: past the last slice whose crest still holds level (within DOOR_DROP of
        # its inner neighbour), the slices take its profile, moved to their own planes - the dash runs straight to its cut.
        def clear(r):
            return min((trim_tree.find_nearest(p)[3] or 1) for p in r) >= DOOR_CLEAR
        while len(rows) > stations and not clear(rows[-1]):   # first where the end lies, then straighten up to it
            rows.pop()
            cut += 1
        k = len(rows) - 1
        while k > stations and rows[k - 1][0].z - rows[k][0].z > DOOR_DROP:
            k -= 1
        straight = len(rows) - 1 - k
        for i in range(k + 1, len(rows)):
            dy = rows[i][0].y - rows[k][0].y
            rows[i] = [Vector((p.x, p.y + dy, p.z)) for p in rows[k][:len(rows[i])]] + rows[i][len(rows[k]):]
        while len(rows) > stations and min((trim_tree.find_nearest(p)[3] or 1) for p in rows[-1]) < DOOR_CLEAR:
            rows.pop()
            cut += 1
        log('door:', straight, 'end slices straightened from y', f'{rows[k][0].y:.3f}' if k < len(rows) else '-')
    log('door:', cut, f'outer slices cut, the dash ending at y {rows[-1][0].y:.3f}, at least {DOOR_CLEAR * 100:.0f} cm',
        'from', DOOR_TRIM if trim_obj else '(no door trim)')
    # The lip (row 0) and the bottom edge (the last row) are edges, outside the grid smoothing below: smooth them hard
    # along the slices first, with the next rows following, so the crest and its piping run as one clean curve.
    for j_edge, inward in ((0, 1), (angles, -1)):
        for _ in range(edge_passes):
            nxt = [r[j_edge].copy() for r in rows]
            for i in range(1, len(rows) - 1):
                nxt[i] = rows[i][j_edge].lerp((rows[i - 1][j_edge] + rows[i + 1][j_edge]) / 2, 0.5)
                nxt[i].y = rows[i][j_edge].y
            for i in range(len(rows)):
                delta = nxt[i] - rows[i][j_edge]
                delta *= 1 - junction(rows[i][j_edge].y)   # round the console the edges keep the game's shape
                rows[i][j_edge] = rows[i][j_edge] + delta
                for k in range(1, 4):   # the next rows in take a fading share of the move
                    rows[i][j_edge + inward * k] += delta * (1 - k / 4)
                    rows[i][j_edge + inward * k].y = rows[i][j_edge].y
    # Smooth the samples across slices and along each profile: the game mesh's facets become a continuous surface.
    for _ in range(smooth):
        nxt = [[p.copy() for p in r] for r in rows]
        for i in range(1, len(rows) - 1):
            for j in range(1, len(rows[i]) - 1):
                ring = [rows[i][j - 1], rows[i][j + 1]]
                ring += [rows[k][j] for k in (i - 1, i + 1) if j < len(rows[k])]
                if len(ring) < 4 and j > angles:
                    ring = [rows[i][j - 1], rows[i][j + 1]]          # the console's edge: along its profile only
                avg = sum(ring, Vector()) / len(ring)
                share = 0.5 * (1 - junction(rows[i][j].y))   # unsmoothed round the console: on the game's surface
                nxt[i][j] = rows[i][j].lerp(avg, share)
                nxt[i][j].y = rows[i][j].y   # slices stay planar
        rows = nxt
    dropped = extra
    grid = rows
    spacing = 2 * half / (2 * stations)
    bm = bmesh.new()
    verts = [[bm.verts.new(p) if p else None for p in r] for r in grid]
    uv = bm.loops.layers.uv.new('UVMap')
    for i in range(len(grid) - 1):
        for j in range(min(len(grid[i]), len(grid[i + 1])) - 1):
            q = [verts[i][j], verts[i + 1][j], verts[i + 1][j + 1], verts[i][j + 1]]
            if not all(q):
                continue
            if max((q[k].co - q[(k + 1) % 4].co).length for k in range(4)) > 6 * spacing:
                continue  # an occlusion step between samples, not surface
            f = bm.faces.new(q)
            for loop, (a, b) in zip(f.loops, ((i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1))):
                loop[uv].uv = (a / (len(grid) - 1), 1 - b / angles)
    fillet_join(bm)
    GROOVE_PATHS[:] = groove_paths(grid, verts, angles)
    # The end at the door: the last slice's profile closed by a flat cap in its own plane, its rim a hard edge.
    rim = [v for v in verts[-1][:angles + 1] if v]
    cap = []
    if cut and len(rim) >= 3:
        rim_edges = [bm.edges.get((a, b)) for a, b in zip(rim, rim[1:])]
        closing = bm.edges.new((rim[-1], rim[0]))
        filled = bmesh.ops.triangle_fill(bm, use_beauty=True, use_dissolve=False, edges=[e for e in rim_edges if e] + [closing])
        cap = [f for f in filled['geom'] if isinstance(f, bmesh.types.BMFace)]
        for e in rim_edges + [closing]:
            if e:
                e.smooth = False
    bm.normal_update()
    for f in bm.faces:   # face the cabin
        if f in cap:
            if f.normal.y < 0:
                f.normal_flip()   # the end cap faces the door
        elif f.normal.dot(Vector((EYE.x, f.calc_center_median().y, EYE.z)) - f.calc_center_median()) < 0:
            f.normal_flip()
    mesh = bpy.data.meshes.new('Dash | rebuilt')
    bm.to_mesh(mesh)
    bm.free()
    mesh.materials.append(preview_material('Near-field | graphite polymer', (0.035, 0.036, 0.04), 0.55))
    for p in mesh.polygons:
        p.use_smooth = True
    dash = bpy.data.objects.new('Dash | rebuilt', mesh)
    col.objects.link(dash)
    capture_trim_source(car, cslot)   # before they go: their white trim pattern carries onto the new surface
    # The console's own faces that the rebuilt surface now covers go, and the stalk; its sides further out stay.
    covered = BVHTree.FromPolygons([v.co for v in mesh.vertices], [p.vertices for p in mesh.polygons])
    world = evaluated_world_mesh(car)
    gone_idx = {p.index for p in world.polygons if p.material_index == cslot
                and (is_stalk(p.center) or (covered.find_nearest(p.center)[3] or 1) < 0.008)}
    bpy.data.meshes.remove(world)
    bm = bmesh.new()
    bm.from_mesh(car.data)
    bm.faces.ensure_lookup_table()
    bmesh.ops.delete(bm, geom=[bm.faces[k] for k in gone_idx], context='FACES')
    bm.to_mesh(car.data)
    bm.free()
    log('console spine:', len(gone_idx), 'of its faces now covered by the dash surface (or the stalk) removed')
    for driver, passenger in (('Driver display | fitted lower-profile bezel', 'Passenger display | fitted lower-profile bezel'),
                              ('Driver triangular dash insert', 'Passenger triangular dash insert')):
        src = bpy.data.objects[passenger]
        twin = mirror_object(src, driver, CENTRE_Y)
        for m in src.data.materials:
            twin.data.materials.append(m)
        old_obj = bpy.data.objects[driver]
        bpy.data.objects.remove(old_obj)
        twin.name = driver
        col.objects.link(twin)
    # The amber lip piping: the old tube and its satin surround followed the old lip; a new tube runs along the new
    # lip's crest (the grid's first row), with the same amber diffuser material, so the glow line stays.
    old_piping = bpy.data.objects.get('Upper dash lip | continuous amber piping')
    amber = next((m for m in (old_piping.data.materials if old_piping else []) if m and 'amber' in m.name.lower()), None)
    if old_piping:
        bpy.data.objects.remove(old_piping)
    crest = [r[0] for r in grid]
    curve = bpy.data.curves.new('Dash lip piping | rebuilt', 'CURVE')
    curve.dimensions = '3D'
    spline = curve.splines.new('POLY')
    spline.points.add(len(crest) - 1)
    for pt, p in zip(spline.points, crest):
        q = p + Vector((-0.004, 0, 0.002))   # just proud of the surface, on the cabin side of the crest
        pt.co = (q.x, q.y, q.z, 1)
    curve.bevel_depth = 0.0035
    curve.bevel_resolution = 3
    curve.use_fill_caps = True
    piping = bpy.data.objects.new('Dash lip piping | rebuilt', curve)
    col.objects.link(piping)
    bpy.context.view_layer.update()
    piping_mesh = evaluated_world_mesh(piping)
    bpy.data.objects.remove(piping)
    piping = bpy.data.objects.new('Dash lip piping | rebuilt', piping_mesh)
    piping_mesh.materials.clear()
    piping_mesh.materials.append(amber or preview_material('Near-field | amber diffuser', (1.0, 0.45, 0.1), 0.3))
    for p in piping_mesh.polygons:
        p.use_smooth = True
    col.objects.link(piping)
    log('lip piping:', len(piping_mesh.vertices), 'vertices along', len(crest), 'crest points; material', amber.name if amber else 'preview')
    log('dash:', len(mesh.vertices), 'vertices,', len(mesh.polygons), 'faces, symmetric about y =', CENTRE_Y,
        f'over {2 * half:.3f} m, {dropped} native slices added at the driver door; driver bezel and insert mirrored from the passenger side')


def step_door():
    """The owner, 2026-12-09: the taxi door's inner trim (the roof rail's sweep, the sill rail and its ledge) is low
    poly, its long curves visibly faceted. It is subdivided (Catmull-Clark, DOOR_LEVELS) with its hard edges creased:
    the profile's corners stay crisp while the curves along its length run smooth. Applied ahead of its armature, so
    it still moves with the door; vertex groups and bevel weights carry through."""
    o = bpy.data.objects.get(DOOR_TRIM)
    if o is None:
        log('door trim: no', DOOR_TRIM, '; skipped')
        return
    me = o.data
    before = len(me.polygons)
    bm = bmesh.new()
    bm.from_mesh(me)
    crease = bm.edges.layers.float.get('crease_edge') or bm.edges.layers.float.new('crease_edge')
    hard = 0
    for e in bm.edges:
        sharp = not e.smooth or (len(e.link_faces) == 2 and math.degrees(e.calc_face_angle(0)) > DOOR_CREASE_ANGLE)
        e[crease] = 1.0 if sharp else 0.0
        hard += sharp
    bm.to_mesh(me)
    bm.free()
    sub = o.modifiers.new('MEVR smooth', 'SUBSURF')
    sub.levels = sub.render_levels = DOOR_LEVELS
    sub.use_creases = True
    sub.boundary_smooth = 'PRESERVE_CORNERS'
    while o.modifiers[0] != sub:
        with bpy.context.temp_override(object=o, active_object=o):
            bpy.ops.object.modifier_move_up(modifier=sub.name)
    with bpy.context.temp_override(object=o, active_object=o, selected_objects=[o]):
        bpy.ops.object.modifier_apply(modifier=sub.name)
    me = o.data
    for p in me.polygons:
        p.use_smooth = True
    log('door trim:', before, '->', len(me.polygons), 'faces,', hard, 'hard edges creased; groups', len(o.vertex_groups),
        '; modifiers', [m.type for m in o.modifiers])


GAUGES = (  # (bezel object, halo object) of the three centre gauges; the upper one is the reference
    ('Upper center gauge | seated bezel', 'Upper center dial | projected halo'),
    ('Driver center gauge | seated bezel', 'Left center dial | projected halo'),
    ('Passenger center gauge | seated bezel', 'Right center dial | projected halo'),
)
GAUGE_SHOW = 0.012         # a gauge's barrel shows at least this much in front of the dash all round
GAUGE_RECESS_DEPTH = 0.015 # the pocket round the gauge cluster: how deep
GAUGE_RECESS_MARGIN = 0.016  # how far outside each barrel its outline runs
GAUGE_RECESS_DRAFT = 0.002  # the pocket's walls lean in by this much down to the floor
GAUGE_RECESS_POINTS = 160  # points round the outline
GAUGE_RING_WIDTH = 0.007   # the trim ring round the pocket's rim
GAUGE_RING_LIFT = 0.0015   # how far it stands proud of the dash
DRIVER_EYE = Vector((1.644, 0.289, 1.275))


def gauge_frame(obj):
    """A round part's centre, facing (the area-weighted normal of its faces toward the driver) and outer radius."""
    mesh = evaluated_world_mesh(obj)
    pts = [v.co.copy() for v in mesh.vertices]
    centre = sum(pts, Vector()) / len(pts)
    n = Vector()
    for p in mesh.polygons:
        if p.normal.dot(DRIVER_EYE - p.center) > 0:
            n += p.normal * p.area
    n.normalize()
    radius = max(((q - centre) - n * (q - centre).dot(n)).length for q in pts)
    bpy.data.meshes.remove(mesh)
    return centre, n, radius


def cylinder(name, centre, axis, radius, back, front, material, segments=48, bevel=0.0):
    """A closed cylinder along `axis` (toward the viewer) from centre + axis*back to centre + axis*front."""
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=segments, radius1=radius, radius2=radius,
                          depth=front - back)
    rot = axis.to_track_quat('Z', 'Y').to_matrix().to_4x4()
    bmesh.ops.transform(bm, matrix=Matrix.Translation(centre + axis * (back + front) / 2) @ rot, verts=bm.verts)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    mesh.materials.append(material)
    obj = bpy.data.objects.new(name, mesh)
    if bevel:
        b = obj.modifiers.new('rim', 'BEVEL')
        b.width, b.segments, b.limit_method, b.angle_limit = bevel, 3, 'ANGLE', math.radians(60)
        b.harden_normals = True
        apply_modifiers(obj)
    for p in obj.data.polygons:   # the round side smooth, the caps and the rim's flats flat
        p.use_smooth = abs(p.normal.dot(axis)) < 0.5
    return obj


def convex_hull_2d(points):
    pts = sorted(set(points))
    if len(pts) < 3:
        return pts

    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lower, upper = [], []
    for p in pts:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    for p in reversed(pts):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    return lower[:-1] + upper[:-1]


def resample_loop(loop, count):
    """A closed 2D polyline resampled to `count` evenly spaced points."""
    seg = [math.dist(loop[i], loop[(i + 1) % len(loop)]) for i in range(len(loop))]
    total = sum(seg)
    out, i, acc = [], 0, 0.0
    for k in range(count):
        target = total * k / count
        while acc + seg[i] < target:
            acc += seg[i]
            i += 1
        t = (target - acc) / max(seg[i], 1e-12)
        a, b = loop[i], loop[(i + 1) % len(loop)]
        out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
    return out


def offset_loop(loop, d):
    """A closed counter-clockwise 2D loop moved outward by d along its normals."""
    out = []
    for i in range(len(loop)):
        a, b = loop[i - 1], loop[(i + 1) % len(loop)]
        tx, ty = b[0] - a[0], b[1] - a[1]
        ln = math.hypot(tx, ty) or 1
        out.append((loop[i][0] + ty / ln * d, loop[i][1] - tx / ln * d))
    return out


def recess_dash(dash_obj, gauges, facing):
    """A crafted pocket round the gauge cluster (the owner, 2026-12-08: a visual recess, so the gauges sit in the dash
    rather than on it). Its outline is the rounded convex hull of a disc round each gauge (GAUGE_RECESS_MARGIN outside
    its barrel), seen along the gauges' axis. The dash inside it is cut away (subdivided first, so the cut edge is
    close to the outline); a new pocket follows the outline: straight walls GAUGE_RECESS_DEPTH deep to a dark satin
    floor that follows the dash, and a thin brushed trim ring round the rim, standing GAUGE_RING_LIFT proud, that frames
    the cluster and covers the cut edge. Returns the pocket object (the gauges' barrels stand on its floor)."""
    from mathutils.bvhtree import BVHTree
    n = Vector((facing.x, 0, facing.z)).normalized()
    up = Vector((n.z, 0, -n.x))
    side = Vector((0, 1, 0))
    origin = gauges[0][0]
    circles = []
    for c, r in gauges:
        a, b, rad = (c - origin).dot(side), (c - origin).dot(up), r + 0.004 + GAUGE_RECESS_MARGIN
        circles += [(a + rad * math.cos(2 * math.pi * k / 96), b + rad * math.sin(2 * math.pi * k / 96)) for k in range(96)]
    outline = resample_loop(convex_hull_2d(circles), GAUGE_RECESS_POINTS)
    ring_out = offset_loop(outline, GAUGE_RING_WIDTH)
    floor_in = offset_loop(outline, -GAUGE_RECESS_DRAFT)

    def plane_point(q):
        return origin + side * q[0] + up * q[1]

    def inside(p):   # p inside the outline, seen along n (even-odd test in the plane)
        d = p - origin
        if abs(d.dot(n)) > 0.10:
            return False
        s, t = d.dot(side), d.dot(up)
        hit = False
        for i in range(len(outline)):
            (x1, y1), (x2, y2) = outline[i - 1], outline[i]
            if (y1 > t) != (y2 > t) and s < x1 + (t - y1) * (x2 - x1) / (y2 - y1):
                hit = not hit
        return hit

    mesh = dash_obj.data
    tree = BVHTree.FromPolygons([v.co for v in mesh.vertices], [p.vertices for p in mesh.polygons])

    def on_dash(q, lift=0.0):
        p = plane_point(q)
        hit = tree.ray_cast(p + n * 0.15, -n, 0.4)
        if hit[0] is None:
            raise RuntimeError(f'the gauge recess runs off the dash at {q}')
        return hit[0] + n * lift

    rim = [on_dash(q) for q in outline]
    loops = [
        [on_dash(q) for q in ring_out],                                    # the ring's outer foot, on the dash
        [on_dash(q, GAUGE_RING_LIFT) for q in ring_out],                   # the ring's top, outside
        [p + n * GAUGE_RING_LIFT for p in rim],                            # the ring's top, inside
        [on_dash(q) - n * GAUGE_RECESS_DEPTH for q in floor_in],           # the floor's edge
    ]
    # Cut the dash away inside the outline: subdivide round it so the cut edge stays under the trim ring.
    bm = bmesh.new()
    bm.from_mesh(mesh)
    near = {e for f in bm.faces for v in f.verts
            if (v.co - origin).dot(n) < 0.10 and min(((v.co - p) - n * (v.co - p).dot(n)).length for p in rim[::4]) < 0.03
            for e in f.edges}
    bmesh.ops.subdivide_edges(bm, edges=list(near), cuts=2, use_grid_fill=True)
    cut = [f for f in bm.faces if any(inside(v.co) for v in f.verts)]
    bmesh.ops.delete(bm, geom=cut, context='FACES')
    bm.to_mesh(mesh)
    bm.free()
    # The pocket: ring skirt, ring top, wall, floor.
    bm = bmesh.new()
    vl = [[bm.verts.new(p) for p in loop] for loop in loops]
    count = len(outline)
    faces = {'ring': [], 'pocket': []}
    for a, kind in ((0, 'ring'), (1, 'ring'), (2, 'pocket')):
        for i in range(count):
            j = (i + 1) % count
            faces[kind].append(bm.faces.new((vl[a][i], vl[a][j], vl[a + 1][j], vl[a + 1][i])))
    floor = bm.faces.new(vl[3])
    faces['pocket'].append(floor)
    bmesh.ops.recalc_face_normals(bm, faces=faces['ring'] + faces['pocket'])
    for f in faces['ring'] + faces['pocket']:     # facing the cabin
        if f.normal.dot(n) < -0.2 and f is floor:
            f.normal_flip()
    tri = bmesh.ops.triangulate(bm, faces=[floor], quad_method='BEAUTY', ngon_method='BEAUTY')
    pocket_mesh = bpy.data.meshes.new('Gauge recess')
    ring_mat = bpy.data.materials.get('Center gauges | brushed bezel') or preview_material('Near-field | brushed trim', (0.5, 0.5, 0.52), 0.3)
    pocket_mat = preview_material('Near-field | pocket satin', (0.022, 0.023, 0.026), 0.35)
    floor_faces = set(tri['faces'])
    for f in bm.faces:
        f.material_index = 0 if f in set(faces['ring']) else 1
    bm.normal_update()
    for f in bm.faces:   # every face toward the cabin: the floor and ring along n, walls inward
        centre = f.calc_center_median()
        if f in floor_faces or f in set(faces['ring']):
            if f.normal.dot(n) < 0:
                f.normal_flip()
    bm.to_mesh(pocket_mesh)
    bm.free()
    pocket_mesh.materials.append(ring_mat)
    pocket_mesh.materials.append(pocket_mat)
    for p in pocket_mesh.polygons:
        p.use_smooth = False
    pocket = bpy.data.objects.new('Gauge recess', pocket_mesh)
    rebuild_collection().objects.link(pocket)
    log('gauge recess:', count, 'outline points;', len(cut), 'dash faces cut away;', f'{GAUGE_RECESS_DEPTH * 1000:.0f} mm deep,',
        f'trim ring {GAUGE_RING_WIDTH * 1000:.0f} mm wide, {GAUGE_RING_LIFT * 1000:.1f} mm proud')
    return pocket


def step_gauges():
    """The centre gauges come straight through the dash (the owner, 2026-12-08): the dash's halves meet across the
    middle (step 'dash' closes the game's recess), and each gauge gets a new barrel running from inside the dash out to
    its dial face, with a flat smoked dial. Each gauge keeps its facing; one that the closed dash would bury moves out
    along its own axis until its barrel shows at least GAUGE_SHOW all round. The game's bezel rings and amber halos
    move with them; the cabin's old barrels, dial faces and recess pocket go."""
    from mathutils.bvhtree import BVHTree
    col = rebuild_collection()
    car = bpy.data.objects['Cinematic skycar']
    names = [m.name if m else '' for m in car.data.materials]
    mat = {n: car.data.materials[i] for i, n in enumerate(names) if n.startswith('Center gauges')}
    bm = bmesh.new()
    bm.from_mesh(car.data)
    gone = [f for f in bm.faces if names[f.material_index].startswith('Center gauges')]
    bmesh.ops.delete(bm, geom=gone, context='FACES')
    bm.to_mesh(car.data)
    bm.free()
    frames = [(b, h, *gauge_frame(bpy.data.objects[b])) for b, h in GAUGES]
    pocket = recess_dash(bpy.data.objects['Dash | rebuilt'], [(c, r) for _, _, c, _, r in frames], frames[0][3])
    surface = [bpy.data.objects['Dash | rebuilt'].data, pocket.data]   # the barrels stand on the pocket's floor
    verts, polys = [], []
    for m in surface:
        base = len(verts)
        verts += [v.co.copy() for v in m.vertices]
        polys += [[base + i for i in p.vertices] for p in m.polygons]
    tree = BVHTree.FromPolygons(verts, polys)

    def rim(c, n, r, k=24):
        a = n.orthogonal().normalized()
        b = n.cross(a)
        return [c + (a * math.cos(2 * math.pi * i / k) + b * math.sin(2 * math.pi * i / k)) * r for i in range(k)]

    def buried(p, n):
        """How far behind the dash surface p lies along -n (positive: inside the dash), or None off the dash."""
        hit = tree.ray_cast(p + n * 0.3, -n, 0.6)
        return None if hit[0] is None else 0.3 - hit[3]

    report = []
    for bezel_name, halo_name, c, n, r in frames:
        r_out = r + 0.004
        depths = [d for d in (buried(p, n) for p in rim(c, n, r_out)) if d is not None]
        shift = max(0.0, max(depths, default=-1) + GAUGE_SHOW)
        move = Matrix.Translation(n * shift)
        for name in (bezel_name, halo_name):
            o = bpy.data.objects[name]
            o.matrix_world = move @ o.matrix_world
        c = c + n * shift
        depths = [d for d in (buried(p, n) for p in rim(c, n, r_out)) if d is not None]
        reach = -min(depths, default=-GAUGE_SHOW) + 0.015     # back past the rim point furthest from the surface
        stem = bezel_name.split(' |')[0]
        barrel = cylinder(f'{stem} | barrel', c, n, r_out, -reach, -0.004, mat['Center gauges | anodized barrels'],
                          bevel=0.0015)
        dial = cylinder(f'{stem} | dial face', c, n, r * 0.94, -0.006, -0.003, mat['Center gauges | smoked dial faces'])
        col.objects.link(barrel)
        col.objects.link(dial)
        report.append(f'{stem}: out {shift * 1000:.0f} mm, barrel {reach * 1000:.0f} mm')
    log('gauges:', '; '.join(report), f'; {len(gone)} old gauge and recess faces removed')


GROOVE_PATHS = []   # step_dash leaves the parting line's paths here for step_groove


def groove_paths(grid, verts, angles):
    """The owner, 2026-12-09: the crease where the console spine runs into the dash becomes a feature, a parting line.
    Each side's path, in the dash grid's (slice, sample) space: along the dash's lower edge just above where it curls
    under (one sample count from the crest, so it follows the edge), round a corner where the spine meets the dash, and
    down the spine's top edge to its rear. The spine's top and the dash face between the two paths stay one surface."""
    def knee(r):
        for k in range(1, len(r)):
            d = r[k].co - r[k - 1].co
            if math.degrees(math.atan2(-d.z, abs(d.x) + 1e-9)) > KNEE_DESCENT:
                return k - 1
        return len(r) - 1
    plain = [r for r in verts if len(r) == angles + 1 and all(r)]
    j0 = sorted(knee(r) for r in plain)[len(plain) // 2] - GROOVE_ABOVE_KNEE

    def at(i, j):   # a point on the grid at fractional (slice, sample)
        i0, j0_ = int(math.floor(i)), int(math.floor(j))
        fi, fj = i - i0, j - j0_
        pts = []
        for a, b, w in ((i0, j0_, (1 - fi) * (1 - fj)), (i0 + 1, j0_, fi * (1 - fj)),
                        (i0, j0_ + 1, (1 - fi) * fj), (i0 + 1, j0_ + 1, fi * fj)):
            if w > 1e-6:
                if a >= len(verts) or b >= len(verts[a]) or verts[a][b] is None:
                    return None
                pts.append((verts[a][b].co, w))
        return sum((p * w for p, w in pts), Vector()) / sum(w for _, w in pts)

    paths = []
    for side in (-1, 1):
        rows = [i for i, r in enumerate(grid) if (r[0].y - CENTRE_Y) * side > -1e-6]
        edge = min(rows, key=lambda i: abs(abs(grid[i][0].y - CENTRE_Y) - CONSOLE_EDGE_HALF))
        outer = max(rows, key=lambda i: abs(grid[i][0].y - CENTRE_Y))
        step = 1 if outer > edge else -1
        params = [(float(i), float(j0)) for i in range(outer, edge + step * GROOVE_CORNER, -step)]
        for k in range(1, 16):   # the corner: a quarter circle in grid space
            t = k / 16 * math.pi / 2
            params.append((edge + step * GROOVE_CORNER * (1 - math.sin(t)), j0 + GROOVE_CORNER * (1 - math.cos(t))))
        params += [(float(edge), float(j)) for j in range(j0 + GROOVE_CORNER, len(verts[edge]))]
        pts = [p for p in (at(i, j) for i, j in params) if p is not None]
        paths.append(pts)
    log('groove paths:', ', '.join(f'{len(p)} points' for p in paths), f'(sample {j0} of {angles} along the lower edge)')
    return paths


def step_groove():
    """Cut the parting line: refine the dash round each path, then press a flat-floored groove into it along the
    surface normal, GROOVE_WIDTH wide and GROOVE_DEPTH deep, with crisp shoulders."""
    dash = bpy.data.objects['Dash | rebuilt']
    if GROOVE_BAKE:   # the groove goes into a copy, which step 'bake' bakes into the dash's normal map
        high = dash.copy()
        high.data = dash.data.copy()
        high.name = high.data.name = 'Dash | groove bake source'
        dash.users_collection[0].objects.link(high)
        high.hide_render = True
        dash = high
    samples = []
    for path in GROOVE_PATHS:
        for a, b in zip(path, path[1:]):
            n = max(1, int((b - a).length / 0.001))
            samples += [a.lerp(b, k / n) for k in range(n)]
    tree = KDTree(len(samples))
    for k, p in enumerate(samples):
        tree.insert(p, k)
    tree.balance()
    bm = bmesh.new()
    bm.from_mesh(dash.data)
    near = [f for f in bm.faces if any(tree.find(v.co)[2] < GROOVE_WIDTH * 2 for v in f.verts)]
    edges = list({e for f in near for e in f.edges})
    bmesh.ops.subdivide_edges(bm, edges=edges, cuts=GROOVE_CUTS, use_grid_fill=True)
    bm.normal_update()
    half = GROOVE_WIDTH / 2
    pressed = 0
    # The press depth per vertex, averaged over its neighbours a few times so the walls run clean along the line rather
    # than stepping with the mesh's own pattern.
    depth = {}
    for v in bm.verts:
        d = tree.find(v.co)[2]
        if d < half * 1.5:
            depth[v] = GROOVE_DEPTH * (1 - smoothstep(half * 0.5, half, d))
    for _ in range(GROOVE_DEPTH_SMOOTH):
        depth = {v: (dp + sum(depth.get(e.other_vert(v), 0.0) for e in v.link_edges) / max(1, len(v.link_edges))) / 2
                 for v, dp in depth.items()}
    moves = [(v, v.co - v.normal * dp) for v, dp in depth.items() if dp > 1e-5]
    for v, p in moves:
        v.co = p
        pressed += 1
    bm.to_mesh(dash.data)
    bm.free()
    for p in dash.data.polygons:
        p.use_smooth = True
    log(f'groove: {len(samples)} path samples; {len(near)} faces refined x{GROOVE_CUTS}; {pressed} vertices pressed '
        f'{GROOVE_DEPTH * 1000:.1f} mm deep, {GROOVE_WIDTH * 1000:.1f} mm wide')


TRIM_SOURCE = []   # step_dash leaves the game console's triangles here (world positions and pattern UVs) for step_trim


def capture_trim_source(car, cslot):
    """The game console's faces (its spine and the stalk), triangulated, with their 'UVMap' coordinates: the space its
    white trim mask is painted in."""
    world = evaluated_world_mesh(car)
    uv = world.uv_layers['UVMap'].data
    tris = []
    for p in world.polygons:
        if p.material_index != cslot:
            continue
        loops = list(p.loop_indices)
        for k in range(1, len(loops) - 1):
            ids = (loops[0], loops[k], loops[k + 1])
            tris.append(([world.vertices[world.loops[i].vertex_index].co.copy() for i in ids],
                         [Vector((uv[i].uv.x, uv[i].uv.y, 0)) for i in ids]))
    bpy.data.meshes.remove(world)
    TRIM_SOURCE[:] = tris
    log('console trim source:', len(tris), 'triangles kept')


def step_trim():
    """The owner, 2026-12-09: keep the game's own white trim pattern on the console (the inlaid strips were not it).
    Every corner of the rebuilt dash within TRIM_REACH of the game's console or stalk takes that point's pattern
    coordinates in a second UV map, 'Trim UV'; the rest get coordinates off the mask. The dash's material mixes in the
    console's satin white through the game's own mask, with the console material's edge and relief settings."""
    from mathutils.geometry import barycentric_transform
    dash = bpy.data.objects['Dash | rebuilt']
    mesh = dash.data
    tree = BVHTree.FromPolygons([v for tri, _ in TRIM_SOURCE for v in tri],
                                [(3 * k, 3 * k + 1, 3 * k + 2) for k in range(len(TRIM_SOURCE))])
    layer = mesh.uv_layers.get('Trim UV') or mesh.uv_layers.new(name='Trim UV')
    mesh.uv_layers.active = mesh.uv_layers['UVMap']
    near = {}
    for v in mesh.vertices:
        if abs(v.co.y - CENTRE_Y) < TRIM_TOP_CLEAR:   # the top is the leather patch's (step_patch): no pattern there
            continue
        loc, _, k, d = tree.find_nearest(v.co, TRIM_REACH)
        if loc is not None:
            (a, b, c), (ua, ub, uc) = TRIM_SOURCE[k]
            near[v.index] = barycentric_transform(loc, a, b, c, ua, ub, uc)
    for loop in mesh.loops:
        u = near.get(loop.vertex_index)
        layer.data[loop.index].uv = (u.x, u.y) if u is not None else (-1.0, -1.0)
    # The material: the dash's graphite, with the console's satin white mixed in through the game's mask.
    source = bpy.data.materials[CONSOLE_MATERIAL]
    nodes_src = source.node_tree.nodes
    mask_src = next(n for n in nodes_src if n.type == 'TEX_IMAGE' and n.image and 'Trim' in n.image.name)
    white_src = next(n for n in nodes_src if n.type == 'BSDF_PRINCIPLED' and n.label.startswith('Satin white'))
    edge_src = next(n for n in nodes_src if n.type == 'MAP_RANGE' and n.label.startswith('Crisp edge'))
    m = mesh.materials[0]
    nt = m.node_tree
    out = next(n for n in nt.nodes if n.type == 'OUTPUT_MATERIAL')
    base = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED')
    uvn = nt.nodes.new('ShaderNodeUVMap')
    uvn.uv_map = 'Trim UV'
    tex = nt.nodes.new('ShaderNodeTexImage')
    tex.image = mask_src.image
    tex.extension = 'CLIP'
    tex.interpolation = mask_src.interpolation
    edge = nt.nodes.new('ShaderNodeMapRange')
    for name in ('From Min', 'From Max', 'To Min', 'To Max'):
        edge.inputs[name].default_value = edge_src.inputs[name].default_value
    white = nt.nodes.new('ShaderNodeBsdfPrincipled')
    for s in white_src.inputs:
        if s.name in white.inputs and hasattr(s, 'default_value') and not s.is_linked:
            try:
                white.inputs[s.name].default_value = s.default_value
            except (TypeError, AttributeError):
                pass
    mix = nt.nodes.new('ShaderNodeMixShader')
    nt.links.new(uvn.outputs['UV'], tex.inputs['Vector'])
    nt.links.new(tex.outputs['Color'], edge.inputs['Value'])
    nt.links.new(edge.outputs['Result'], mix.inputs['Fac'])
    nt.links.new(base.outputs['BSDF'], mix.inputs[1])
    nt.links.new(white.outputs['BSDF'], mix.inputs[2])
    nt.links.new(mix.outputs['Shader'], out.inputs['Surface'])
    log(f'console trim: {len(near)} of {len(mesh.vertices)} dash vertices within {TRIM_REACH * 100:.1f} cm of the game '
        f'console take its pattern ({mask_src.image.name})')


def leather_material(name, rgb, roughness, grain_scale=900.0):
    """A preview leather: a principled base with a fine grain bump (Voronoi) and a little sheen."""
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    bsdf = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED')
    bsdf.inputs['Base Color'].default_value = (*rgb, 1)
    bsdf.inputs['Roughness'].default_value = roughness
    for key in ('Sheen Weight', 'Sheen'):
        if key in bsdf.inputs:
            bsdf.inputs[key].default_value = 0.15
            break
    if 'Sheen Tint' in bsdf.inputs and len(bsdf.inputs['Sheen Tint'].default_value) == 4:
        bsdf.inputs['Sheen Tint'].default_value = (*(min(1.0, c * 3) for c in rgb), 1)   # white sheen paled it at grazing angles
    coord = nt.nodes.new('ShaderNodeTexCoord')
    vor = nt.nodes.new('ShaderNodeTexVoronoi')
    vor.inputs['Scale'].default_value = grain_scale
    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = 0.25
    bump.inputs['Distance'].default_value = 0.0004
    nt.links.new(coord.outputs['Object'], vor.inputs['Vector'])
    nt.links.new(vor.outputs['Distance'], bump.inputs['Height'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    m.diffuse_color = (*rgb, 1)
    return m


def floor_material(kind):
    """The front footwells' floor, cheap enough to bake to one small tiling texture and normal map: 'weave' a fine
    basket weave like a woven floor mat (ribs that alternate direction cell by cell), 'rib' a ribbed rubber liner.
    Driven by the faces' UVs in metres (step 'floor' writes them), so the bake tiles."""
    name, rgb, rough, pitch = FLOOR_FINISHES[kind]
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    bsdf = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED')
    bsdf.inputs['Roughness'].default_value = rough
    uv = nt.nodes.new('ShaderNodeUVMap')
    uv.uv_map = 'UVMap'
    sep = nt.nodes.new('ShaderNodeSeparateXYZ')
    nt.links.new(uv.outputs['UV'], sep.inputs[0])

    def ribs(axis):
        """Rounded ribs across one axis, `pitch` apart: 0 in the grooves, 1 on the crowns."""
        mul = nt.nodes.new('ShaderNodeMath')
        mul.operation = 'MULTIPLY'
        mul.inputs[1].default_value = math.pi / pitch   # |sin| repeats every pitch
        nt.links.new(sep.outputs[axis], mul.inputs[0])
        sin = nt.nodes.new('ShaderNodeMath')
        sin.operation = 'SINE'
        nt.links.new(mul.outputs[0], sin.inputs[0])
        pos = nt.nodes.new('ShaderNodeMath')
        pos.operation = 'ABSOLUTE'
        nt.links.new(sin.outputs[0], pos.inputs[0])
        return pos.outputs[0]

    if kind == 'weave':
        chk = nt.nodes.new('ShaderNodeTexChecker')   # the cells: 3 ribs each, alternating direction
        chk.inputs['Scale'].default_value = 1.0 / (2 * 3 * pitch)   # Blender's checker: squares 1 / (2 * scale) wide
        nt.links.new(uv.outputs['UV'], chk.inputs['Vector'])
        chk.inputs['Color1'].default_value = (1, 1, 1, 1)
        chk.inputs['Color2'].default_value = (0, 0, 0, 1)
        mix = nt.nodes.new('ShaderNodeMix')
        mix.data_type = 'FLOAT'
        nt.links.new(chk.outputs['Fac'], mix.inputs['Factor'])
        nt.links.new(ribs('X'), mix.inputs['A'])
        nt.links.new(ribs('Y'), mix.inputs['B'])
        height = mix.outputs['Result']
    else:
        height = ribs('X')
    # A little tone on the crowns, so the pattern reads in the dark cabin as well as by its bump.
    ramp = nt.nodes.new('ShaderNodeMix')
    ramp.data_type = 'RGBA'
    ramp.inputs['A'].default_value = (*(c * 0.35 for c in rgb), 1)
    ramp.inputs['B'].default_value = (*rgb, 1)
    nt.links.new(height, ramp.inputs['Factor'])
    nt.links.new(ramp.outputs['Result'], bsdf.inputs['Base Color'])
    bump = nt.nodes.new('ShaderNodeBump')
    bump.inputs['Strength'].default_value = 0.6
    bump.inputs['Distance'].default_value = pitch * 0.25
    nt.links.new(height, bump.inputs['Height'])
    nt.links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])
    m.diffuse_color = (*rgb, 1)
    return m


def step_floor():
    """The owner, 2026-12-09: the front floor's old carpet texture looks flat and strange; it should be something like
    carpet but not carpet, and cheap to draw. The front footwells' floor faces (from behind the front
    seats forward; the floor at 0.32 m, under and round the long seat cushions) leave the body's texture atlas for a material of their own (FLOOR_FINISH), their UVs
    written as plan coordinates in metres so the pattern tiles evenly and bakes to one small tiling texture."""
    car = bpy.data.objects['Cinematic skycar']
    world = evaluated_world_mesh(car)
    picked = []
    for p in world.polygons:
        c = p.center
        if (FLOOR_X0 < c.x < FLOOR_X1 and c.z < FLOOR_TOP and p.normal.z > FLOOR_FACING
                and abs(c.y - CENTRE_Y) < FLOOR_HALF):
            picked.append(p.index)
    bpy.data.meshes.remove(world)
    me = car.data
    mat = floor_material(FLOOR_FINISH)
    slot = next((i for i, m in enumerate(me.materials) if m == mat), None)
    if slot is None:
        me.materials.append(mat)
        slot = len(me.materials) - 1
    uv = me.uv_layers.get('UVMap') or me.uv_layers.active
    for i in picked:
        p = me.polygons[i]
        p.material_index = slot
        for li in p.loop_indices:
            co = car.matrix_world @ me.vertices[me.loops[li].vertex_index].co
            uv.data[li].uv = (co.x, co.y)
    area = sum(me.polygons[i].area for i in picked)
    log('floor:', len(picked), f'faces of the front footwells ({area:.2f} m2) take', mat.name, f'(UVs in metres; finish {FLOOR_FINISH})')


def step_patch():
    """The owner, 2026-12-09: the stripes on the console's top become one intentional piece, like a leather patch. A
    padded leather runner from just past the vents up the spine's top and the dash face to just below the gauge pocket,
    narrowing as it climbs, with rounded ends, a pillowed section and a stitch line set in from its edge. It covers the
    trim pattern there (the swooshes on the spine's sides stay)."""
    dash = bpy.data.objects['Dash | rebuilt']
    tree = BVHTree.FromObject(dash, bpy.context.evaluated_depsgraph_get())
    plane_n = Vector((-PATCH_PLANE_SLOPE, 0, 1)).normalized()   # the spine's top plane faces up and back
    vents = [o for o in bpy.data.objects if o.name.startswith('Console vent')]
    start = max((o.matrix_world @ Vector(c)).x for o in vents for c in o.bound_box) + PATCH_CLEAR if vents else 2.12
    pocket = bpy.data.objects['Gauge recess']
    ring = [pocket.matrix_world @ v.co for v in pocket.data.vertices if abs(v.co.y - CENTRE_Y) < 0.04]
    end_x = min(ring, key=lambda p: p.z).x - PATCH_CLEAR
    length = end_x - start

    def half_width(s):   # s from 0 (rear) to 1 (top)
        w = PATCH_HALF_REAR + (PATCH_HALF_TOP - PATCH_HALF_REAR) * smoothstep(PATCH_NARROW_FROM, PATCH_NARROW_TO, s)
        cap = min(1.0, (s * length) / (w + 1e-9), ((1 - s) * length) / (w + 1e-9))   # rounded ends: a radius w
        return w * math.sqrt(max(0.0, 1 - (1 - min(cap, 1.0)) ** 2))

    def surface(x, y):
        z = 0.638 + PATCH_PLANE_SLOPE * (x - 2.04)
        hit, n, _, _ = tree.ray_cast(Vector((x, y, z)) + plane_n * 0.1, -plane_n, 0.3)
        if hit is None:
            return None, None
        return hit, (n if n.dot(plane_n) > 0 else -n)

    def pillow(t):   # height over the surface across the patch, t from -1 to 1: flat-topped, soft-shouldered
        return PATCH_HEIGHT * math.sqrt(max(0.0, 1 - abs(t) ** 6))

    rows = []
    for i in range(PATCH_ALONG + 1):
        s = i / PATCH_ALONG
        x = start + length * s
        w = half_width(s)
        row = []
        for j in range(PATCH_ACROSS + 1):
            t = -1 + 2 * j / PATCH_ACROSS
            p, n = surface(x, CENTRE_Y + t * w)
            row.append(None if p is None else (p + n * (pillow(t) - PATCH_SINK), n, t))
        rows.append(row)
    bm = bmesh.new()
    vs = [[bm.verts.new(c[0]) if c else None for c in r] for r in rows]
    for i in range(PATCH_ALONG):
        for j in range(PATCH_ACROSS):
            q = [vs[i][j], vs[i][j + 1], vs[i + 1][j + 1], vs[i + 1][j]]
            if all(q) and len({v.index if v.index >= 0 else id(v) for v in q}) == 4:
                try:
                    bm.faces.new(q)
                except ValueError:
                    pass
    bm.normal_update()
    for f in bm.faces:
        if f.normal.dot(plane_n) < 0:
            f.normal_flip()
    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=0.0002)   # the rounded ends meet at a point
    mesh = bpy.data.meshes.new('Console patch | leather')
    bm.to_mesh(mesh)
    bm.free()
    leather = leather_material(*PATCH_COLOURWAYS[PATCH_COLOURWAY][0])
    mesh.materials.append(leather)
    for p in mesh.polygons:
        p.use_smooth = True
    patch = bpy.data.objects.new(mesh.name, mesh)
    dash.users_collection[0].objects.link(patch)
    # The stitching: short dashes along each side, set in from the edge, riding the pillow.
    bm = bmesh.new()
    stitches = 0
    for side in (-1, 1):
        t = side * PATCH_STITCH_T
        line = []
        for i in range(PATCH_ALONG + 1):
            s = i / PATCH_ALONG
            x = start + length * s
            p, n = surface(x, CENTRE_Y + t * half_width(s))
            if p is not None and half_width(s) > PATCH_STITCH_MIN_HALF:
                line.append((p + n * (pillow(t) - PATCH_SINK + PATCH_STITCH_LIFT), n))
        dist = 0.0
        k = 0
        pts = [p for p, _ in line]
        acc = [0.0]
        for a, b in zip(pts, pts[1:]):
            acc.append(acc[-1] + (b - a).length)
        pitch = PATCH_STITCH_LEN + PATCH_STITCH_GAP
        dist = PATCH_STITCH_GAP
        while dist + PATCH_STITCH_LEN < acc[-1]:
            def at(d):
                while k_ref[0] < len(acc) - 2 and acc[k_ref[0] + 1] < d:
                    k_ref[0] += 1
                i0 = k_ref[0]
                f = (d - acc[i0]) / max(1e-9, acc[i0 + 1] - acc[i0])
                return pts[i0].lerp(pts[i0 + 1], f), line[i0][1]
            k_ref = [0]
            a, na = at(dist)
            b, nb = at(dist + PATCH_STITCH_LEN)
            along = (b - a).normalized()
            across = na.cross(along).normalized() * (PATCH_STITCH_WIDTH / 2)
            bm.faces.new([bm.verts.new(a - across), bm.verts.new(b - across), bm.verts.new(b + across), bm.verts.new(a + across)])
            stitches += 1
            dist += pitch
    bm.normal_update()
    for f in bm.faces:
        if f.normal.dot(plane_n) < 0:
            f.normal_flip()
    smesh = bpy.data.meshes.new('Console patch | stitching')
    bm.to_mesh(smesh)
    bm.free()
    smesh.materials.append(preview_material(*PATCH_COLOURWAYS[PATCH_COLOURWAY][1]))
    stitch = bpy.data.objects.new(smesh.name, smesh)
    dash.users_collection[0].objects.link(stitch)
    log(f'patch ({PATCH_COLOURWAY}): x {start:.3f} to {end_x:.3f} ({length * 100:.0f} cm), {PATCH_HALF_REAR * 200:.1f} to '
        f'{PATCH_HALF_TOP * 200:.1f} cm wide, {PATCH_HEIGHT * 1000:.1f} mm pillow; {len(mesh.polygons)} faces, {stitches} stitches')


def hub_frame(hub):
    """The hub's frame: its front axis a (the area-weighted normal of its driver-facing faces), up w and across u
    (orthonormal), its world vertices, and the depth t = p . a of its front."""
    dg = bpy.context.evaluated_depsgraph_get()
    e = hub.evaluated_get(dg)
    me = e.to_mesh()
    mw = e.matrix_world
    pts = [mw @ v.co for v in me.vertices]
    acc = Vector()
    for p in me.polygons:
        n = (mw.to_3x3() @ p.normal).normalized()
        if n.x < -0.6:
            acc += n * p.area
    e.to_mesh_clear()
    a = acc.normalized()
    w = (Vector((0, 0, 1)) - a * a.z).normalized()
    u = a.cross(w)
    return a, u, w, pts, max(p.dot(a) for p in pts)


def stitch_ring(bm, ring, normals, closed=False):
    """Short stitches along a polyline (3D points with surface normals), as the leather patch's."""
    acc = [0.0]
    for p, q in zip(ring, ring[1:]):
        acc.append(acc[-1] + (q - p).length)
    count, d, i = 0, PATCH_STITCH_GAP, 0
    while d + PATCH_STITCH_LEN < acc[-1]:
        ends = []
        for target in (d, d + PATCH_STITCH_LEN):
            while i < len(acc) - 2 and acc[i + 1] < target:
                i += 1
            f = (target - acc[i]) / max(1e-9, acc[i + 1] - acc[i])
            ends.append((ring[i].lerp(ring[i + 1], f), normals[i]))
        (pa, na), (pb, _) = ends
        across = na.cross((pb - pa).normalized()).normalized() * (PATCH_STITCH_WIDTH / 2)
        lift = na * PATCH_STITCH_LIFT
        bm.faces.new([bm.verts.new(pa - across + lift), bm.verts.new(pb - across + lift),
                      bm.verts.new(pb + across + lift), bm.verts.new(pa + across + lift)])
        count += 1
        d += PATCH_STITCH_LEN + PATCH_STITCH_GAP
    return count


def step_hub():
    """The owner, 2026-12-09: the hub as if bound in leather, its metal front exposed; the binding follows the hub's own
    contour and is bevelled, as the old design's was (a swelling of the dash round it did not tie together). A leather
    sleeve, the console patch's dark leather and pearl stitching: its lip hugs the housing SLEEVE_EXPOSE back from the
    hub's front, rolls over, bevels out to SLEEVE_BEVEL_OUT, then runs back along the hub's axis (drafting out a little)
    into the dash. Its outline is the housing's own silhouette there (convex hull, offset), only where the dash is behind
    it: below the dash's lower edge the hub stays bare. The hub's housing goes from a pale, smooth grey to a satin
    charcoal, so its edges stop shining."""
    dash = bpy.data.objects['Dash | rebuilt']
    hub = bpy.data.objects['Original wheel - static center hub']
    from mathutils.geometry import convex_hull_2d
    a, u, w, pts, t_front = hub_frame(hub)
    t_lip = t_front - SLEEVE_EXPOSE
    near = [(p.dot(u), p.dot(w)) for p in pts if t_lip - 0.02 < p.dot(a) < t_front]
    hull = [near[k] for k in convex_hull_2d(near)]
    area = sum(hull[i - 1][0] * hull[i][1] - hull[i][0] * hull[i - 1][1] for i in range(len(hull)))
    if area < 0:
        hull.reverse()   # counter-clockwise
    loop = resample_loop(hull, SLEEVE_POINTS)
    # The housing's outline is a few flat sides joined by chamfered corners; copied as it is, each side became a flat panel
    # down the cone and the corners between them streaks of light (owner, 2026-12-09: lines from the geometry). Fair it into
    # one continuous curve: Taubin passes over a wide neighbourhood (no shrinking), then even spacing again. The lip still
    # tucks under the metal (it starts inside the housing).
    n = len(loop)
    for k in range(SLEEVE_OUTLINE_FAIR * 2):
        f = 0.5 if k % 2 == 0 else -0.53
        r = SLEEVE_OUTLINE_REACH
        avg = [(sum(loop[(i + j) % n][0] for j in range(-r, r + 1)) / (2 * r + 1),
                sum(loop[(i + j) % n][1] for j in range(-r, r + 1)) / (2 * r + 1)) for i in range(n)]
        loop = [(x + (ax - x) * f, y + (ay - y) * f) for (x, y), (ax, ay) in zip(loop, avg)]
    loop = resample_loop(loop, SLEEVE_POINTS)
    # outward normals of the faired outline
    normals = []
    for i in range(len(loop)):
        (x0, y0), (x1, y1) = loop[i - 2], loop[(i + 2) % len(loop)]
        tx, ty = x1 - x0, y1 - y0
        ln = math.hypot(tx, ty) or 1.0
        normals.append((ty / ln, -tx / ln))
    tree = BVHTree.FromObject(dash, bpy.context.evaluated_depsgraph_get())

    def at(i, off, back):
        (x, y), (nx, ny) = loop[i], normals[i]
        return a * (t_lip - back) + u * (x + nx * off) + w * (y + ny * off)

    # Past the bevel the sleeve flares as a cone onto the dash (owner, 2026-12-09: the top must resolve into the dash with
    # a larger draft, as the old cowl did): each of its lines runs straight from the bevel's end to a footprint
    # SLEEVE_FOOT wider again, that footprint projected back along the axis onto the dash. Where the dash lies far behind
    # (over the top) the line runs further back, so the cone lands on the slope. ends[i]: the line's length (None: no dash
    # behind the footprint there).
    dirs, ends = [], []
    for i in range(len(loop)):
        start = at(i, SLEEVE_BEVEL_OUT, SLEEVE_BEVEL_RUN)
        hit = tree.ray_cast(at(i, SLEEVE_BEVEL_OUT + SLEEVE_FOOT, -0.2), -a, SLEEVE_MAX_BACK + 0.2)[0]
        if hit is None or (hit - start).dot(-a) < 0.002:
            dirs.append(None)
            ends.append(None)
            continue
        dirs.append((hit - start).normalized())
        ends.append((hit - start).length + SLEEVE_BURY)
    # The run of outline points with dash behind them that holds the top; the sleeve is open past its ends.
    top = max(range(len(loop)), key=lambda i: loop[i][1])
    if ends[top] is None:
        log('hub sleeve: no dash behind the hub top; skipped')
        return
    lo = top
    while ends[(lo - 1) % len(loop)] is not None and (lo - 1) % len(loop) != top:
        lo -= 1
    hi = top
    while ends[(hi + 1) % len(loop)] is not None and (hi + 1) % len(loop) != lo % len(loop):
        hi += 1
    idx = [k % len(loop) for k in range(lo, hi + 1)]
    run = [ends[i] for i in idx]
    feet = [at(i, SLEEVE_BEVEL_OUT, SLEEVE_BEVEL_RUN) + dirs[i] * ends[i] for i in idx]
    feet = [sum(feet[max(0, k - 6):k + 7], Vector()) / len(feet[max(0, k - 6):k + 7]) for k in range(len(feet))]   # an even edge
    # The profile: (offset from the housing, distance back from the lip) - a lip tucked under the metal, a rolled edge,
    # the bevel, then the cone onto the dash.
    head = [(-0.002, -0.004), (0.0015, -0.0035), (0.0040, -0.0015), (0.0055, 0.0015), (0.0062, 0.0050)]
    bevel = [(0.0062 + (SLEEVE_BEVEL_OUT - 0.0062) * f, 0.0050 + (SLEEVE_BEVEL_RUN - 0.0050) * f)
             for f in (k / SLEEVE_BEVEL_RINGS for k in range(1, SLEEVE_BEVEL_RINGS + 1))]
    bm = bmesh.new()
    rows = []
    for i, foot in zip(idx, feet):
        base = at(i, SLEEVE_BEVEL_OUT, SLEEVE_BEVEL_RUN)
        tube = [base.lerp(foot, k / SLEEVE_TUBE_RINGS) for k in range(1, SLEEVE_TUBE_RINGS + 1)]
        rows.append([bm.verts.new(at(i, off, back)) for off, back in head + bevel] + [bm.verts.new(p) for p in tube])
    for r0, r1 in zip(rows, rows[1:]):
        for k in range(len(r0) - 1):
            bm.faces.new([r0[k], r0[k + 1], r1[k + 1], r1[k]])
    bm.normal_update()
    centre = a * t_lip + u * (sum(x for x, _ in loop) / len(loop)) + w * (sum(y for _, y in loop) / len(loop))
    for f in bm.faces:
        radial = f.calc_center_median() - centre
        radial -= a * radial.dot(a)
        if f.normal.dot(radial) < 0:
            f.normal_flip()
    bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=SLEEVE_THICKNESS)
    mesh = bpy.data.meshes.new('Hub sleeve | leather')
    bm.to_mesh(mesh)
    bm.free()
    leather_spec, thread_spec = PATCH_COLOURWAYS[PATCH_COLOURWAY]
    mesh.materials.append(leather_material(*leather_spec))
    for p in mesh.polygons:
        p.use_smooth = True
    sleeve = bpy.data.objects.new(mesh.name, mesh)
    dash.users_collection[0].objects.link(sleeve)
    # A stitch line round the bevel, a third of the way out.
    f = SLEEVE_STITCH_AT
    off, back = 0.0062 + (SLEEVE_BEVEL_OUT - 0.0062) * f, 0.0050 + (SLEEVE_BEVEL_RUN - 0.0050) * f
    ring = [at(i, off, back) for i in idx]
    out_n = []
    for i in idx:
        nx, ny = normals[i]
        radial = u * nx + w * ny
        slope = Vector(radial * (SLEEVE_BEVEL_RUN - 0.005) + a * (SLEEVE_BEVEL_OUT - 0.0062))
        out_n.append(slope.normalized())
    bm = bmesh.new()
    stitches = stitch_ring(bm, ring, out_n)
    smesh = bpy.data.meshes.new('Hub sleeve | stitching')
    bm.to_mesh(smesh)
    bm.free()
    smesh.materials.append(preview_material(*thread_spec))
    dash.users_collection[0].objects.link(bpy.data.objects.new(smesh.name, smesh))
    # The hub's housing: darker and satin, so its edges stop catching the light like polished metal.
    m = hub.data.materials[0]
    nt = m.node_tree
    bsdf = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED')
    link = next((l for l in nt.links if l.to_socket == bsdf.inputs['Base Color']), None)
    if link is not None and not any(n.label == 'MEVR satin charcoal' for n in nt.nodes):
        dark = nt.nodes.new('ShaderNodeMixRGB')
        dark.label = 'MEVR satin charcoal'
        dark.blend_type = 'MULTIPLY'
        dark.inputs['Fac'].default_value = 1.0
        dark.inputs['Color2'].default_value = (*HUB_TINT, 1)
        src = link.from_socket
        nt.links.remove(link)
        nt.links.new(src, dark.inputs['Color1'])
        nt.links.new(dark.outputs['Color'], bsdf.inputs['Base Color'])
    bsdf.inputs['Metallic'].default_value = 0.0
    bsdf.inputs['Roughness'].default_value = HUB_ROUGHNESS
    bsdf.inputs['Specular IOR Level'].default_value = HUB_SPECULAR
    log(f'hub sleeve: axis {tuple(round(c, 3) for c in a)}, lip {SLEEVE_EXPOSE * 100:.1f} cm back from the front; '
        f'{len(idx)} of {len(loop)} outline points have dash behind them; run into the dash {min(run) * 100:.1f} to '
        f'{max(run) * 100:.1f} cm deep; {len(mesh.polygons)} faces, {stitches} stitches; hub finish x{HUB_TINT[0]:.2f}, '
        f'roughness {HUB_ROUGHNESS}')


OUT = []   # main() leaves the output scene's path here: the bake's image is written next to it


def step_bake():
    """The dash's detail as a texture (the game's mesh holds 65,536 vertices): the groove pressed into 'Dash | groove
    bake source' by step 'groove' is baked into a tangent-space normal map over the dash's grid UVs, which the dash's
    material then reads; the copy is removed. The UVs are first fitted into 0..1 (the console slices run past 1)."""
    dash = bpy.data.objects['Dash | rebuilt']
    high = bpy.data.objects.get('Dash | groove bake source')
    if high is None:
        log('bake: no groove source (GROOVE_BAKE off or step groove not run); skipped')
        return
    uv = dash.data.uv_layers['UVMap']
    us = [d.uv.x for d in uv.data]
    vs = [d.uv.y for d in uv.data]
    u0, u1, v0, v1 = min(us), max(us), min(vs), max(vs)
    for d in uv.data:
        d.uv = ((d.uv.x - u0) / (u1 - u0), (d.uv.y - v0) / (v1 - v0))
    uv.active = True
    uv.active_render = True
    img = bpy.data.images.new(BAKE_IMAGE, *BAKE_SIZE, alpha=False, float_buffer=False)
    img.colorspace_settings.name = 'Non-Color'
    mats = [m for m in dash.data.materials if m]
    nodes = []
    for m in mats:
        n = m.node_tree.nodes.new('ShaderNodeTexImage')
        n.image = img
        n.interpolation = 'Linear'
        m.node_tree.nodes.active = n
        nodes.append((m, n))
    scene = bpy.context.scene
    engine = scene.render.engine
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = 4
    scene.render.bake.margin = 8
    bpy.ops.object.select_all(action='DESELECT')
    for o in (high, dash):
        o.hide_set(False)
        o.hide_viewport = False
        o.select_set(True)
    bpy.context.view_layer.objects.active = dash
    bpy.ops.object.bake(type='NORMAL', normal_space='TANGENT', use_selected_to_active=True,
                        cage_extrusion=BAKE_REACH, max_ray_distance=2 * BAKE_REACH, margin=8)
    # The dash's colour too (the game's mesh keeps one UV map, so the console's trim pattern, read through 'Trim UV',
    # reaches the game only as part of this texture): the albedo of its mixed material, over the same UVs.
    albedo = bpy.data.images.new(BAKE_ALBEDO, *BAKE_SIZE, alpha=False, float_buffer=False)
    albedo.use_fake_user = True   # no material reads it: kept in the scene for export_taxi.py all the same
    albedo_nodes = []
    for m in mats:
        n = m.node_tree.nodes.new('ShaderNodeTexImage')
        n.image = albedo
        m.node_tree.nodes.active = n
        albedo_nodes.append((m, n))
    high.select_set(False)
    bpy.ops.object.bake(type='DIFFUSE', pass_filter={'COLOR'}, use_selected_to_active=False, margin=8)
    for m, n in albedo_nodes:
        m.node_tree.nodes.remove(n)   # the preview keeps its own shader; the image is for the game
    scene.render.engine = engine
    folder = os.path.dirname(os.path.abspath(OUT[0])) if OUT else bpy.app.tempdir
    path = os.path.join(folder, BAKE_IMAGE + '.png')
    for image, name in ((img, BAKE_IMAGE), (albedo, BAKE_ALBEDO)):
        image.filepath_raw = os.path.join(folder, name + '.png')
        image.file_format = 'PNG'
        image.save()
        image.pack()
    for m, n in nodes:   # the map into every BSDF of the dash's material (the trim mixes two)
        nt = m.node_tree
        nm = nt.nodes.new('ShaderNodeNormalMap')
        nm.space = 'TANGENT'
        nm.uv_map = 'UVMap'
        nt.links.new(n.outputs['Color'], nm.inputs['Color'])
        for b in [x for x in nt.nodes if x.type == 'BSDF_PRINCIPLED']:
            nt.links.new(nm.outputs['Normal'], b.inputs['Normal'])
    bpy.data.objects.remove(high, do_unlink=True)
    log(f'bake: the groove baked into {BAKE_IMAGE} and the colour into {BAKE_ALBEDO} ({BAKE_SIZE[0]}x{BAKE_SIZE[1]}, {folder}); the dash keeps '
        f'{len(dash.data.vertices)} vertices; UVs fitted from u {u0:.3f}..{u1:.3f}, v {v0:.3f}..{v1:.3f}')


LOWER_BODY = ('CIN_VEH_AsariCar_Skel_MAT_1b', 'CIN_VEH_AsariCar_Skel_MAT_2b')   # the game's body and roof materials
LOWER_X = (1.20, 3.30)          # the front seats' tunnel and footwells, back to front (the toe board and the floor's
                                # front triangles under the dash: the passenger's is centred at 3.17)
LOWER_Y = (-0.90, 0.75)         # inside the cabin's sides (the body's outer skin is beyond)
LOWER_CONSOLE_HALF = 0.20       # the console's base and the tunnel between the seats: this far either side of the centreline
LOWER_CONSOLE_TOP = 0.68        # up to here (the rebuilt dash takes over above, from about 0.50 at the console's front)
LOWER_FLOOR_TOP = 0.47          # the footwells' tub (floor, sills, tunnel foot) below the seat cushions' 0.50
LOWER_TOE_X = 2.55              # forward of the seats, where the floor rises into the toe board
LOWER_TOE_TOP = 0.72            # the toe board up to under the dash
LOWER_FLOOR_BOTTOM = 0.30       # the floor lies at 0.32: faces centred below it are the underside, outside the cabin
LOWER_POLYMER = 'Near-field | graphite polymer'
LOWER_WALL_FACING = 0.5         # a tub face whose normal rises less than this is a wall (polymer, not the mat)


def step_lower():
    """The owner, 2026-12-09 (the first in-game look): below the console's leather patch the console turned into another
    material, and the floor was a mat set in pieces of the old carpet. The console's base and the tunnel between the seats
    (the game's body and roof materials there) take the dash's own graphite polymer, so the console is one surface down
    to the floor; every face of the game's body material in the footwells' tub below the seat cushions (the toe board, the
    sills, the tunnel's foot) takes the woven mat, its UVs in metres projected along each face's main axis so the weave
    runs on over the slopes and walls without stretching. The owner, 2026-12-10: along the left sill the weave ran up the
    wall in an alternating pattern that didn't fit; the tub's walls (a face whose normal rises less than LOWER_WALL_FACING,
    not the toe board) take the polymer instead, so the mat lies only on the floor."""
    car = bpy.data.objects['Cinematic skycar']
    me = car.data
    polymer = bpy.data.materials[LOWER_POLYMER]
    floor = floor_material(FLOOR_FINISH)

    def slot_of(mat):
        i = next((k for k, m in enumerate(me.materials) if m == mat), None)
        if i is None:
            me.materials.append(mat)
            i = len(me.materials) - 1
        return i

    body = {k for k, m in enumerate(me.materials) if m and m.name in LOWER_BODY}
    floor_slot, polymer_slot = slot_of(floor), slot_of(polymer)
    uv = me.uv_layers.get('UVMap') or me.uv_layers.active
    mw = car.matrix_world
    nm = mw.to_3x3().inverted().transposed()
    console = tub = walls = 0
    for p in me.polygons:
        if p.material_index not in body:
            continue
        c = mw @ p.center
        if not (LOWER_X[0] < c.x < LOWER_X[1] and LOWER_Y[0] < c.y < LOWER_Y[1]) or c.z < LOWER_FLOOR_BOTTOM:
            continue
        in_console = abs(c.y - CENTRE_Y) < LOWER_CONSOLE_HALF
        n = (nm @ p.normal).normalized()
        tub_top = LOWER_TOE_TOP if c.x > LOWER_TOE_X else LOWER_FLOOR_TOP
        if in_console and c.z < LOWER_CONSOLE_TOP and not (n.z > FLOOR_FACING and c.z < FLOOR_TOP):
            p.material_index = polymer_slot
            console += 1
        elif (not in_console and c.z < tub_top and me.materials[p.material_index].name == LOWER_BODY[0]
              and n.z < LOWER_WALL_FACING and not (c.x > LOWER_TOE_X and n.x < -LOWER_WALL_FACING)):
            # The owner, 2026-12-10: the weave run up the sill beside the door was a pattern that didn't fit. The tub's
            # walls (the sills, the tunnel's foot) take the polymer; the floor and the toe board keep the mat.
            p.material_index = polymer_slot
            walls += 1
        elif not in_console and c.z < tub_top and me.materials[p.material_index].name == LOWER_BODY[0]:
            p.material_index = floor_slot
            axis = max(range(3), key=lambda k: abs(n[k]))   # project along the face's main axis
            u, v = [k for k in range(3) if k != axis]
            for li in p.loop_indices:
                co = mw @ me.vertices[me.loops[li].vertex_index].co
                uv.data[li].uv = (co[u], co[v])
            tub += 1
        elif in_console and n.z > FLOOR_FACING and c.z < FLOOR_TOP:
            p.material_index = floor_slot   # the tunnel's floor between the seats: the mat runs across it
            for li in p.loop_indices:
                co = mw @ me.vertices[me.loops[li].vertex_index].co
                uv.data[li].uv = (co.x, co.y)
            tub += 1
    # The owner, 2026-12-10: no white pattern on the console at all. The game console's own faces that are left (its
    # stalk below the vents) carried it in the game's material: they take the polymer too ('trim' is out of the defaults).
    stalk = 0
    for p in me.polygons:
        m = me.materials[p.material_index] if me.materials else None
        if m is not None and m.name == CONSOLE_MATERIAL:
            p.material_index = polymer_slot
            stalk += 1
    log(f'lower: {console} faces of the console\'s base and {stalk} of the game console\'s take {polymer.name}; '
        f'{tub} faces of the footwells\' tub take {floor.name}, {walls} of its walls (sills, tunnel foot) the polymer')


SEAL_NAME = 'Dash end seal | rebuilt'
SEAL_REACH = 0.25        # the dash's end looks this far outboard (+y) for the door's trim or the body
SEAL_TUCK = 0.012        # and runs on this far past what it meets, so no line of light is left at the join
SEAL_FALLBACK = 0.10     # where nothing is met within the reach (the door's opening): this far out
SEAL_SMOOTH = 4          # the reach is the largest within this many points either side, so the ribbon meets the door
                         # along the door's own edge with no notch where one point met something nearer
# The dash's lower edge outboard of the flight display (the owner, 2026-12-10, a red line on the game's picture): the
# display's bottom line (its artwork's y 670, flight-display.ps1) continued to the door as the driver sees it, i.e. the
# plane through the eye and two points of that line (where project_display.py put it: 0.6 m from the eye along the rays to
# its pixels 150 and 424). Outboard of where the line ends (EDGE_FROM_Y) the dash ends at that plane.
EDGE_A = Vector((2.1346, 0.4737, 0.9832))
EDGE_B = Vector((2.1510, 0.3986, 0.9734))
EDGE_FROM_Y = 0.474


def edge_plane():
    """The edge plane as (a point, its normal toward the kept side, up)."""
    n = (EDGE_A - DRIVER_EYE).cross(EDGE_B - DRIVER_EYE).normalized()
    return DRIVER_EYE.copy(), (n if n.z > 0 else -n)


def bvh_world(obj):
    """A BVH of the object as drawn at the current frame, in world space."""
    mesh = evaluated_world_mesh(obj)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bpy.data.meshes.remove(mesh)
    tree = BVHTree.FromBMesh(bm)
    bm.free()
    return tree


def step_seal():
    """The owner, 2026-12-10 (in the game): at the dash's left end, where it meets the door, the outside showed through.
    The rebuilt dash ends in an open edge at its outboard slice (y 0.644) and the door's trim lies 1-10 cm further out
    (DOOR_CLEAR kept them apart), the A-pillar's base beyond its top: a slot onto the street. The end edge is carried
    outboard (+y) as a ribbon of the dash's own polymer until it meets the door's trim or the body, then SEAL_TUCK
    beyond, facing the driver: the dash reads as running into the door, as a moulded dash's end cap does. The owner, the
    same day, on v020: the ribbon made a strange crease. It met the door at each point's own distance, so where one point
    met the door nearer it notched, and it hung below the dash's lower edge. Now only the end above the edge plane is
    carried out (step 'edge'), each point as far as the farthest of its SEAL_SMOOTH neighbours: the extra length runs into
    the door, which hides it, and the visible join is the door's own edge."""
    dash = bpy.data.objects['Dash | rebuilt']
    door = bpy.data.objects.get(DOOR_TRIM)
    car = bpy.data.objects['Cinematic skycar']
    trees = [bvh_world(o) for o in (door, car) if o is not None]
    bm = bmesh.new()
    bm.from_mesh(dash.data)
    bm.transform(dash.matrix_world)
    top = max(v.co.y for v in bm.verts)
    # The end slice's profile: every edge whose two ends lie on the outboard slice (it is closed to the dash's
    # surface on both sides, not an open boundary: only its top and bottom corners are).
    ends = [e for e in bm.edges if all(v.co.y > top - 0.004 for v in e.verts)]
    # The end edges into one chain, bottom to top.
    links = {}
    for e in ends:
        a, b = e.verts
        links.setdefault(a, []).append(b)
        links.setdefault(b, []).append(a)
    starts = [v for v, n in links.items() if len(n) == 1] or list(links)
    chain = [min(starts, key=lambda v: v.co.z)]
    while True:
        nxt = [v for v in links[chain[-1]] if v not in chain]
        if not nxt:
            break
        chain.append(nxt[0])
    points = [v.co.copy() for v in chain]
    bm.free()
    # Only the end above the edge plane is carried out (step 'edge' cuts the dash's end below it); the chain starts at the
    # plane, where its lowest kept edge crosses it.
    co, no = edge_plane()
    side = [(q - co).dot(no) for q in points]
    keep = [i for i, s in enumerate(side) if s >= 0]
    if keep and keep[0] > 0:
        i = keep[0]
        t0 = side[i - 1] / (side[i - 1] - side[i])
        points = [points[i - 1].lerp(points[i], t0)] + [points[j] for j in keep]
    elif keep:
        points = [points[j] for j in keep]
    out = []
    met = 0
    for p in points:
        best = None
        for t in trees:
            hit = t.ray_cast(p + Vector((0, 0.001, 0)), Vector((0, 1, 0)), SEAL_REACH)
            if hit[0] is not None and (best is None or hit[3] < best):
                best = hit[3]
        met += best is not None
        out.append(best)
    known = [d for d in out if d is not None]
    for i, d in enumerate(out):   # a point that met nothing takes its nearest neighbour's reach
        if d is None:
            near = [(abs(j - i), out[j]) for j in range(len(out)) if out[j] is not None]
            out[i] = min(near)[1] if near else SEAL_FALLBACK
    out = [max(out[max(0, i - SEAL_SMOOTH):i + SEAL_SMOOTH + 1]) for i in range(len(out))]
    seal = bmesh.new()
    inner = [seal.verts.new(p) for p in points]
    outer = [seal.verts.new(p + Vector((0, d + SEAL_TUCK, 0))) for p, d in zip(points, out)]
    for i in range(len(points) - 1):
        f = seal.faces.new((inner[i], inner[i + 1], outer[i + 1], outer[i]))
        f.normal_update()
        if f.normal.dot(DRIVER_EYE - f.calc_center_median()) < 0:
            f.normal_flip()
    me = bpy.data.meshes.new(SEAL_NAME)
    seal.to_mesh(me)
    seal.free()
    me.materials.append(bpy.data.materials[LOWER_POLYMER])
    old = bpy.data.objects.get(SEAL_NAME)
    if old is not None:
        bpy.data.objects.remove(old, do_unlink=True)
    obj = bpy.data.objects.new(SEAL_NAME, me)
    rebuild_collection().objects.link(obj)
    log(f'seal: the dash\'s end ({len(points)} points, z {points[0].z:.3f}..{points[-1].z:.3f}) carried out '
        f'{min(out) * 100:.1f}-{max(out) * 100:.1f} cm (+{SEAL_TUCK * 100:.1f}) to the door or body; {met} met within '
        f'{SEAL_REACH} m' + ('' if known else ' (none: fallback reach)'))


def step_edge():
    """The owner, 2026-12-10 (a red line on the game's picture): outboard of the flight display the dash ran on below the
    display's bottom line and folded down to the door. The dash's faces outboard of EDGE_FROM_Y are cut at the edge plane
    (the display's bottom line continued, as the driver sees it) and what lies below it goes: the dash ends in a straight
    lower edge from the display to the door."""
    dash = bpy.data.objects['Dash | rebuilt']
    co, no = edge_plane()
    mw = dash.matrix_world
    lco = mw.inverted() @ co
    lno = (mw.to_3x3().transposed() @ no).normalized()
    bm = bmesh.new()
    bm.from_mesh(dash.data)
    before = len(bm.faces)
    region = [f for f in bm.faces if any((mw @ v.co).y > EDGE_FROM_Y for v in f.verts)]
    geom = list({e for f in region for e in f.edges}) + list({v for f in region for v in f.verts}) + region
    bmesh.ops.bisect_plane(bm, geom=geom, plane_co=lco, plane_no=lno, clear_inner=True)
    loose = [v for v in bm.verts if not v.link_faces]
    bmesh.ops.delete(bm, geom=loose, context='VERTS')
    after = len(bm.faces)
    bm.to_mesh(dash.data)
    bm.free()
    dash.data.update()
    log(f'edge: the dash outboard of y {EDGE_FROM_Y} cut at the display\'s bottom line continued; {before} faces, now {after}')


DOORCARD_BODY = 'CIN_VEH_AsariCar_Skel_MAT_2b'   # the game's roof atlas (navy, a woven pattern), on the doors' cabin side
DOORCARD_SIDE = 0.45     # a face this far out to either side (|y|) is a door's, not the console's
DOORCARD_TOP = 1.10      # and below this height (the window's sill): the roof keeps its atlas


def step_doorcard():
    """The owner, 2026-12-10: the left door doesn't mix with the cabin, and along its bottom an alternating pattern
    doesn't fit. The doors' cabin side (the door trim's and the car body's door panels, both sides) wore the game's navy
    roof atlas, a woven pattern, against the graphite dash beside it. Every face of it below the window's sill that faces
    the driver's eye takes the dash's polymer (as a door card does); the faces turned away (the outside, the hidden
    undersides) and the roof keep the atlas. (The first cut, by faces turned to -y alone, left the trim's top and the
    body's panels in the weave: seen in the game, v019.)"""
    polymer = bpy.data.materials[LOWER_POLYMER]
    for name in (DOOR_TRIM, 'Cinematic skycar'):
        o = bpy.data.objects.get(name)
        if o is None:
            log('doorcard: no', name, '; skipped')
            continue
        me = o.data
        slot = next((i for i, m in enumerate(me.materials) if m == polymer), None)
        if slot is None:
            me.materials.append(polymer)
            slot = len(me.materials) - 1
        paint = {i for i, m in enumerate(me.materials) if m and m.name == DOORCARD_BODY}
        mw = o.matrix_world
        nm = mw.to_3x3().inverted().transposed()
        moved = kept = 0
        for p in me.polygons:
            if p.material_index not in paint:
                continue
            c = mw @ p.center
            if name != DOOR_TRIM and (abs(c.y) < DOORCARD_SIDE or c.z > DOORCARD_TOP):   # the trim is all door
                continue
            if (nm @ p.normal).dot(DRIVER_EYE - c) > 0:
                p.material_index = slot
                moved += 1
            else:
                kept += 1
        log(f'doorcard: {name}: {moved} faces of the doors facing the driver take {polymer.name}; {kept} turned away keep the paint')


STEPS = {'bake': step_bake, 'floor': step_floor, 'lower': step_lower, 'door': step_door, 'dash': step_dash, 'gauges': step_gauges, 'groove': step_groove, 'hub': step_hub, 'trim': step_trim, 'patch': step_patch, 'console': step_console, 'seal': step_seal, 'edge': step_edge, 'doorcard': step_doorcard}
# 'trim' (the game's white pattern carried onto the dash, 2026-12-09) left the defaults on 2026-12-10: the owner wants none.
DEFAULT_STEPS = ['door', 'dash', 'gauges', 'groove', 'hub', 'patch', 'floor', 'lower', 'seal', 'edge', 'doorcard', 'bake']


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    out, steps = args[0], args[1:] or DEFAULT_STEPS
    OUT[:] = [out]
    bpy.context.scene.frame_set(20)
    for name in steps:
        STEPS[name]()
    bpy.ops.wm.save_as_mainfile(filepath=out, copy=True, compress=True)
    log('saved', out)


main()
