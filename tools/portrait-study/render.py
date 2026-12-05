# SPDX-License-Identifier: MIT
"""Render a cooked head and write a pixel-to-texture map with Blender 4.x.

blender -b -t 6 -P render.py -- surface.json face.png output [--scalp scalp.png]
"""

import argparse
from array import array
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Vector
import numpy as np


def point_at(obj, target):
    obj.rotation_euler = (target - obj.location).to_track_quat('-Z', 'Y').to_euler()


def material(name, color, texture=None, mapping=False, face_normal=None, hair=False):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    links = mat.node_tree.links
    shader = nodes.get('Principled BSDF')
    shader.inputs['Base Color'].default_value = (*color, 1)
    shader.inputs['Roughness'].default_value = 0.65
    shader.inputs['Specular IOR Level'].default_value = 0.22
    coords = nodes.new('ShaderNodeUVMap')
    coords.uv_map = 'Cooked UV0'
    if texture:
        image = nodes.new('ShaderNodeTexImage')
        image.image = bpy.data.images.load(str(texture.resolve()), check_existing=True)
        image.image.pack()
        links.new(coords.outputs['UV'], image.inputs['Vector'])
        if hair:
            # The game hair map packs strand data rather than literal RGB hair color.
            channels = nodes.new('ShaderNodeSeparateColor')
            colors = nodes.new('ShaderNodeValToRGB')
            colors.color_ramp.elements[0].color = (0.007, 0.004, 0.003, 1)
            colors.color_ramp.elements[1].color = (0.075, 0.045, 0.026, 1)
            links.new(image.outputs['Color'], channels.inputs[0])
            links.new(channels.outputs['Green'], colors.inputs[0])
            links.new(colors.outputs['Color'], shader.inputs['Base Color'])
            links.new(image.outputs['Alpha'], shader.inputs['Alpha'])
        else:
            # Cooked diffuse atlases can store a material mask in alpha. Keep the RGB data even at alpha zero.
            image.image.alpha_mode = 'CHANNEL_PACKED'
            links.new(image.outputs['Color'], shader.inputs['Base Color'])
    if face_normal:
        image = nodes.new('ShaderNodeTexImage')
        image.image = bpy.data.images.load(str(face_normal.resolve()), check_existing=True)
        image.image.colorspace_settings.name = 'Non-Color'
        image.image.pack()
        normal = nodes.new('ShaderNodeNormalMap')
        normal.uv_map = 'Cooked UV0'
        links.new(coords.outputs['UV'], image.inputs['Vector'])
        links.new(image.outputs['Color'], normal.inputs['Color'])
        links.new(normal.outputs['Normal'], shader.inputs['Normal'])
    if mapping:
        split = nodes.new('ShaderNodeSeparateXYZ')
        links.new(coords.outputs['UV'], split.inputs[0])
        flip = nodes.new('ShaderNodeMath')
        flip.operation = 'SUBTRACT'
        flip.inputs[0].default_value = 1
        links.new(split.outputs['Y'], flip.inputs[1])
        uv = nodes.new('ShaderNodeCombineXYZ')
        links.new(split.outputs['X'], uv.inputs['X'])
        links.new(flip.outputs[0], uv.inputs['Y'])
        uv.inputs['Z'].default_value = 1
        aov = nodes.new('ShaderNodeOutputAOV')
        aov.name = 'FaceUV'
        links.new(uv.outputs[0], aov.inputs['Color'])
    return mat


def build_head(args, project):
    data = json.loads(args.surface.read_text())
    face = args.face_slot
    if face is None:
        face = next(i for i, name in enumerate(data['materials']) if 'FACE_MAT' in name.upper())
    scalp = next((i for i, name in enumerate(data['materials']) if 'SCALP_MAT' in name.upper()), None)
    vertices = [(x / 10, -y / 10, z / 10) for x, y, z in (v['position'] for v in data['vertices'])]
    triangles = []
    slots = []
    for section in data['sections']:
        slot = section['slot']
        if 'LASH' in data['materials'][slot].upper():
            continue
        for tri in section['triangles']:
            triangles.append(tuple(tri))
            slots.append(slot)

    mesh = bpy.data.meshes.new(data['mesh'])
    mesh.from_pydata(vertices, [], triangles)
    mesh.update()
    face_triangles = [p for p in mesh.polygons if slots[p.index] == face and p.center.x > 0.75]
    if sum(p.normal.x for p in face_triangles) < 0:
        for polygon in mesh.polygons:
            polygon.flip()

    uv = mesh.uv_layers.new(name='Cooked UV0')
    for polygon in mesh.polygons:
        polygon.use_smooth = True
        for loop in polygon.loop_indices:
            u, v = data['vertices'][mesh.loops[loop].vertex_index]['uv']
            uv.data[loop].uv = (u, 1 - v)

    if all(vertex.get('normal') is not None for vertex in data['vertices']):
        # Match the game's shading across UV and material splits in the head mesh.
        if hasattr(mesh, 'use_auto_smooth'):
            mesh.use_auto_smooth = True
        mesh.normals_split_custom_set_from_vertices([
            Vector((nx, -ny, nz)).normalized() for nx, ny, nz in (v['normal'] for v in data['vertices'])
        ])

    for i, name in enumerate(data['materials']):
        if i == face:
            mat = material(name, (0.38, 0.25, 0.18), args.face, mapping=True, face_normal=args.face_normal)
        elif i == scalp:
            mat = material(name, (0.38, 0.25, 0.18), args.scalp)
        else:
            mat = material(name, (0.38, 0.34, 0.32), args.eyes)
        mesh.materials.append(mat)
    for polygon, slot in zip(mesh.polygons, slots):
        polygon.material_index = slot

    obj = bpy.data.objects.new(data['mesh'], mesh)
    project.collection.objects.link(obj)
    points = np.asarray(vertices)[np.unique(np.asarray(triangles)[np.asarray(slots) == face])]
    center = Vector((float(np.percentile(points[:, 0], 85)), 0, float((points[:, 2].min() + points[:, 2].max()) / 2)))
    return center, float(points[:, 2].max() - points[:, 2].min())


def add_light(scene, name, location, target, watts, size):
    light = bpy.data.lights.new(name, 'AREA')
    light.energy = watts
    light.shape = 'DISK'
    light.size = size
    obj = bpy.data.objects.new(name, light)
    scene.collection.objects.link(obj)
    obj.location = location
    point_at(obj, target)
    return obj


def attach_surface(scene, source, textures, hair=False, normals=None):
    asset = json.loads(source.read_text())
    vertices = [(x / 10, -y / 10, z / 10) for x, y, z in (v['position'] for v in asset['vertices'])]
    triangles = [tuple(reversed(t)) for s in asset['sections'] for t in s['triangles']]
    slots = [s['slot'] for s in asset['sections'] for _ in s['triangles']]
    mesh = bpy.data.meshes.new(asset['mesh'])
    mesh.from_pydata(vertices, [], triangles)
    mesh.update()
    uv = mesh.uv_layers.new(name='Cooked UV0')
    for polygon, slot in zip(mesh.polygons, slots):
        polygon.material_index = slot
        polygon.use_smooth = True
        for loop in polygon.loop_indices:
            u, v = asset['vertices'][mesh.loops[loop].vertex_index]['uv']
            uv.data[loop].uv = (u, 1-v)
    for slot, name in enumerate(asset['materials']):
        texture = textures[min(slot, len(textures)-1)]
        normal = normals[min(slot, len(normals)-1)] if normals else None
        mesh.materials.append(material(name, (0.30, 0.25, 0.21), texture, face_normal=normal, hair=hair))
    scene.collection.objects.link(bpy.data.objects.new(asset['mesh'], mesh))


def render(args):
    args.output.mkdir(parents=True, exist_ok=False)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.samples = args.samples
    scene.cycles.use_denoising = True
    scene.render.resolution_x = scene.render.resolution_y = args.size
    scene.render.resolution_percentage = 100
    scene.view_settings.view_transform = 'Standard'
    scene.view_settings.look = 'None'
    scene.view_settings.exposure = args.exposure
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGB'
    scene.world = bpy.data.worlds.new('Neutral studio background')
    scene.world.use_nodes = True
    scene.world.node_tree.nodes['Background'].inputs[0].default_value = (0.16, 0.16, 0.16, 1)
    scene.world.node_tree.nodes['Background'].inputs[1].default_value = 0.36
    center, height = build_head(args, scene)
    if args.hair_surface:
        attach_surface(scene, args.hair_surface, [args.hair_diffuse], hair=True)
    if args.body_surface:
        attach_surface(scene, args.body_surface, args.body_diffuse, normals=args.body_normal)
        center.z -= 1.1 * height

    camera = bpy.data.objects.new('Portrait camera', bpy.data.cameras.new('Portrait camera'))
    scene.collection.objects.link(camera)
    scene.camera = camera
    camera.data.type = 'ORTHO'
    camera.data.ortho_scale = (4.15 if args.body_surface else 1.9) * height * args.framing_scale
    add_light(scene, 'Soft fill', center + Vector((3.5, 0, 0.8)), center, 155, 4)
    key = add_light(scene, 'Moveable key', center, center, 400, 3)

    aov = bpy.context.view_layer.aovs.add()
    aov.name = 'FaceUV'
    scene.use_nodes = True
    tree = scene.node_tree
    layers = tree.nodes.get('Render Layers')
    mapping = tree.nodes.new('CompositorNodeOutputFile')
    mapping.label = 'UV and face coverage'
    mapping.format.file_format = 'OPEN_EXR'
    mapping.format.color_mode = 'RGB'
    mapping.format.color_depth = '32'
    tree.links.new(layers.outputs['FaceUV'], mapping.inputs[0])

    samples = [('front-left', 0, -1), ('front-right', 0, 1), ('three-quarter-left', -30, 1), ('three-quarter-right', 30, -1)]
    views = [('holdout', 18, 0)] if args.holdout else samples[:args.views]
    for name, angle, side in views:
        radians = math.radians(angle)
        camera.location = center + Vector((8 * math.cos(radians), 8 * math.sin(radians), 0.12))
        point_at(camera, center)
        key.location = center + Vector((3.1, side * 2.7, 2.1 if side else 4.2))
        point_at(key, center)
        folder = args.output / name
        folder.mkdir()
        mapping.base_path = str(folder.resolve())
        mapping.file_slots[0].path = 'mapping_'
        scene.render.filepath = str((folder / 'native.png').resolve())
        bpy.ops.render.render(write_still=True)
        exr = next(folder.glob('mapping_*.exr'))
        image = bpy.data.images.load(str(exr.resolve()))
        pixels = array('f', [0]) * (args.size * args.size * image.channels)
        image.pixels.foreach_get(pixels)
        uv = np.asarray(pixels).reshape(args.size, args.size, image.channels)[::-1, :, :3]
        np.savez_compressed(folder / 'uv.npz', uv=uv)
        bpy.data.images.remove(image)
        exr.unlink()

    bpy.ops.wm.save_as_mainfile(filepath=str((args.output / 'portrait.blend').resolve()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('surface', type=Path)
    parser.add_argument('face', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scalp', type=Path)
    parser.add_argument('--eyes', type=Path)
    parser.add_argument('--face-normal', type=Path, help='OpenGL tangent-space normal map for the face')
    parser.add_argument('--hair-surface', type=Path)
    parser.add_argument('--hair-diffuse', type=Path)
    parser.add_argument('--body-surface', type=Path)
    parser.add_argument('--body-diffuse', type=Path, action='append', help='repeat in material slot order')
    parser.add_argument('--body-normal', type=Path, action='append', help='OpenGL tangent-space maps in material slot order')
    parser.add_argument('--face-slot', type=int, help='explicit material slot for the face skin')
    parser.add_argument('--size', type=int, default=768)
    parser.add_argument('--samples', type=int, default=24)
    parser.add_argument('--exposure', type=float, default=0, help='locked exposure in stops for the entire stage')
    parser.add_argument('--framing-scale', type=float, default=1, help='multiply the orthographic frame size')
    parser.add_argument('--views', type=int, choices=range(1, 5), default=4)
    parser.add_argument('--holdout', action='store_true', help='render a separate view with the key light above the face')
    args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:])
    if bool(args.hair_surface) != bool(args.hair_diffuse) or bool(args.body_surface) != bool(args.body_diffuse):
        parser.error('supply both the surface and its diffuse texture')
    if not 0.5 <= args.framing_scale <= 2 or not -5 <= args.exposure <= 5:
        parser.error('framing scale or exposure is outside the portrait range')
    render(args)


if __name__ == '__main__':
    main()
