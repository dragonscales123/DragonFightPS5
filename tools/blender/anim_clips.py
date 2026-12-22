# DragonFight: hand-keyed animation clips for pip_rig and thornback_rig.
# Run inside Blender (Text Editor > Run, or exec). It (re)creates one action per
# clip per rig ("pip_fly", "thornback_idle", ...), keyed on real frames at 30 fps,
# then exports every clip to work/anim/<rig>.dfanim for the PS5 game.
#
# To tweak a clip by hand: open its action on the rig, edit keys in the Graph
# Editor, then run only export_all() at the bottom (set REBUILD = False).
#
# Angles are written the way the game thinks about them: a rotation of a bone
# about a model-space axis (glTF axes: +X right side of the dragon, +Y up,
# +Z forward), in radians, on top of the rest pose.
#   AZ +  : right wing / right arm up (left side uses minus)
#   AX +  : leg swings back, head and chest nod forward
#   AY +  : tail and head turn
# "hips_y" / "hips_z" move the whole body (units of the model, ~1 = dragon height).
import bpy, os, struct, math
from mathutils import Quaternion, Vector

REBUILD = globals().get('REBUILD_OVERRIDE', True)
FPS = 30
OUT = os.path.join(os.path.dirname(bpy.data.filepath), "work", "anim")
RIGS = ("pip_rig", "thornback_rig")
BONES = ["hips", "spine", "chest", "neck", "head", "armR", "foreR", "handR", "armL", "foreL", "handL",
         "wingR", "wingR2", "wingL", "wingL2", "legR", "footR", "legL", "footL", "tail1", "tail2", "tail3"]
AX, AY, AZ = (1, 0, 0), (0, 1, 0), (0, 0, 1)

def mirror(keys, s=-1):
    return [(t, s * a) for t, a in keys]

def wings(r, r2):
    """Same beat on both wings: right as given, left mirrored."""
    return {"wingR": [(AZ, r)], "wingR2": [(AZ, r2)], "wingL": [(AZ, mirror(r))], "wingL2": [(AZ, mirror(r2))]}

def clip(dur, loop, **bones):
    return {"dur": dur, "loop": loop, "bones": bones}

def merge(*ds):
    out = {}
    for d in ds:
        for k, v in d.items():
            out.setdefault(k, []).extend(v)
    return out

# Right hand holds the balloon strings: arm out to the side and a little forward
# (straight up would hide it inside the big head).
HOLD_STRINGS = {"armR": [(AX, [(0, .45)]), (AZ, [(0, 1.4)])], "foreR": [(AZ, [(0, .45)])]}

CLIPS = {
    # Standing on a ledge: slow breath, a look around, a wing stretch halfway.
    "idle": clip(2.0, True, **merge(HOLD_STRINGS, wings(
        [(0, .05), (.9, .05), (1.05, .3), (1.25, .03), (2, .05)],
        [(0, .02), (1.0, .02), (1.2, .22), (1.45, -.02), (2, .02)]), {
        "hips_y": [(None, [(0, 0), (1, -.012), (2, 0)])],
        "chest": [(AX, [(0, 0), (1, .05), (2, 0)])],
        "neck": [(AX, [(0, 0), (1.1, -.04), (2, 0)])],
        "head": [(AZ, [(0, 0), (.6, .09), (1.4, -.07), (2, 0)]), (AX, [(0, 0), (1.2, .05), (2, 0)])],
        "armL": [(AZ, [(0, -.3), (1, -.22), (2, -.3)])],
        "foreL": [(AX, [(0, -.3), (1, -.42), (2, -.3)])],
        "tail1": [(AY, [(0, .25), (1, -.25), (2, .25)])],
        "tail2": [(AY, [(0, .1), (.3, .3), (1.3, -.3), (2, .1)])],
        "tail3": [(AX, [(0, 0), (.6, .2), (1.6, -.15), (2, 0)])]})),
    # Walking along a ledge, one stride per 0.4 s (the game scales it with speed).
    "walk": clip(.4, True, **merge(HOLD_STRINGS, wings(
        [(0, .08), (.1, .15), (.2, .08), (.3, .15), (.4, .08)],
        [(0, 0), (.15, .08), (.35, .08), (.4, 0)]), {
        "hips_y": [(None, [(0, 0), (.1, .022), (.2, 0), (.3, .022), (.4, 0)])],
        "legL": [(AX, [(0, .55), (.2, -.55), (.4, .55)])],
        "legR": [(AX, [(0, -.55), (.2, .55), (.4, -.55)])],
        "footL": [(AX, [(0, .2), (.1, -.5), (.2, 0), (.4, .2)])],
        "footR": [(AX, [(0, 0), (.2, .2), (.3, -.5), (.4, 0)])],
        "spine": [(AZ, [(0, .05), (.2, -.05), (.4, .05)])],
        "chest": [(AY, [(0, -.07), (.2, .07), (.4, -.07)])],
        "armL": [(AZ, [(0, -.3)]), (AX, [(0, -.35), (.2, .35), (.4, -.35)])],
        "head": [(AZ, [(0, -.04), (.2, .04), (.4, -.04)])],
        "tail1": [(AY, [(0, -.3), (.2, .3), (.4, -.3)])],
        "tail2": [(AY, [(0, -.1), (.1, -.35), (.3, .35), (.4, -.1)])],
        "tail3": [(AX, [(0, .1), (.2, -.1), (.4, .1)])]})),
    # Hovering on the balloons: a full wing beat with the wing tips trailing.
    "fly": clip(.6, True, **merge(HOLD_STRINGS, wings(
        [(0, .85), (.18, -.45), (.3, -.3), (.6, .85)],
        [(0, -.2), (.08, .35), (.24, -.15), (.4, -.45), (.6, -.2)]), {
        "hips_y": [(None, [(0, -.02), (.22, .03), (.6, -.02)])],
        "chest": [(AX, [(0, 0), (.2, .08), (.6, 0)])],
        "head": [(AX, [(0, -.05), (.22, .06), (.6, -.05)])],
        "armL": [(AZ, [(0, -.4), (.25, -.2), (.6, -.4)])],
        "legL": [(AX, [(0, .25), (.25, .42), (.6, .25)])],
        "legR": [(AX, [(0, .4), (.3, .56), (.6, .4)])],
        "footL": [(AX, [(0, -.25), (.28, -.42), (.6, -.25)])],
        "footR": [(AX, [(0, -.25), (.33, -.42), (.6, -.25)])],
        "tail1": [(AX, [(0, .1), (.25, -.12), (.6, .1)])],
        "tail2": [(AX, [(0, .05), (.1, .15), (.35, -.15), (.6, .05)])],
        "tail3": [(AY, [(0, .15), (.3, -.15), (.6, .15)])]})),
    # One hard flap (Cross): the game plays it over "fly", then blends back.
    "flap": clip(.3, False, **merge(HOLD_STRINGS, wings(
        [(0, 1.15), (.1, -.65), (.3, .3)],
        [(0, .35), (.06, .55), (.14, -.4), (.3, 0)]), {
        "hips_y": [(None, [(0, -.02), (.1, .05), (.3, 0)])],
        "chest": [(AX, [(0, -.1), (.1, .12), (.3, 0)])],
        "head": [(AX, [(0, -.1), (.12, .1), (.3, 0)])],
        "armL": [(AZ, [(0, -.6), (.1, -.15), (.3, -.4)])],
        "legL": [(AX, [(0, .3), (.1, -.35), (.3, .25)])],
        "legR": [(AX, [(0, .4), (.12, -.25), (.3, .4)])],
        "footL": [(AX, [(0, -.25), (.1, -.6), (.3, -.25)])],
        "footR": [(AX, [(0, -.25), (.12, -.6), (.3, -.25)])],
        "tail1": [(AX, [(0, .2), (.12, -.25), (.3, .05)])]})),
    # Drifting down on the parachute: both hands on the lines, legs pedalling.
    "chute": clip(1.2, True, **merge(wings(
        [(0, -.35), (.3, -.25), (.6, -.35), (.9, -.25), (1.2, -.35)],
        [(0, -.1), (.6, -.2), (1.2, -.1)]), {
        "armR": [(AX, [(0, .35)]), (AZ, [(0, 1.6), (.6, 1.45), (1.2, 1.6)])],
        "armL": [(AX, [(0, .35)]), (AZ, [(0, -1.45), (.6, -1.6), (1.2, -1.45)])],
        "foreR": [(AZ, [(0, .5)])], "foreL": [(AZ, [(0, -.5)])],
        "spine": [(AZ, [(0, .08), (.6, -.08), (1.2, .08)])],
        "legL": [(AX, [(0, .3), (.6, -.15), (1.2, .3)])],
        "legR": [(AX, [(0, -.15), (.6, .3), (1.2, -.15)])],
        "footL": [(AX, [(0, -.3), (.3, -.1), (.6, -.3), (1.2, -.3)])],
        "footR": [(AX, [(0, -.3), (.9, -.1), (1.2, -.3)])],
        "tail1": [(AX, [(0, .35), (.6, .45), (1.2, .35)])],
        "tail2": [(AY, [(0, .2), (.6, -.2), (1.2, .2)])],
        "head": [(AX, [(0, .15), (.6, .08), (1.2, .15)])]})),
    # A grounded rival blowing up a new balloon.
    "pump": clip(.45, True, **merge(wings(
        [(0, .1), (.22, .22), (.45, .1)], [(0, 0), (.3, .1), (.45, 0)]), {
        "hips_y": [(None, [(0, -.03), (.22, 0), (.45, -.03)])],
        "armL": [(AX, [(0, -1.5), (.22, -.7), (.45, -1.5)]), (AZ, [(0, .25)])],
        "armR": [(AX, [(0, -1.5), (.22, -.7), (.45, -1.5)]), (AZ, [(0, -.25)])],
        "chest": [(AX, [(0, .18), (.22, .06), (.45, .18)])],
        "head": [(AX, [(0, .2), (.22, .05), (.45, .2)])],
        "legL": [(AX, [(0, -.12)])], "legR": [(AX, [(0, -.12)])],
        "footL": [(AX, [(0, .12)])], "footR": [(AX, [(0, .12)])],
        "tail1": [(AY, [(0, .2), (.22, -.2), (.45, .2)])]})),
    # Knocked out and falling.
    "tumble": clip(.4, True, **merge(wings(
        [(0, .7), (.1, -.4), (.2, .7), (.3, -.4), (.4, .7)],
        [(0, -.3), (.05, .3), (.15, -.3), (.25, .3), (.35, -.3), (.4, -.3)]), {
        "armL": [(AZ, [(0, -1.9), (.2, -.9), (.4, -1.9)])],
        "armR": [(AZ, [(0, 1.0), (.2, 1.9), (.4, 1.0)])],
        "legL": [(AX, [(0, .6), (.2, -.6), (.4, .6)])],
        "legR": [(AX, [(0, -.6), (.2, .6), (.4, -.6)])],
        "head": [(AZ, [(0, .3), (.2, -.3), (.4, .3)]), (AX, [(0, -.25)])],
        "tail1": [(AY, [(0, .5), (.2, -.5), (.4, .5)])],
        "tail2": [(AY, [(0, .2), (.1, .5), (.3, -.5), (.4, .2)])]})),
    # Wave cleared: arms up, a little hop, happy tail.
    "cheer": clip(.8, True, **merge(wings(
        [(0, .5), (.2, .1), (.4, .5), (.6, .1), (.8, .5)],
        [(0, .2), (.3, -.1), (.5, .2), (.7, -.1), (.8, .2)]), {
        "hips_y": [(None, [(0, 0), (.2, .07), (.4, 0), (.8, 0)])],
        "armL": [(AX, [(0, .3)]), (AZ, [(0, -1.75), (.4, -1.2), (.8, -1.75)])],
        "armR": [(AX, [(0, .3)]), (AZ, [(0, 1.75), (.4, 1.2), (.8, 1.75)])],
        "foreL": [(AZ, [(0, -.5)])], "foreR": [(AZ, [(0, .5)])],
        "legL": [(AX, [(0, 0), (.2, -.3), (.4, 0), (.8, 0)])],
        "legR": [(AX, [(0, 0), (.2, -.3), (.4, 0), (.8, 0)])],
        "head": [(AX, [(0, -.2), (.4, -.1), (.8, -.2)])],
        "tail1": [(AY, [(0, .4), (.4, -.4), (.8, .4)])],
        "tail2": [(AY, [(0, .1), (.2, .45), (.6, -.45), (.8, .1)])]})),
}

# glTF axes <-> Blender armature axes (glTF y up, z forward; Blender z up, -y forward)
def g2b(v): return Vector((v[0], -v[2], v[1]))
def b2g(v): return (v[0], v[2], -v[1])

def interp(keys, t, dur, loop):
    """Smooth (Catmull-Rom) value of a key list at time t; used only to read a
    channel's value at another channel's key time, so poses line up."""
    if len(keys) == 1: return keys[0][1]
    ts = [k[0] for k in keys]
    if t <= ts[0]: return keys[0][1]
    if t >= ts[-1]: return keys[-1][1]
    i = max(j for j in range(len(ts)) if ts[j] <= t)
    t0, a0 = keys[i]; t1, a1 = keys[i + 1]
    u = (t - t0) / (t1 - t0)
    pa = keys[i - 1][1] if i > 0 else (keys[-2][1] if loop and len(keys) > 2 else a0)
    pb = keys[i + 2][1] if i + 2 < len(keys) else (keys[1][1] if loop and len(keys) > 2 else a1)
    m0, m1 = (a1 - pa) / 2, (pb - a0) / 2
    u2, u3 = u * u, u * u * u
    return (2*u3 - 3*u2 + 1) * a0 + (u3 - 2*u2 + u) * m0 + (-2*u3 + 3*u2) * a1 + (u3 - u2) * m1

def channelbag(act, slot):
    from bpy_extras import anim_utils
    return anim_utils.action_get_channelbag_for_slot(act, slot)

def build(rig, name, c):
    act_name = f"{rig.name.replace('_rig', '')}_{name}"
    old = bpy.data.actions.get(act_name)
    if old: bpy.data.actions.remove(old)
    act = bpy.data.actions.new(act_name)
    act.use_fake_user = True
    rig.animation_data_create()
    rig.animation_data.action = act
    for pb in rig.pose.bones:
        pb.rotation_mode = 'QUATERNION'
        pb.rotation_quaternion = (1, 0, 0, 0); pb.location = (0, 0, 0)
    dur, loop, bones = c["dur"], c["loop"], c["bones"]
    for bname in BONES + ["hips_y"]:
        chans = bones.get(bname)
        if not chans: continue
        target = "hips" if bname == "hips_y" else bname
        pb = rig.pose.bones[target]
        Rb = rig.data.bones[target].matrix_local.to_quaternion()
        times = sorted({k[0] for _, keys in chans for k in keys} | {0.0, dur} if loop else {k[0] for _, keys in chans for k in keys})
        prev = None
        for t in times:
            if bname == "hips_y":
                off = Vector((0, interp(chans[0][1], t, dur, loop), 0))
                pb.location = Rb.inverted() @ g2b(off)
                pb.keyframe_insert("location", frame=1 + t * FPS)
                continue
            D = Quaternion()
            for axis, keys in chans:
                D = D @ Quaternion(g2b(axis), interp(keys, t, dur, loop))
            P = Rb.inverted() @ D @ Rb
            if prev is not None and P.dot(prev) < 0: P.negate()
            prev = P.copy()
            pb.rotation_quaternion = P
            pb.keyframe_insert("rotation_quaternion", frame=1 + t * FPS)
    act.use_frame_range = True
    act.frame_range = (1, 1 + dur * FPS)
    act.use_cyclic = loop
    cb = channelbag(act, rig.animation_data.action_slot)
    for fc in cb.fcurves:
        if loop: fc.modifiers.new('CYCLES')
        for kp in fc.keyframe_points:
            kp.interpolation = 'BEZIER'; kp.handle_left_type = kp.handle_right_type = 'AUTO_CLAMPED'
        fc.update()
    return act

def export_rig(rig, scene):
    os.makedirs(OUT, exist_ok=True)
    names = list(CLIPS.keys())
    blob = bytearray(b"DFA1")
    blob += struct.pack("<II", len(BONES), len(names))
    for b in BONES:
        e = b.encode(); blob += struct.pack("<B", len(e)) + e
    rig.animation_data_create()
    for cname in names:
        act = bpy.data.actions[f"{rig.name.replace('_rig', '')}_{cname}"]
        rig.animation_data.action = act
        if act.slots and rig.animation_data.action_slot is None:
            rig.animation_data.action_slot = act.slots[0]
        for pb in rig.pose.bones:  # channels a clip doesn't key must read as rest
            pb.rotation_quaternion = (1, 0, 0, 0); pb.location = (0, 0, 0)
        c = CLIPS[cname]
        n = round(c["dur"] * FPS)
        frames = n if c["loop"] else n + 1
        e = cname.encode()
        blob += struct.pack("<B", len(e)) + e + struct.pack("<fII", float(FPS), frames, 1 if c["loop"] else 0)
        for f in range(frames):
            scene.frame_set(1 + f)
            for b in BONES:
                pb = rig.pose.bones[b]
                Rb = rig.data.bones[b].matrix_local.to_quaternion()
                P = pb.rotation_quaternion.normalized()
                D = Rb @ P @ Rb.inverted()
                v = b2g((D.x, D.y, D.z))
                blob += struct.pack("<4f", v[0], v[1], v[2], D.w)  # x y z w, glTF model space
            hb = rig.pose.bones["hips"]
            off = b2g(rig.data.bones["hips"].matrix_local.to_quaternion() @ hb.location)
            blob += struct.pack("<3f", *off)
    rig.animation_data.action = None
    for pb in rig.pose.bones:
        pb.rotation_quaternion = (1, 0, 0, 0); pb.location = (0, 0, 0)
    path = os.path.join(OUT, rig.name.replace("_rig", "") + ".dfanim")
    open(path, "wb").write(blob)
    return path, len(blob)

def build_all():
    for rn in RIGS:
        rig = bpy.data.objects[rn]
        for name, c in CLIPS.items():
            build(rig, name, c)
        rig.animation_data.action = None

def export_all():
    scene = bpy.data.scenes["DF_Import"]
    scene.render.fps = FPS
    return [export_rig(bpy.data.objects[rn], scene) for rn in RIGS]

if __name__ == "__main__" or True:
    if REBUILD: build_all()
    RESULT = export_all()
