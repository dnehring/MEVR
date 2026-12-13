# SPDX-License-Identifier: MIT
"""Offline queries against a private static collision subset. No runtime observations."""
import base64
import gzip
from itertools import combinations
import json
import math

import numpy as np


class Hull:
    """Separating axes for a convex brush against an axis-aligned pawn extent."""
    def __init__(self, vertices):
        v = np.asarray(vertices,dtype=float)
        if (v.ndim!=2 or v.shape[1]!=3 or not 4<=len(v)<=64 or not np.isfinite(v).all() or
                np.linalg.matrix_rank(v-v[0])<3):
            raise ValueError('Invalid trigger hull')
        # Supersets of face normals and edge cross products are also valid separating axes.
        axes = list(np.eye(3))
        for a,b in combinations(v,2):
            axes.extend(np.cross(np.eye(3),b-a))
        for a,b,c in combinations(v,3):
            axes.append(np.cross(b-a,c-a))
        axes = np.array(axes)
        lengths = np.linalg.norm(axes,axis=1)
        keep = lengths>1e-8
        self.axes = axes[keep]/lengths[keep,None]
        projected = v @ self.axes.T
        self.lo,self.hi = projected.min(axis=0),projected.max(axis=0)

    def contains(self, samples, extent):
        radius = np.abs(self.axes) @ extent
        points = samples @ self.axes.T
        return ((points>=self.lo-radius)&(points<=self.hi+radius)).all(axis=1)


class Region:
    def __init__(self, path, game):
        with gzip.open(path,'rt',encoding='utf8') as stream:
            rows = [json.loads(line) for line in stream]
        head,*items,end = rows
        if head['kind']!='region' or head['game']!=game or end['kind']!='end':
            raise ValueError('Wrong game or incomplete geometry')
        self.lo,self.hi = np.array(head['min']),np.array(head['max'])
        self.info = dict(region=head,counts=end)
        self.meshes,self.triggers = [],[]
        for item in items:
            if item['kind']=='mesh':
                raw = base64.b64decode(item.pop('xyz'),validate=True)
                triangles = np.frombuffer(raw,dtype='<f4').reshape(-1,3,3).astype(float)
                if not np.isfinite(triangles).all():
                    raise ValueError('Nonfinite triangle')
                self.meshes.append((item,triangles.min(axis=(0,1)),triangles.max(axis=(0,1)),triangles))
            elif item['kind']=='trigger':
                parts = [Hull(part) for part in item.pop('parts')]
                self.triggers.append((item,parts))
            else:
                raise ValueError('Unexpected geometry record')
        if (len(self.meshes)!=end['meshes'] or len(self.triggers)!=end['triggers'] or
                sum(len(m[-1]) for m in self.meshes)!=end['triangles']):
            raise ValueError('Incomplete geometry counts')
        if not self.meshes:
            raise ValueError('No collision meshes in region')

    def check(self, points, pad=0):
        if not np.isfinite(points).all() or (points<self.lo+pad).any() or (points>self.hi-pad).any():
            raise ValueError('Outside geometry region')

    def sight(self, start, end):
        """Sequel InSight probes. Only all three obstructions deny sight."""
        return [self.trace([*start[:2],start[2]+a],[*end[:2],end[2]+b])
                for a,b in ((64,64),(64,144),(124,144))]

    def trace(self, start, end, height=0):
        """Nearest two-sided collision triangle on the open segment (Moller-Trumbore)."""
        points = np.array([start,end],dtype=float)+[0,0,height]
        self.check(points)
        origin,finish = points
        delta = finish-origin
        low,high = points.min(axis=0),points.max(axis=0)
        best,hit = 1.,None
        for source,lo,hi,tri in self.meshes:
            if np.any(hi<low) or np.any(lo>high):
                continue
            a,b,c = tri.transpose(1,0,2)
            e,f = b-a,c-a
            p = np.cross(delta,f)
            dot = lambda x,y: np.einsum('ij,ij->i',x,y)
            det = dot(e,p)
            inv = np.divide(1.,det,out=np.zeros_like(det),where=np.abs(det)>1e-9)
            s = origin-a
            u = inv*dot(s,p)
            q = np.cross(s,e)
            v = inv*(q@delta)
            t = inv*dot(q,f)
            valid = (u>=0)&(v>=0)&(u+v<=1)&(t>1e-7)&(t<best)
            if valid.any():
                best = float(t[valid].min())
                hit = dict(source,cm=round(best*math.dist(start,end),2),point=(origin+best*delta).tolist())
        return hit

    def sweep(self, start, end, extent=(34,34,0), height=50):
        """First contact of a translating axis-aligned box with a triangle.

        The default is the pawn's square cross section at chest level on a level path.
        Intersect time intervals on the box axes, face normal and nine edge cross axes.
        """
        points = np.array([start,end],dtype=float)+[0,0,height]
        self.check(points,np.array(extent))
        low,high = points.min(axis=0)-extent,points.max(axis=0)+extent
        origin,delta = points[0],points[1]-points[0]
        best,hit = 1.,None
        for source,lo,hi,tri in self.meshes:
            if np.any(hi<low) or np.any(lo>high):
                continue
            subset = tri[((tri.max(axis=1)>=low)&(tri.min(axis=1)<=high)).all(axis=1)]
            if not len(subset):
                continue
            edges = np.roll(subset,-1,axis=1)-subset
            normal = np.cross(edges[:,0],edges[:,1])
            axes = [np.broadcast_to(v,normal.shape) for v in np.eye(3)]+[normal]
            axes.extend(np.cross(edge,v) for edge in edges.transpose(1,0,2) for v in np.eye(3))
            enter,leave = np.zeros(len(subset)),np.ones(len(subset))
            valid = np.linalg.norm(normal,axis=1)>1e-8
            for axis in axes:
                speed = axis@delta
                projection = np.einsum('ijk,ik->ij',subset-origin,axis)
                radius = np.abs(axis)@extent
                a,b = projection.min(axis=1)-radius,projection.max(axis=1)+radius
                moving = np.abs(speed)>1e-9
                valid &= moving|((a<=0)&(b>=0))
                divisor = np.where(moving,speed,1.)
                left,right = a/divisor,b/divisor
                enter = np.maximum(enter,np.where(moving,np.minimum(left,right),0.))
                leave = np.minimum(leave,np.where(moving,np.maximum(left,right),1.))
            valid &= (enter<=leave)&(enter<best)
            if valid.any():
                best = float(enter[valid].min())
                hit = dict(source,cm=best*math.dist(start,end),fraction=best)
        return hit

    def crossings(self, start, end, extent=(34,34,90)):
        """Mirror GuardedEdgeOnWay's sample spacing. Touch eligibility is authored only."""
        n = max(1,math.ceil(math.dist(start,end)/50))
        samples = np.linspace(start,end,n+1)
        self.check(samples,np.array(extent))
        result = []
        for source,parts in self.triggers:
            inside = np.logical_or.reduce([part.contains(samples,extent) for part in parts])
            steps = np.flatnonzero(inside[1:]!=inside[0])
            if steps.size:
                result.append(dict(source,step=int(steps[0])+1,steps=n,leaving=bool(inside[0])))
        return result


def region_spec(cinema, foot, packages, margin):
    """Bound extraction by original staging and the approach, never by observed world outcomes."""
    if cinema['observation']['mode']!='cinema' or not packages or not math.isfinite(margin) or margin<0:
        raise ValueError('Need cinema, package names and a nonnegative margin')
    positions = [foot['player'],*(s['at'] for s in foot['squad'])]
    positions.extend(person['at'] for f in cinema['observation']['frames'] for person in f['people']
                     if not person['hidden'])
    xyz = np.array(positions,dtype=float)
    return dict(packages=sorted(packages),min=(xyz.min(axis=0)-margin).tolist(),
                max=(xyz.max(axis=0)+margin).tolist())


if __name__=='__main__':
    import argparse
    from pathlib import Path
    parser = argparse.ArgumentParser(description='Prepare a local collision scan region from a matched pair.')
    for key in ('cinema','world','out','cooked'):
        parser.add_argument('--'+key,required=True,type=Path)
    parser.add_argument('--packages',nargs='+',required=True,help='package filename patterns, excluding localized files')
    parser.add_argument('--margin-cm',type=float,required=True)
    args = parser.parse_args()
    cinema,world = (json.loads(path.read_bytes()) for path in (args.cinema,args.world))
    if (cinema['game'],cinema['scenes'],'world')!=(world['game'],world['scenes'],world['observation']['mode']):
        parser.error('Need same-game, same-scene world observation')
    from fnmatch import fnmatchcase
    names = {p.name for p in args.cooked.glob('*.pcc') if '_loc_' not in p.name.lower() and
             any(fnmatchcase(p.name.lower(),pattern.lower()) for pattern in args.packages)}
    output = region_spec(cinema,world['observation']['foot'],names,args.margin_cm)
    with args.out.open('x',encoding='utf8') as f:
        json.dump(output,f,allow_nan=False,indent=2)
