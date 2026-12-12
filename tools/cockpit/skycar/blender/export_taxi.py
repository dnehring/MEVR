# SPDX-License-Identifier: MIT
"""The near-field scene (nearfield.py's output) as the taxi.glb that build pass 1 reads (`stock-material-build`), plus the
textures and finishes the interior pass (`interior-build ... nearfield=<folder>`) gives the new parts.

Runs on the near-field scene (local: it holds the game's cutscene taxi) and the lab's stock taxi skeleton:

    blender -b --factory-startup <Illium_Skycar_v016.blend> --python export_taxi.py -- <out folder> --rig <stock-taxi.glb> [--report]

Writes into <out folder>: taxi.glb (one skinned mesh on the taxi's skeleton, every vertex on 'Chassis', as the lab's
export_taxi_prototype.py made it) and nearfield\\ (Dash_Diffuse.png and Dash_Groove_Normal.png, the dash's two bakes from
nearfield.py's step 'bake'; Floor_Weave_Diffuse.png and Floor_Weave_Normal.png, one tile of the woven floor mat baked from its
own material; finishes.json, the colours). Everything in it is game data (the cabin is the game's taxi with our edits) except
the floor tile and finishes.json, which are ours. --report prints the slots and the vertex count and writes nothing.

--parts (research/130 step 2, no --rig): only our own objects, none of 'Cinematic Skycar' or GAME_GEOMETRY (the game draws
its own car at run time), one unskinned mesh in the taxi's component space, as parts.glb beside the same nearfield\\ folder;
`mevr-skycar parts-build` makes our own package from it.

The mesh's material slots, in this order (pass 1 and the interior pass rely on it; pass 1 checks it):
  0 Body  1 Roof (the game's interior)  2 Glass  3 Graphite  4 Satin  5 Amber  6 Leather  7 Stitch  8 Floor  9 Dash
The game's mesh holds at most 65,536 vertices (16-bit indices): the report counts them as the game will (one per position,
normal and UV).
"""
import ast
import json
import math
import os
import shutil
import sys

import bpy
from mathutils import Matrix, Vector

OFFSET = Vector((-.06574, .26040, .62530))   # the lab's: the cabin onto the taxi skeleton's chassis (seat.json)
COLLECTIONS = ('Cinematic Skycar', 'Dash inserts - pass 02', 'Skycar electronics', 'Skycar | cabin lighting',
               'Skycar | instrument inserts', 'Near-field rebuild')
SKIP = {'Original wheel - rotating transparent grips', 'Main autopilot panel', 'Vehicle plan readout', 'Lower vehicle readout',
        'Driver recess | flight systems', 'Passenger recess | route preview',
        'Upper center dial | projected halo', 'Left center dial | projected halo', 'Right center dial | projected halo'}
# --parts keeps these from SKIP as plain panels in the dash's polymer (label()):
# without it the dash's slot behind the passenger display is open to the street (the leak check, research/130 5f).
RECESS_BACKS = {'Passenger recess | route preview'}
LABELS = ('Body','Roof', 'Glass', 'Graphite', 'Satin', 'Amber', 'Leather', 'Stitch', 'Floor', 'Dash')
DASH_OBJECT = 'Dash | rebuilt'
# Objects outside 'Cinematic Skycar' that are the game's geometry all the same: --parts leaves them to the game's car.
GAME_GEOMETRY = {'Original wheel - static center hub'}   # the game's 4,080 hub triangles (hub-triangles.json)
VERTEX_LIMIT = 65536
FLOOR_TILE_PERIODS = 12     # the floor tile spans this many rib pitches each way (a whole number of weave cells either way
FLOOR_TILE_SIZE = 512       # Blender's checker is read): 72 mm at 6 mm ribs, 0.14 mm a texel
NEARFIELD = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'nearfield.py')


def log(*parts):
    print('EXPORT', *parts)


def nearfield_constants():
    """nearfield.py's finishes, read from its source (one place for the numbers)."""
    tree = ast.parse(open(NEARFIELD, encoding='utf-8').read())
    out = {}
    for node in tree.body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            try:
                out[node.targets[0].id] = ast.literal_eval(node.value)
            except ValueError:
                pass
    return out


def label(mat, obj, polymer=None):
    if obj.name == DASH_OBJECT:
        return 'Dash'
    if mat is not None and mat.name == polymer:
        return 'Dash'   # the console's base (nearfield.py's step 'lower'): the dash's own material, on a plain patch of its bakes
    if obj.name in RECESS_BACKS:
        return 'Dash'   # its screen material classed as Graphite sampled the game's texture atlas: a red scrap on the dash
    t = mat.name.casefold() if mat else ''
    if t.startswith('card mevr_skycar_satin'):
        return 'Satin'
    if 'piping' in t:
        return 'Satin'  # research/130 5g (step 4): v022's amber piping is not the game interior's palette
    if 'floor mat' in t or 'rubber liner' in t:
        return 'Floor'
    if 'leather' in t:
        return 'Leather'
    if 'thread' in t:
        return 'Stitch'
    # The lab's classify (export_taxi_prototype.py), unchanged.
    if 'mat_1b' in t or 'mat_1a' in t:
        return 'Body'
    if 'glazing' in t or 'mat_3a' in t:
        return 'Glass'
    if 'dash |' in t or 'polymer.001' in t or 'mat_2b' in t:
        return 'Roof'
    if any(k in t for k in ('amber diffuser', 'glow')):
        return 'Amber'
    if any(k in t for k in ('bezel', 'satin rim', 'satin upper', 'satin edge', 'metal')):
        return 'Satin'
    return 'Graphite'


def srgb(linear):
    c = max(0.0, min(1.0, linear))
    return round(255 * (c * 12.92 if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055))


def count_vertices(mesh):
    """Vertices as the game's mesh holds them: one per distinct position, normal and UV (per slot)."""
    uv = mesh.uv_layers[0].data if mesh.uv_layers else None
    normals = mesh.corner_normals
    seen, per = set(), {}
    for p in mesh.polygons:
        for li in p.loop_indices:
            n = normals[li].vector
            key = (p.material_index, mesh.loops[li].vertex_index, round(n.x, 3), round(n.y, 3), round(n.z, 3),
                   (round(uv[li].uv.x, 5), round(uv[li].uv.y, 5)) if uv else None)
            if key not in seen:
                seen.add(key)
                per[p.material_index] = per.get(p.material_index, 0) + 1
    return len(seen), per


def plain_dash_patch(consts, window=24, tolerance=6):
    """A UV point at the centre of a window x window texel square where the dash's colour bake is its plain graphite (its
    commonest colour, every texel baked) and its normal bake flat: other parts drawn with the dash's material (the console's
    base) take their UVs there, so they read as the dash does with no pattern and no groove."""
    import numpy as np
    def pixels(name):
        # The scene's packed bake, else the one nearfield.py saved next to the scene (as the copy at the end).
        beside = os.path.join(os.path.dirname(bpy.data.filepath), name + '.png')
        img = bpy.data.images.load(beside, check_existing=True) if os.path.exists(beside) else bpy.data.images.get(name)
        if img is None:
            raise SystemExit(f'export_taxi.py: the scene has no {name} (rerun nearfield.py with step bake)')
        img.colorspace_settings.name = 'Non-Color'   # the PNG's own values, not linearised
        w, h = img.size
        px = np.empty(w * h * 4, dtype=np.float32)
        img.pixels.foreach_get(px)
        return (px.reshape(h, w, 4)[:, :, :3] * 255).round().astype(np.int16), w, h
    albedo, w, h = pixels(consts['BAKE_ALBEDO'])
    normal, nw, nh = pixels(consts['BAKE_IMAGE'])
    if (nw, nh) != (w, h):
        raise SystemExit('export_taxi.py: the dash\'s two bakes differ in size')
    baked = albedo.max(axis=2) >= 24
    flat_colours = albedo[baked].reshape(-1, 3)
    values, counts = np.unique(flat_colours, axis=0, return_counts=True)
    common = values[counts.argmax()]
    plain = baked & (np.abs(albedo - common).max(axis=2) <= tolerance) & \
        (np.abs(normal - np.array([128, 128, 255])).max(axis=2) <= tolerance)
    # The windows wholly plain: a summed-area table over the mask.
    s = np.pad(plain.astype(np.int32).cumsum(0).cumsum(1), ((1, 0), (1, 0)))
    full = s[window:, window:] - s[:-window, window:] - s[window:, :-window] + s[:-window, :-window] == window * window
    ys, xs = np.nonzero(full)
    if len(ys) == 0:
        raise SystemExit('export_taxi.py: no plain patch in the dash\'s bakes for the console\'s base')
    k = len(ys) // 2   # one from the middle of the candidates, away from the image's edges
    u, v = (xs[k] + window / 2) / w, (ys[k] + window / 2) / h   # Blender's pixel rows run bottom-up, as its V does
    log(f'dash material elsewhere: plain patch at uv ({u:.4f}, {v:.4f}) (colour {tuple(int(c) for c in common)}, '
        f'{len(ys)} plain {window}-texel windows)')
    return Vector((u, v)), window / max(w, h)


PLAIN_SPREAD = 0.02   # the console base's UVs round the plain patch: metres times this (a 30 cm face spans 0.006, 12 texels)


def bake_floor_tile(folder, consts):
    """One tile of the woven floor mat, from its own Blender material (the one the owner picked by render): a plane whose
    'UVMap' (which the material reads, in metres) spans the tile, baked over a second UV map that spans 0..1."""
    kind = consts['FLOOR_FINISH']
    name, rgb, rough, pitch = consts['FLOOR_FINISHES'][kind]
    mat = bpy.data.materials[name]
    period = FLOOR_TILE_PERIODS * pitch
    mesh = bpy.data.meshes.new('Floor tile bake')
    mesh.from_pydata([(0, 0, 0), (period, 0, 0), (period, period, 0), (0, period, 0)], [], [(0, 1, 2, 3)])
    metres = mesh.uv_layers.new(name='UVMap')
    unit = mesh.uv_layers.new(name='BakeUV')
    for li, (u, v) in enumerate(((0, 0), (1, 0), (1, 1), (0, 1))):
        metres.data[li].uv = (u * period, v * period)
        unit.data[li].uv = (u, v)
    unit.active = True
    unit.active_render = True
    mesh.materials.append(mat)
    obj = bpy.data.objects.new('Floor tile bake', mesh)
    bpy.context.scene.collection.objects.link(obj)
    scene = bpy.context.scene
    engine = scene.render.engine
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = 4
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    paths = {}
    for kind_name, bake_type, colour in (('Floor_Weave_Diffuse', 'DIFFUSE', 'sRGB'), ('Floor_Weave_Normal', 'NORMAL', 'Non-Color')):
        img = bpy.data.images.new(kind_name, FLOOR_TILE_SIZE, FLOOR_TILE_SIZE, alpha=False, float_buffer=False)
        img.colorspace_settings.name = colour
        node = mat.node_tree.nodes.new('ShaderNodeTexImage')
        node.image = img
        mat.node_tree.nodes.active = node
        if bake_type == 'DIFFUSE':
            bpy.ops.object.bake(type='DIFFUSE', pass_filter={'COLOR'}, margin=0)
        else:
            bpy.ops.object.bake(type='NORMAL', normal_space='TANGENT', margin=0)
        mat.node_tree.nodes.remove(node)
        img.filepath_raw = paths.setdefault(kind_name, os.path.join(folder, kind_name + '.png'))
        img.file_format = 'PNG'
        img.save()
    scene.render.engine = engine
    bpy.data.objects.remove(obj, do_unlink=True)
    log(f'floor tile: {kind} ({name}), {period * 1000:.0f} mm square at {FLOOR_TILE_SIZE} px, baked from its material')
    return period


SKIRT_LENGTH = 0.06   # metres: the widest gap the leak check found between our dash's edge and the game's faces was 4.8 cm
SKIRT_ZMIN = 1.35     # the dash's upper edge (taxi z over 135): its far edge under the windscreen
SKIRT_ENDS = 0.60     # and its two ends whole (taxi |y| over 60), where it meets the doors' trim, toward the door:
SKIRT_END_LENGTH = {'passenger': 0.09, 'driver': 0.05}   # the shortest that close the leak check's holes (driver 2 cm: 15 rays)


def dash_skirt(data):
    """research/130 5f: our dash's outline carried on SKIRT_LENGTH, so no gap is left where the hidden surround used to meet
    the cowl, the windscreen and the doors' trim (the leak check's holes). The longest open loop is the outline: its upper part
    goes on in the plane of its own faces (under the windscreen); its two ends (|y| over SKIRT_ENDS) go SKIRT_END_LENGTH straight
    out toward their door, two-sided (the ends curl, so no one facing is the seat's). The other open loops (the hub's and the gauges'
    openings) get walls running back behind the dash's face. Each new face takes its neighbour's material and UVs (moved a
    little outward, not collapsed: the game builds tangents from them)."""
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(data)
    open_edges = {e for e in bm.edges if len(e.link_faces) == 1}
    loops, seen = [], set()
    for e in open_edges:
        if e in seen:
            continue
        loop, stack = [], [e]
        while stack:
            x = stack.pop()
            if x in seen:
                continue
            seen.add(x)
            loop.append(x)
            stack.extend(n for v in x.verts for n in v.link_edges if n in open_edges and n not in seen)
        loops.append(loop)
    outline = max(loops, key=lambda l: sum(e.calc_length() for e in l))
    edges = [e for e in outline if min(v.co.z for v in e.verts) > SKIRT_ZMIN or min(abs(v.co.y) for v in e.verts) > SKIRT_ENDS]
    out = {}
    for e in edges:
        f = e.link_faces[0]
        a, b = e.verts
        d = (b.co - a.co).cross(f.normal).normalized()
        if d.dot((a.co + b.co) / 2 - f.calc_center_median()) < 0:
            d = -d
        for v in (a, b):
            out[v] = out.get(v, Vector()) + d
    # The other open loops (the openings the hub, the gauges and the passenger display sit in) get walls running back behind
    # the dash's face (against its normal: in Blender's frame the drawn side is the face's normal), as a recess has sides.
    walls = [e for l in loops if l is not outline for e in l]
    for e in walls:
        for v in e.verts:
            out[v] = out.get(v, Vector()) - e.link_faces[0].normal
    ends = {e for e in edges if min(abs(v.co.y) for v in e.verts) > SKIRT_ENDS}
    for v in {v for e in ends for v in e.verts}:
        out[v] = Vector((0, 1 if v.co.y > 0 else -1, 0))
    edges = edges + walls

    def length(v, o):
        # This frame's y is the taxi's the other way round: the passenger's end is at negative y.
        if o.z == 0 and o.x == 0:
            return SKIRT_END_LENGTH['passenger' if v.co.y < 0 else 'driver']
        return SKIRT_LENGTH
    new = {v: bm.verts.new(v.co + o.normalized() * length(v, o)) for v, o in out.items()}
    uv_layers = bm.loops.layers.uv.values()
    made = 0

    def quad(corners, f, loop, a, b, na, nb):
        nonlocal made
        face = bm.faces.new(corners)
        face.material_index = f.material_index
        for layer in uv_layers:
            centre = sum((l[layer].uv for l in f.loops), Vector((0, 0))) / len(f.loops)
            ua, ub = loop[layer].uv.copy(), loop.link_loop_next[layer].uv.copy()
            uvs = {a: ua, b: ub}
            for l in face.loops:
                if l.vert in uvs:
                    l[layer].uv = uvs[l.vert]
                else:
                    src = ua if l.vert is na else ub
                    step = src - centre
                    l[layer].uv = src + (step.normalized() * 0.002 if step.length > 0 else Vector((0, 0)))
        made += 1

    for e in edges:
        f = e.link_faces[0]
        loop = next(l for l in f.loops if l.edge == e)   # runs loop.vert -> loop.link_loop_next.vert in f's order
        a, b = loop.vert, loop.link_loop_next.vert
        quad((b, a, new[a], new[b]), f, loop, a, b, new[a], new[b])   # the shared edge the other way round: f's facing
        if e in ends:   # and its back, on corners of its own (bmesh keeps one face per set of corners)
            a2, b2, na2, nb2 = (bm.verts.new(v.co) for v in (a, b, new[a], new[b]))
            quad((a2, b2, nb2, na2), f, loop, a2, b2, na2, nb2)
    bm.to_mesh(data)
    bm.free()
    log(f'dash skirt: {made} faces, {len(edges) - len(walls)} along the outline ({len(outline)} edges, {len(ends)} at the ends), '
        f'{len(walls)} walls round {len(loops) - 1} openings')


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    out = args[0]
    rig_path = args[args.index('--rig') + 1] if '--rig' in args else None
    report = '--report' in args
    # --parts (research/130): only our own objects (no 'Cinematic Skycar': the game draws its own car), unskinned, in the
    # taxi's component space, as parts.glb: the source of our own package (`mevr-skycar parts-build`).
    parts = '--parts' in args
    if not report and not rig_path and not parts:
        raise SystemExit('export_taxi.py: --rig <stock-taxi.glb> (the lab\'s le2-first-person-v001\\stock-taxi.glb)')
    consts = nearfield_constants()
    scene = bpy.context.scene
    scene.frame_set(20)
    sources = [o for name in COLLECTIONS if name in bpy.data.collections and not (parts and name == 'Cinematic Skycar')
               for o in bpy.data.collections[name].objects
               if o.type == 'MESH' and o.name not in (SKIP - RECESS_BACKS if parts else SKIP) and not o.hide_render and not (parts and o.name in GAME_GEOMETRY)]
    if parts and '--door-cards' in args:
        import runpy
        from pathlib import Path
        cards = runpy.run_path(os.path.join(os.path.dirname(NEARFIELD), '..', 'door_cards.py'))
        obj = cards['generate'](Path(out))
        obj.location = -OFFSET
        for mat in obj.data.materials:
            mat.name = "Card " + mat.name
        sources.append(obj)
        hub = runpy.run_path(os.path.join(os.path.dirname(NEARFIELD), "hub_insert.py"))
        sources.append(hub["build"]())
        sources = [o for o in sources if not o.name.endswith("center gauge | seated bezel")]
        sources.extend(hub["dial_rims"]())
    missing = [name for name in COLLECTIONS if name not in bpy.data.collections and not (parts and name in ('Skycar electronics', 'Skycar | cabin lighting'))]
    if missing:
        raise SystemExit(f'export_taxi.py: no collection {missing}: is this nearfield.py\'s output?')
    proxies = [bpy.data.materials.new('MEVR_Skycar_' + l) for l in LABELS]
    floor_tile = None
    nf = os.path.join(out, 'nearfield')
    if not report:
        os.makedirs(nf, exist_ok=True)
        floor_tile = bake_floor_tile(nf, consts)

    polymer = consts.get('LOWER_POLYMER')
    plain = None
    depsgraph = bpy.context.evaluated_depsgraph_get()
    pieces, by_object = [], {}
    for obj in sources:
        evaluated = obj.evaluated_get(depsgraph)
        data = bpy.data.meshes.new_from_object(evaluated, preserve_all_data_layers=True, depsgraph=depsgraph)
        data.transform(Matrix.Translation(OFFSET) @ evaluated.matrix_world)
        if parts and obj.name == DASH_OBJECT:
            dash_skirt(data)
        slots = [label(m, obj, polymer) for m in data.materials] or [label(None, obj)]
        # One UV map, 'UVMap': the dash's grid (its bakes are over it), the source's texture UVs elsewhere; parts with none
        # get the lab's flat projection (their finishes are uniform).
        keep = data.uv_layers.get('UVMap') or (data.uv_layers[0] if data.uv_layers else None)
        if keep is not None:
            for layer in [l for l in data.uv_layers if l.name != keep.name]:
                data.uv_layers.remove(layer)
            layer = data.uv_layers[0]
        else:
            layer = data.uv_layers.new(name='UVMap')
            for loop in data.loops:
                xyz = data.vertices[loop.vertex_index].co
                layer.data[loop.index].uv = (xyz.y * .27, xyz.z * .41)
        layer.name = 'UVMap'
        floor_slot, dash_slot = LABELS.index('Floor'), LABELS.index('Dash')
        targets = [LABELS.index(slots[min(p.material_index, len(slots) - 1)]) for p in data.polygons]
        data.materials.clear()   # (resets every face's index: they are set again below)
        for m in proxies:
            data.materials.append(m)
        for p, target in zip(data.polygons, targets):
            p.material_index = target
            if target == floor_slot and floor_tile:
                # The floor's UVs in tiles, each face's counted from its own corner tile (small numbers: the game keeps
                # UVs as half floats).
                cx = math.floor((p.center.x - OFFSET.x) / floor_tile)
                cy = math.floor((p.center.y - OFFSET.y) / floor_tile)
                for li in p.loop_indices:
                    co = data.vertices[data.loops[li].vertex_index].co - OFFSET
                    layer.data[li].uv = (co.x / floor_tile - cx, co.y / floor_tile - cy)
            elif target == dash_slot and obj.name != DASH_OBJECT:
                # The dash's material on another part: its UVs round a plain patch of the dash's bakes, projected along
                # the face's main axis and scaled small (a spread, not one point: the game builds tangents from them).
                if plain is None:
                    plain = plain_dash_patch(consts)
                point, reach = plain
                axis = max(range(3), key=lambda k: abs(p.normal[k]))
                a, b = [k for k in range(3) if k != axis]
                centre = p.center
                for li in p.loop_indices:
                    co = data.vertices[data.loops[li].vertex_index].co - centre
                    du = max(-reach / 2, min(reach / 2, co[a] * PLAIN_SPREAD))
                    dv = max(-reach / 2, min(reach / 2, co[b] * PLAIN_SPREAD))
                    layer.data[li].uv = (point.x + du, point.y + dv)
        counts = {}
        for p in data.polygons:
            counts[LABELS[p.material_index]] = counts.get(LABELS[p.material_index], 0) + 1
        by_object[obj.name] = counts
        piece = bpy.data.objects.new('LE2 export part', data)
        scene.collection.objects.link(piece)
        pieces.append(piece)
    bpy.ops.object.select_all(action='DESELECT')
    for o in pieces:
        o.select_set(True)
    bpy.context.view_layer.objects.active = pieces[0]
    bpy.ops.object.join()
    stock = bpy.context.object
    stock.name = 'MEVR_Skycar_Taxi'
    stock.data.name = stock.name
    used = sorted({p.material_index for p in stock.data.polygons})
    total, per = count_vertices(stock.data)
    for name, counts in sorted(by_object.items()):
        log(f'  {name}: ' + ', '.join(f'{k} {v}' for k, v in sorted(counts.items())))
    log('slots: ' + ', '.join(f'{i} {LABELS[i]} {per.get(i, 0)}' for i in range(len(LABELS))))
    log(f'{len(sources)} objects, {len(stock.data.polygons)} faces, {total} game vertices of {VERTEX_LIMIT}')
    if parts:
        log('parts: slots used ' + ', '.join(LABELS[i] for i in used))
    elif used != list(range(len(LABELS))):
        raise SystemExit(f'export_taxi.py: slots without faces: {[LABELS[i] for i in range(len(LABELS)) if i not in used]}')
    if total > VERTEX_LIMIT:
        raise SystemExit(f'export_taxi.py: {total} vertices, over the game mesh\'s {VERTEX_LIMIT}')
    if report:
        return
    if parts:
        stock.name = stock.data.name = 'MEVR_Skycab_Parts'
        bpy.ops.object.select_all(action='DESELECT')
        stock.select_set(True)
        bpy.context.view_layer.objects.active = stock
        glb = os.path.join(out, 'parts.glb')
        bpy.ops.export_scene.gltf(filepath=glb, use_selection=True, export_format='GLB', export_animations=False,
                                  export_apply=False, export_skins=False)
    else:
        glb = export_skinned(out, rig_path, stock)
    write_nearfield(nf, consts, floor_tile, total, plain or plain_dash_patch(consts))
    log('wrote', glb, 'and', nf)


def export_skinned(out, rig_path, stock):
    original = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=rig_path)
    rig = next(o for o in set(bpy.data.objects) - original if o.type == 'ARMATURE')
    assert len(rig.data.bones) > 50 and 'Chassis' in rig.data.bones and 'Camera' in rig.data.bones
    for o in set(bpy.data.objects) - original:
        if o is not rig:
            bpy.data.objects.remove(o, do_unlink=True)   # the stock taxi's own mesh, if the file carries it
    rig.name = 'MEVR_Skycar_TaxiSkeleton'
    rig.data.name = rig.name
    stock.parent = rig
    stock.matrix_parent_inverse = rig.matrix_world.inverted()
    group = stock.vertex_groups.new(name='Chassis')
    group.add(list(range(len(stock.data.vertices))), 1.0, 'REPLACE')
    mod = stock.modifiers.new('Factory chassis', 'ARMATURE')
    mod.object = rig
    bpy.ops.object.select_all(action='DESELECT')
    stock.select_set(True)
    rig.select_set(True)
    glb = os.path.join(out, 'taxi.glb')
    bpy.ops.export_scene.gltf(filepath=glb, use_selection=True, export_format='GLB', export_animations=False,
                              export_apply=False, export_def_bones=False)
    return glb


def write_nearfield(nf, consts, floor_tile, total, plain):
    # The dash's bakes: packed into the scene by nearfield.py, and saved next to it.
    for name in ('Dash_Diffuse', 'Dash_Groove_Normal'):
        img = bpy.data.images.get(name)
        beside = os.path.join(os.path.dirname(bpy.data.filepath), name + '.png')
        if os.path.exists(beside):
            shutil.copyfile(beside, os.path.join(nf, name + '.png'))
            continue
        if img is None:
            raise SystemExit(f'export_taxi.py: the scene has no {name} (rerun nearfield.py with step bake)')
        img.filepath_raw = os.path.join(nf, name + '.png')
        img.file_format = 'PNG'
        img.save()
    leather, thread = consts['PATCH_COLOURWAYS'][consts['PATCH_COLOURWAY']]
    fname, frgb, frough, fpitch = consts['FLOOR_FINISHES'][consts['FLOOR_FINISH']]
    finishes = {
        'leather': {'name': leather[0], 'srgb': [srgb(c) for c in leather[1]], 'roughness': leather[2]},
        'stitch': {'name': thread[0], 'srgb': [srgb(c) for c in thread[1]], 'roughness': thread[2]},
        'floor': {'name': fname, 'srgb': [srgb(c) for c in frgb], 'roughness': frough, 'pitch': fpitch,
                  'tile': floor_tile, 'kind': consts['FLOOR_FINISH']},
        'hub': {'tint': list(consts['HUB_TINT'])},   # the hub housing's colour times this (linear): satin charcoal
        'normalMaps': 'Blender tangent space (OpenGL, +Y up): flip green for the game',
        'vertices': total,
        # The plain patch of the dash's bakes in the package's UVs (glTF's V runs top-down): the game's console faces restyled
        # at run time take the dash's material there (mevr-skycar parts-build --restyle, research/130 5g).
        'plainDashUv': [plain[0].x, 1.0 - plain[0].y],
    }
    with open(os.path.join(nf, 'finishes.json'), 'w', encoding='utf-8') as f:
        json.dump(finishes, f, indent=2)


main()
