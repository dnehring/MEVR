# SPDX-License-Identifier: GPL-3.0-only
"""Build original door cards in an empty Blender scene. Dimensions in metres.
Usage: blender -b -t 4 --factory-startup -P door_cards.py -- OUTPUT_DIRECTORY
"""
import sys
import math
import json
import struct
from pathlib import Path
import bpy
import bmesh
from mathutils import Vector

OFFSET = Vector((-.06574, .26040, .62530))
BUDGET = 1400  # both doors including jambs
FINISHES = [('Graphite', (40,42,46), .74), ('Leather', (60,60,63), .68),
            ('Satin', (72,72,75), .42)]


def generate(folder):
    folder.mkdir(parents=True, exist_ok=True)
    vertices, faces, ids = [], [], []

    def sweep(start, end, steps, profile, slot):
        first = len(vertices)
        for i in range(steps+1):
            t = i / steps
            x = start + (end-start)*t
            yz = profile(x,t)
            n = len(yz)
            base = len(vertices)
            # Separate setbacks allow for the passenger side's narrower opening.
            y = (.642 if side == 1 else -.948) - side*.041*(x-1.55)**2
            vertices.extend(Vector((x,y+side*q,z))+OFFSET for q,z in yz)
            if i:
                for j in range(n):
                    a, b = base+j, base+(j+1)%n
                    faces.append((a-n,b-n,b,a))
                    ids.append(slot)
        faces.extend([tuple(range(first,first+n)),tuple(range(base,base+n))])
        ids.extend([slot,slot])

    def crown(x):
        return .826+.038*(x-1.54)**2

    def card(x,t):
        h = crown(x)
        return [(0,.382),(.087,.382),(.139 if side==1 else .118,h+.017),(.009,h),(-.014,h-.012),
                (-.018,h-.027),(-.015,h-.066),(.004,.498)]

    def inset(x,t):
        z = .546+.062*(x-1.26)**2
        top = crown(x)-.089
        taper = .018*(2*t-1)**6
        return [(.009,z+taper),(-.022,z+taper),(-.029,z+.018+taper),
                (-.03,top-.012-taper),(-.022,top-taper),(.009,top-taper)]

    def pull(x,t):
        z = .552+.06*(x-1.26)**2
        reach = .036+.048*math.sin(math.pi*t)
        return [(-.014,z-.033),(-reach+.008,z-.031),(-reach,z-.019),
                (-reach,z),(-reach+.009,z+.007),(-.014,z+.007)]

    def jamb(x,t):
        h = crown(x)+.008
        return [(-.009,.353),(.061,.353),(.113,h+.014),(.003,h),(-.009,h-.016)]

    for side in (1,-1):
        sweep(.74,2.26,12,card,0)
        sweep(.816,2.19,12,inset,1)
        sweep(1.135,2.034,10,pull,0)
        sweep(1.215,1.954,10,lambda x,t:[
            (q,.552+.06*(x-1.26)**2+h) for q,h in
             [(-.041,.003),(-.048,.003),(-.048,.008),(-.041,.008)]],2)
        sweep(.61,.731,1,jamb,0)
        sweep(2.268,2.352,1,jamb,0)
        sweep(.61,2.439,10,lambda x,t:[
            (-.026,.327),(.053,.327),(.053,.377),(-.018,.377)],0)

    mesh = bpy.data.meshes.new('Door cards')
    mesh.from_pydata(vertices,[],faces)
    for name,rgb,roughness in FINISHES:
        mat = bpy.data.materials.new('MEVR_Skycar_'+name)
        mat.use_nodes = True
        shader = mat.node_tree.nodes.get('Principled BSDF')
        shader.inputs['Base Color'].default_value = (*[(c/255)**2.2 for c in rgb],1)
        shader.inputs['Roughness'].default_value = roughness
        shader.inputs['Specular IOR Level'].default_value = .2 if name!='Satin' else .36
        mesh.materials.append(mat)
    for p,i in zip(mesh.polygons,ids):
        p.material_index = i
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces))
    bmesh.ops.triangulate(bm,faces=list(bm.faces))
    assert all(e.is_manifold for e in bm.edges)
    assert all(f.calc_area()>1e-9 for f in bm.faces)
    for f in bm.faces:
        f.smooth = True
    for e in bm.edges:
        e.smooth = e.calc_face_angle(0)<.48
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()
    uv = mesh.uv_layers.new()
    for p in mesh.polygons:
        axes = sorted(range(3),key=lambda k:abs(p.normal[k]))[:2]
        axes.sort()
        for i in p.loop_indices:
            co = mesh.vertices[mesh.loops[i].vertex_index].co
            uv.data[i].uv = tuple(co[k]*3 for k in axes)
    obj = bpy.data.objects.new('MEVR door cards',mesh)
    bpy.context.scene.collection.objects.link(obj)
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active=obj
    path=folder/'doors.glb'
    bpy.ops.export_scene.gltf(filepath=str(path),use_selection=True,export_animations=False,
                              export_skins=False,export_tangents=True)
    data=path.read_bytes()
    doc=json.loads(data[20:20+struct.unpack_from('<I',data,12)[0]])
    assert len(doc['meshes'])==1 and not doc.get('images')
    assert {m['name'] for m in doc['materials']}=={'MEVR_Skycar_'+f[0] for f in FINISHES}
    prim=doc['meshes'][0]['primitives']
    assert all({'TEXCOORD_0','NORMAL','TANGENT'}<=set(p['attributes']) for p in prim)
    count=sum(doc['accessors'][p['indices']]['count'] for p in prim)//3
    assert count==len(mesh.polygons) and count<=BUDGET, count
    print('Doors:',count,'triangles,',len(prim),'sections')
    return obj


if __name__=='__main__':
    bpy.ops.wm.read_factory_settings(use_empty=True)
    generate(Path(sys.argv[sys.argv.index('--')+1]).resolve())
