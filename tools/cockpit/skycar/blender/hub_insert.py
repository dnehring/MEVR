# SPDX-License-Identifier: GPL-3.0-only
"""A static insert for the v022 sleeve, in lab coordinates. The host draws the light."""
import math
import bpy
from mathutils import Vector


def dial_rims():
    """Turn independent annular rims around the axes of the lab's three procedural dial cylinders."""
    result = []
    for stem in ('Upper', 'Driver', 'Passenger'):
        name = stem + ' center gauge'
        dial = bpy.data.objects[name + ' | dial face']
        mesh = dial.data
        cap = max(mesh.polygons, key=lambda face: face.area)
        axis = (dial.matrix_world.to_3x3() @ cap.normal).normalized()
        if axis.x > 0:
            axis.negate()
        points = [dial.matrix_world @ v.co for v in mesh.vertices]
        origin = sum(points, Vector()) / len(points)
        radius = max((p-origin).cross(axis).length for p in points)
        right = axis.orthogonal().normalized()
        up = axis.cross(right)
        rings = ((.92, .001), (.96, .005), (1.025, .005), (1.06, .003), (1.06, -.004))
        count = 32
        vertices, faces = [], []
        for k, (scale, depth) in enumerate(rings):
            for i in range(count):
                angle = math.tau*i/count
                vertices.append(origin + axis*depth + radius*scale*(right*math.cos(angle)+up*math.sin(angle)))
                if k:
                    a, b = count*k+i, count*k+(i+1)%count
                    faces.append((a-count,a,b,b-count))
        rim = bpy.data.meshes.new(name + ' rim')
        rim.from_pydata(vertices, [], faces)
        rim.update()
        uv = rim.uv_layers.new(name='UVMap')
        for f in rim.polygons:
            start = rim.loops[f.loop_start].vertex_index % count
            for j in f.loop_indices:
                row, col = divmod(rim.loops[j].vertex_index, count)
                uv.data[j].uv = ((col if col>=start else count)/count, row/4)
        rim.materials.append(bpy.data.materials.new(name + ' satin rim'))
        obj = bpy.data.objects.new(name + ' | turned rim', rim)
        bpy.context.scene.collection.objects.link(obj)
        result.append(obj)
    return result



def build():
    # Match hub_mesh.py. X is forward, Blender Y is left. Depth increases into the dash.
    eye = Vector((1.644221, .289159, 1.274534))
    centre = eye + Vector((.638, -.018, -.398))
    forward = Vector((.988, 0, -.155)).normalized()
    up = Vector((-forward.z, 0, forward.x))
    count = 64
    vertices, faces, slots = [], [], []
    # radius, setback, material of the band leading to this circle
    for radius, depth, slot in [(.067,.005,0), (.070,.003,0), (.073,.003,1),
                                (.077,.007,1), (.079,.016,0), (.079,.076,0)]:
        start = len(vertices)
        for i in range(count):
            t = math.tau*i/count
            vertices.append(centre + forward*depth + radius*(Vector((0,-math.cos(t),0))+up*math.sin(t)))
        if start:
            for i in range(count):
                a, b = start+i, start+(i+1)%count
                faces.append((a-count,a,b,b-count))
                slots.append(slot)
    faces.extend([tuple(range(count)),tuple(reversed(range(start,start+count)))])
    slots.extend([0,0])
    mesh = bpy.data.meshes.new('Hub insert')
    mesh.from_pydata(vertices,[],faces)
    mesh.update()
    for name, shade, roughness in [('Hub graphite',.023,.73),('Hub satin rim',.105,.42)]:
        mat = bpy.data.materials.new(name)
        mat.use_nodes = True
        node = mat.node_tree.nodes.get('Principled BSDF')
        node.inputs['Base Color'].default_value = (shade,shade,shade*1.08,1)
        node.inputs['Roughness'].default_value = roughness
        mesh.materials.append(mat)
    uv = mesh.uv_layers.new(name='UVMap')
    for face, slot in zip(mesh.polygons,slots):
        face.material_index = slot
        face.use_smooth = len(face.vertices)==4
        axes = sorted(sorted(range(3),key=lambda i: abs(face.normal[i]))[:2])
        for j in face.loop_indices:
            v = vertices[mesh.loops[j].vertex_index]-centre
            uv.data[j].uv = tuple(.5+v[k]*4 for k in axes)
    obj = bpy.data.objects.new('Fixed hub insert',mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj
