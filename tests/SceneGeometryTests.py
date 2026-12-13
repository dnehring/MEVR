# SPDX-License-Identifier: MIT
"""Synthetic spatial checks. Run separately from the dependency-free predictor suite."""
import base64
import gzip
from itertools import product
import json
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import scene_events as events
import scene_props as props
from scene_geometry import Hull, Region, region_spec


def fixture(game, height=400, touch=True):
    # A vertical panel and a low floor. Each triangle alone covers half the panel.
    points = [[100,-200,-100],[100,200,-100],[100,200,height],
              [100,-200,-100],[100,200,height],[100,-200,height],
              [-400,-400,-90],[600,-400,-90],[0,600,-90]]
    blob = base64.b64encode(np.asarray(points,dtype='<f4').tobytes()).decode()
    return [dict(kind='region',game=game,min=[-800]*3,max=[800]*3,packages=['synthetic.pcc']),
            dict(kind='mesh',name='panel',xyz=blob),
            dict(kind='trigger',name='brush',touch=touch,parts=[list(product([100,130],[-50,50],[-50,50]))]),
            dict(kind='end',meshes=1,triangles=3,triggers=1)]


def region(game='LE2', records=None):
    with tempfile.TemporaryDirectory() as root:
        path = Path(root)/'region.gz'
        with gzip.open(path,'wt',encoding='utf8') as out:
            for row in records or fixture(game):
                out.write(json.dumps(row)+'\n')
        return Region(path,game)


class SpatialTests(unittest.TestCase):
    def test_prop_probes_count_once_and_separate_a_near_miss(self):
        records = fixture('LE2')
        records[1].update(asset='Panel',component=3,file='room')
        r = region(records=records)
        actor = dict(worldHead=[0,0,0],faceForward=[2,0,0])
        key = ('room',3,'Panel')
        self.assertEqual(props.contacts(r,actor,150,5),(key,{key}))
        self.assertEqual(props.contacts(r,actor,90,5),(None,set()))
        actor['worldHead'] = [0,205,0]
        self.assertEqual(props.contacts(r,actor,150,5),(None,{key}))

    def test_pose_exit_is_separate_from_sustained_action(self):
        rows = [dict(kind='conversation',name='test',entries=[dict(exportId=i) for i in (1,2)])]
        for i in (1,2):
            keys = [] if i==1 else [dict(t=0.1,trans='Exit')]
            rows.append(dict(kind='line',conversation='test',node=i,
                             gestures=[dict(actor='Owner',startPose='Work',keys=keys)]))
        with tempfile.TemporaryDirectory() as root:
            path = Path(root)/'test.jsonl'
            path.write_text('\n'.join(json.dumps(dict(r,game='LE3')) for r in rows))
            tracks = props.gestures(path,'LE3','test','guest',True)
            self.assertFalse(tracks[0][0]['changes'])
            self.assertEqual(tracks[1][0]['changes'][0]['trans'],'Exit')
            self.assertEqual(props.gestures(path,'LE3','test','guest',False)[0],[])

    def test_trilogy(self):
        for game in ('LE1','LE2','LE3'):
            r = region(game)
            self.assertEqual(r.trace([0,0,0],[200,0,0])['cm'],100)
            self.assertEqual(r.trace([300,0,0],[0,0,0])['cm'],200)
            self.assertIsNone(r.trace([0,0,0],[100,0,0]))
            self.assertIsNone(r.trace([0,0,0],[0,0,0]))
            self.assertIsNone(r.trace([0,250,0],[200,250,0]))
            self.assertTrue(all(r.sight([0,0,0],[200,0,0])))
            self.assertEqual(r.trace([0,0,60],[0,0,-150])['cm'],150)

    def test_over_low_panel(self):
        r = region(records=fixture('LE2',height=90))
        direct,raised,high = r.sight([0,0,0],[200,0,0])
        self.assertIsNotNone(direct)
        self.assertIsNone(raised)
        self.assertIsNone(high)

    def test_sweep(self):
        r = region()
        self.assertAlmostEqual(r.sweep([0,0,0],[200,0,0])['cm'],66)
        self.assertAlmostEqual(r.sweep([200,0,0],[0,0,0])['cm'],66)
        self.assertIsNone(r.sweep([0,235,0],[200,235,0]))
        self.assertEqual(r.sweep([90,0,0],[200,0,0])['cm'],0)
        self.assertIsNotNone(r.sweep([0,232,0],[200,232,0]))
        self.assertIsNone(r.trace([0,232,0],[200,232,0],50))

    def test_guard(self):
        r = region()
        self.assertEqual(r.crossings([0,0,0],[200,0,0])[0]['step'],2)
        self.assertTrue(r.crossings([120,0,0],[0,0,0])[0]['leaving'])
        self.assertFalse(r.crossings([120,0,0],[130,0,0]))
        self.assertFalse(r.crossings([0,85,0],[200,85,0]))
        diamond = Hull([[x,y,z] for x,y in [(0,10),(10,0),(0,-10),(-10,0)] for z in [-5,5]])
        self.assertEqual(diamond.contains(np.array([[9,9,0],[3,3,0]]),[1,1,1]).tolist(),[False,True])

    def test_native(self):
        exe = Path('build-trilogy/Release/mevr-scene-predict.exe')
        cast = {'player':dict(at=[0,0,0],squad=False),'helper':dict(at=[0,0,0],squad=True)}
        marks = [dict(ms=1000,actor='player',at=[200,0,0]),dict(ms=2000,actor='helper',at=[400,0,0])]
        rows = events.scenario(exe,cast,marks,None,region(),{})
        self.assertEqual(rows[0]['decision'],'cut')
        self.assertTrue(rows[0]['facts']['guarded'])
        self.assertEqual(rows[1]['decision'],'a real move')
        # Lower the panel below the ray. The brush alone should now control the decision.
        for touch,decision in [(False,'walk in'),(True,'cut')]:
            r = region(records=fixture('LE2',height=20,touch=touch))
            self.assertEqual(events.scenario(exe,cast,marks[:1],None,r,{})[0]['decision'],decision)

    def test_fail_closed(self):
        with self.assertRaises(ValueError):
            region('LE1',fixture('LE3'))
        with self.assertRaises(ValueError):
            region(records=fixture('LE2')[:-1])
        with self.assertRaises(ValueError):
            region().crossings([0,0,0],[799,0,0])
        with self.assertRaises(ValueError):
            region().trace([0,0,0],[float('nan'),0,0])

    def test_region_inputs(self):
        cinema = dict(observation=dict(mode='cinema',frames=[dict(people=[
            dict(at=[50,0,10],hidden=False),dict(at=[5000,0,0],hidden=True)])]))
        foot = dict(player=[0,0,0],squad=[dict(at=[-50,0,-10])])
        spec = region_spec(cinema,foot,['fixture.pcc'],100)
        self.assertEqual(spec['min'],[-150,-100,-110])
        self.assertEqual(spec['max'],[150,100,110])


if __name__=='__main__':
    unittest.main()
