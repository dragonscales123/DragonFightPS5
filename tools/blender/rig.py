import os
import bpy, bmesh, os, math, numpy as np
from mathutils import Vector, kdtree
D = os.path.dirname(bpy.data.filepath)  # the DragonFight-PS5 folder: the .blend file's own
W = os.path.join(D, 'work')
S = .55   # game scale: model is ~1.9 tall -> ~1.05

BONES = {
 'pip': [
  ('hips', None, (0, .05, -.55), (0, .05, -.36)), ('spine', 'hips', (0, .05, -.36), (0, .05, -.13)),
  ('chest', 'spine', (0, .05, -.13), (0, .04, .06)), ('neck', 'chest', (0, .04, .06), (0, .02, .17)),
  ('head', 'neck', (0, .02, .17), (0, 0, .78)),
  ('armR', 'chest', (.27, .0, -.03), (.42, -.03, -.18)), ('foreR', 'armR', (.42, -.03, -.18), (.5, -.07, -.33)), ('handR', 'foreR', (.5, -.07, -.33), (.54, -.09, -.43)),
  ('armL', 'chest', (-.27, .0, -.03), (-.42, -.03, -.18)), ('foreL', 'armL', (-.42, -.03, -.18), (-.5, -.07, -.33)), ('handL', 'foreL', (-.5, -.07, -.33), (-.54, -.09, -.43)),
  ('legR', 'hips', (.16, .03, -.56), (.17, .0, -.76)), ('footR', 'legR', (.17, .0, -.76), (.17, -.12, -.92)),
  ('legL', 'hips', (-.16, .03, -.56), (-.17, .0, -.76)), ('footL', 'legL', (-.17, .0, -.76), (-.17, -.12, -.92)),
  ('wingR', 'chest', (.12, .17, .1), (.45, .17, .25)), ('wingR2', 'wingR', (.45, .17, .25), (.84, .14, .2)),
  ('wingL', 'chest', (-.12, .17, .1), (-.45, .17, .25)), ('wingL2', 'wingL', (-.45, .17, .25), (-.84, .14, .2)),
  ('tail1', 'hips', (0, .2, -.56), (0, .36, -.68)), ('tail2', 'tail1', (0, .36, -.68), (0, .5, -.62)), ('tail3', 'tail2', (0, .5, -.62), (0, .6, -.42)),
 ],
}
BONES['thornback'] = [b for b in BONES['pip'] if not b[0].startswith('tail')] + [
  ('tail1', 'hips', (0, .22, -.6), (0, .36, -.62)), ('tail2', 'tail1', (0, .36, -.62), (0, .45, -.36)), ('tail3', 'tail2', (0, .45, -.36), (0, .46, .02))]

def apply_all(ob):
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(ob.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
    old = ob.data; ob.modifiers.clear(); ob.data = me
    if old.users == 0: bpy.data.meshes.remove(old)

def rig(key, src_obj, faces=45000):
    sc = bpy.context.scene; vl = bpy.context.view_layer
    for n in (key, key + '_rig', key + '_proxy'):
        o = bpy.data.objects.get(n)
        if o: bpy.data.objects.remove(o)
    g = src_obj.copy(); g.data = src_obj.data.copy(); g.name = key; sc.collection.objects.link(g)
    g.matrix_world = src_obj.matrix_world.copy(); g.location = (0, 0, 0)
    tris = sum(len(p.vertices) - 2 for p in g.data.polygons)
    m = g.modifiers.new('dec', 'DECIMATE'); m.ratio = faces / tris; m.use_collapse_triangulate = True
    apply_all(g)
    me = g.data
    co = np.zeros(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', co); co = co.reshape(-1, 3)
    zmin = co[:, 2].min()
    # bones are authored in source units (feet at ~-.95); move model so its feet sit on z=0 after scaling
    off = np.array([0, 0, -zmin], np.float32)
    co = (co + off) * S; me.vertices.foreach_set('co', co.ravel()); me.update()
    for p in me.polygons: p.use_smooth = True
    # proxy for weights: sealed voxel remesh
    pr = g.copy(); pr.data = g.data.copy(); pr.name = key + '_proxy'; sc.collection.objects.link(pr)
    r = pr.modifiers.new('rm', 'REMESH'); r.mode = 'VOXEL'; r.voxel_size = .006
    d2 = pr.modifiers.new('d', 'DECIMATE'); d2.ratio = .35
    apply_all(pr)
    # armature
    arm = bpy.data.armatures.new(key + '_rig'); ao = bpy.data.objects.new(key + '_rig', arm); sc.collection.objects.link(ao)
    for o in vl.objects: o.select_set(False)
    ao.select_set(True); vl.objects.active = ao
    bpy.ops.object.mode_set(mode='EDIT')
    eb = {}
    for name, par, h, t in BONES[key]:
        b = arm.edit_bones.new(name)
        b.head = (Vector(h) + Vector(off)) * S; b.tail = (Vector(t) + Vector(off)) * S
        b.roll = 0
        if par: b.parent = eb[par]; b.use_connect = (Vector(arm.edit_bones[par].tail) - b.head).length < 1e-4
        eb[name] = b
    bpy.ops.object.mode_set(mode='OBJECT')
    # auto weights on proxy
    for o in vl.objects: o.select_set(False)
    pr.select_set(True); ao.select_set(True); vl.objects.active = ao
    bpy.ops.object.parent_set(type='ARMATURE_AUTO')
    # transfer weights proxy -> game mesh (nearest proxy vertices, inverse-distance blend)
    pco = [v.co.copy() for v in pr.data.vertices]
    kd = kdtree.KDTree(len(pco))
    for i, c in enumerate(pco): kd.insert(c, i)
    kd.balance()
    names = [vg.name for vg in pr.vertex_groups]
    pw = np.zeros((len(pco), len(names)), np.float32)
    for v in pr.data.vertices:
        for ge in v.groups: pw[v.index, ge.group] = ge.weight
    empty = int((pw.sum(1) == 0).sum())
    gw = np.zeros((len(me.vertices), len(names)), np.float32)
    for v in me.vertices:
        acc = np.zeros(len(names), np.float32); ws = 0
        for (c, i, dist) in kd.find_n(v.co, 6):
            w_ = 1 / (dist + 1e-4); acc += pw[i] * w_; ws += w_
        gw[v.index] = acc / ws
    gw /= np.maximum(gw.sum(1, keepdims=True), 1e-6)
    for n in names: g.vertex_groups.new(name=n)
    for j, n in enumerate(names):
        vg = g.vertex_groups[n]; idx = np.nonzero(gw[:, j] > .01)[0]
        for i in idx: vg.add([int(i)], float(gw[i, j]), 'REPLACE')
    g.parent = ao; mm = g.modifiers.new('Armature', 'ARMATURE'); mm.object = ao
    pr.hide_set(True); pr.hide_render = True; src_obj.hide_set(True); src_obj.hide_render = True
    return dict(verts=len(me.vertices), tris=sum(len(p.vertices) - 2 for p in me.polygons), proxy_unweighted=empty, groups=len(names))
