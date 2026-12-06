# SPDX-License-Identifier: MIT
"""Carry the ME3 face grade onto Liara's native romance body skin."""
import argparse
import json
from pathlib import Path

import cv2
import numpy as np
from PIL import Image
from scipy.spatial import cKDTree

from bake import digest, linear, srgb

def rgba(path):
    with Image.open(path) as image:
        return np.asarray(image.convert("RGBA"))


def samples(atlas, coords):
    xy=np.rint(coords*np.array(atlas.shape[:2][::-1])-.5).astype(int)
    xy=np.clip(xy, [0,0], np.array(atlas.shape[:2][::-1])-1)
    return linear(atlas[xy[:,1],xy[:,0],:3])

def collar_weight(shape, uv, triangles, weight):
    """Interpolate a world-space falloff across the body UV triangles."""
    height,width=shape
    field=np.zeros(shape,dtype=np.float32)
    pixels=uv*np.array([width,height])-.5
    for triangle in triangles:
        vertex_values=weight[triangle]
        if not vertex_values.any():
            continue
        a,b,c=pixels[triangle]
        matrix=np.column_stack((b-a,c-a))
        if abs(np.linalg.det(matrix))<1e-7:
            continue
        x0,y0=np.maximum(0,np.floor(np.min([a,b,c],axis=0)).astype(int))
        x1,y1=np.minimum([width,height],np.ceil(np.max([a,b,c],axis=0)).astype(int)+1)
        yy,xx=np.mgrid[y0:y1,x0:x1]
        xy=np.stack((xx,yy),axis=-1)
        s,t=((xy-a)@np.linalg.inv(matrix).T).transpose(2,0,1)
        mixture=(1-s-t)*vertex_values[0]+s*vertex_values[1]+t*vertex_values[2]
        inside=(s>=-1e-6)&(t>=-1e-6)&((s+t)<=1+1e-6)
        portion=field[y0:y1,x0:x1]
        np.maximum(portion,np.where(inside,mixture,0),out=portion)
    return cv2.dilate(field,np.ones((7,7),np.uint8))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ('outfit_surface', 'native_head', 'face_stock', 'donor', 'body_stock', 'spec', 'normal', 'output'):
        parser.add_argument(field, type=Path)
    parser.add_argument('--head-slot', type=int, default=0)
    parser.add_argument('--native-head-slot', type=int, default=0)
    parser.add_argument('--body-slot', type=int, default=2)
    parser.add_argument('--min-neck-height', type=float, default=149, help='Minimum Z in the exported mesh coordinates')
    parser.add_argument('--max-neck-gap', type=float, default=0.10)
    args = parser.parse_args()
    mesh = json.loads(args.outfit_surface.read_text())
    face_stock, donor, body_stock = args.face_stock, args.donor, args.body_stock

    def ids(slot):
        return np.asarray([triangle for section in mesh['sections'] if section['slot'] == slot
                           for triangle in section['triangles']], dtype=np.intp)

    verts=mesh["vertices"]
    xyz=np.array([v["position"] for v in verts])
    uv=np.array([v["uv"] for v in verts])
    face_ids=np.unique(ids(args.head_slot))
    body_ids=np.unique(ids(args.body_slot))
    distance, nearest=cKDTree(xyz[face_ids]).query(xyz[body_ids])
    near=(distance < args.max_neck_gap)&(xyz[body_ids,2] > args.min_neck_height)
    matched_uv,pick=np.unique(uv[body_ids[near]],axis=0,return_index=True)
    head_uv=uv[face_ids[nearest[near]][pick]]
    old,new=(samples(rgba(p),head_uv) for p in (face_stock,donor))
    body=rgba(body_stock)
    baseline=samples(body,matched_uv)
    valid=(np.minimum(np.minimum(old,new),baseline).min(axis=1)>.018)
    if len(matched_uv) < 3 or not valid.all():
        raise ValueError('Too few reliable neck seam pairs. Check the slots, transforms and neck limits.')
    face_change=np.median(np.log(new[valid]/old[valid]),axis=0)
    # Keep the actor's stock shading relationship as the starting point. The
    # head and body have different shaders, so raw atlas RGB equality is misleading.
    shade=np.exp(face_change)
    mask=np.zeros(body.shape[:2],np.uint8)
    for triangle in np.rint((uv[ids(args.body_slot)]*np.array(body.shape[:2][::-1])-.5)*16).astype(np.int32):
        cv2.fillConvexPoly(mask,triangle,1,shift=4)
    # Extend the diffuse grade through texture padding.
    mask=cv2.dilate(mask,np.ones((9,9),np.uint8))
    rgb=linear(body[:,:,:3])
    result=body.copy()
    # The first capture showed a dark purple neck rim where the native body
    # normal and specular maps met the head. Use the geometry-paired seam ratio
    # locally and taper the surface response out through the adjacent collar.
    neck_points=xyz[body_ids[near]]
    native_surface=json.loads(args.native_head.read_text())
    native_indices=np.unique([triangle for section in native_surface["sections"] if section["slot"] == args.native_head_slot
                              for triangle in section["triangles"]])
    native_xyz=np.array([native_surface["vertices"][i]["position"] for i in native_indices])
    native_normals=np.array([native_surface["vertices"][i]["normal"] for i in native_indices])
    body_normals=np.array([verts[i]["normal"] for i in body_ids[near]])
    gap,nearest_native=cKDTree(native_xyz).query(neck_points)
    normal_pair=native_normals[nearest_native]
    cosine=np.sum(body_normals*normal_pair,axis=1)/(np.linalg.norm(body_normals,axis=1)*np.linalg.norm(normal_pair,axis=1))
    max_normal_mismatch=float(np.degrees(np.arccos(np.clip(cosine,-1,1))).max())
    dist_to_collar=cKDTree(neck_points).query(xyz)[0]
    falloff=np.clip((8-dist_to_collar)/7.5,0,1)
    falloff=falloff*falloff*(3-2*falloff)
    blend=collar_weight(body.shape[:2],uv,ids(args.body_slot),falloff)
    rim_gain=np.exp(np.median(np.log(old[valid]/baseline[valid]),axis=0))
    rim_gain=np.clip(rim_gain,.70,1.15)
    result[mask>0,:3]=srgb(rgb[mask>0]*shade*rim_gain**blend[mask>0,None])
    assert np.array_equal(result[:,:,3],body[:,:,3])
    args.output.mkdir(parents=True, exist_ok=False)
    output=args.output/"diffuse.png"
    Image.fromarray(result).save(output)
    for name in ("spec","normal"):
        original=rgba(getattr(args, name))
        adjusted=original.copy()
        weight=collar_weight(original.shape[:2],uv,ids(args.body_slot),falloff)
        selected=weight>0
        if name=="spec":
            adjusted[selected,:3]=srgb(linear(original[selected,:3])*(1-.50*weight[selected,None]))
        else:
            colors=original[selected,:3].astype(np.float32)/127.5-1
            # LE3's checked DXT1 body normal stores tangent-space X and Y in RGB.
            colors[:,:2]*=1-.30*weight[selected,None]
            colors[:,2]=np.sqrt(np.clip(1-np.sum(colors[:,:2]**2,axis=1),0,1))
            adjusted[selected,:3]=np.rint((colors+1)*127.5).astype(np.uint8)
        assert np.array_equal(adjusted[:,:,3],original[:,:,3])
        Image.fromarray(adjusted).save(args.output/f"{name}.png")
    (args.output/"receipt.json").write_text(json.dumps(dict(
        head=digest(donor),original_body=digest(body_stock),graded_body=digest(output),neck_pairs=int(valid.sum()),
        body_surface=digest(args.outfit_surface), native_head_surface=digest(args.native_head),
        spec_input=digest(args.spec), normal_input=digest(args.normal),
        head_stock_neck_rgb=np.median(old[valid],axis=0).tolist(),
        body_stock_neck_rgb=np.median(baseline[valid],axis=0).tolist(),
        linear_rgb_gain=shade.tolist(),collar_extra_linear_gain=rim_gain.tolist(),alpha_preserved=True,
        standalone_head_max_gap=float(gap.max()),standalone_head_max_normal_mismatch_degrees=max_normal_mismatch),indent=2) + "\n")


if __name__ == '__main__':
    main()
