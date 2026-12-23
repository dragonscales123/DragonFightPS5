#!/usr/bin/env python3
"""Cut Meshy's GLBs down for the game: decimate, turn Y up, centre, and write the plain glTF its loader reads.

    prep_models.py KIND IN.glb OUTDIR     (KIND: shark, cloud or spinner; needs bpy, numpy, Pillow)
"""
import json
import sys
from pathlib import Path

import bpy
import numpy as np
from PIL import Image

TRIS = {"shark": 60000, "cloud": 50000, "spinner": 30000}
kind, src, out = sys.argv[1], sys.argv[2], Path(sys.argv[3]) / sys.argv[1]
out.mkdir(parents=True, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src)
ob = next(o for o in bpy.data.objects if o.type == "MESH")
bpy.context.view_layer.objects.active = ob
m = ob.modifiers.new("d", "DECIMATE"); m.ratio = TRIS[kind] / sum(len(p.vertices) - 2 for p in ob.data.polygons)
bpy.ops.object.modifier_apply(modifier="d")
me = ob.data; me.calc_loop_triangles()
W = np.array(ob.matrix_world)
co = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get("co", co); co = co.reshape(-1, 3) @ W[:3, :3].T + W[:3, 3]
nl = np.empty(len(me.loops) * 3, np.float32); me.corner_normals.foreach_get("vector", nl); nl = nl.reshape(-1, 3) @ W[:3, :3].T
uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get("uv", uv); uv = uv.reshape(-1, 2)
lv = np.empty(len(me.loops), np.int32); me.loops.foreach_get("vertex_index", lv)
tl = np.empty(len(me.loop_triangles) * 3, np.int32); me.loop_triangles.foreach_get("loops", tl)
p = co[lv][:, [0, 2, 1]] * [1, 1, -1]; n = nl[:, [0, 2, 1]] * [1, 1, -1]     # Blender's Z up to the game's Y up
p -= (p.min(0) + p.max(0)) / 2
n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
if kind == "spinner":                                                      # the game's shape: balls .35 across the radius, centred .85 out
    p *= .35 / .302
    p[:, 0] += np.sign(p[:, 0]) * np.clip((np.abs(p[:, 0]) - .17) / (.36 - .17), 0, 1) * (.85 - (.952 - .025 - .302) * .35 / .302)
V = np.concatenate([p, n, np.stack([uv[:, 0], 1 - uv[:, 1]], 1)], 1).astype(np.float32)
_, first, inv = np.unique(np.round(V, 5), axis=0, return_index=True, return_inverse=True)
V = V[first]; t = inv.reshape(-1)[tl].astype(np.uint32)
img = next(n.image for mt in bpy.data.materials for n in mt.node_tree.nodes if n.type == "TEX_IMAGE" and any(l.to_socket.name == "Base Color" for o in n.outputs for l in o.links))
raw = out / "_raw.png"; img.filepath_raw = str(raw); img.file_format = "PNG"; img.save()
Image.open(raw).convert("RGB").save(out / f"{kind}_col.jpg", quality=92, subsampling=0); raw.unlink()
small = len(V) < 65536
bufs = [V[:, :3].tobytes(), V[:, 3:6].tobytes(), V[:, 6:].tobytes(), t.astype(np.uint16 if small else np.uint32).tobytes()]
views, blob = [], b""
for i, b in enumerate(bufs):
    views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(b), "target": 34962 if i < 3 else 34963}); blob += b + b"\0" * (-len(b) % 4)
acc = lambda i, c, ty, ct=5126, **k: {"bufferView": i, "componentType": ct, "count": c, "type": ty, **k}
(out / f"{kind}.bin").write_bytes(blob)
(out / f"{kind}.gltf").write_text(json.dumps({
    "asset": {"version": "2.0", "generator": "DragonFight prep_models.py"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": kind, "mesh": 0}],
    "meshes": [{"name": kind, "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "mode": 4, "material": 0}]}],
    "materials": [{"doubleSided": True, "name": kind, "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0.0, "roughnessFactor": .5}}],
    "samplers": [{"magFilter": 9729, "minFilter": 9987}], "textures": [{"sampler": 0, "source": 0}], "images": [{"uri": f"{kind}_col.jpg"}],
    "accessors": [acc(0, len(V), "VEC3", min=V[:, :3].min(0).tolist(), max=V[:, :3].max(0).tolist()), acc(1, len(V), "VEC3"), acc(2, len(V), "VEC2"),
                  acc(3, len(t), "SCALAR", 5123 if small else 5125)],
    "bufferViews": views, "buffers": [{"uri": f"{kind}.bin", "byteLength": len(blob)}]}, indent=1))
print(kind, len(V), "vertices", len(t) // 3, "triangles", V[:, :3].min(0).round(3), V[:, :3].max(0).round(3))
