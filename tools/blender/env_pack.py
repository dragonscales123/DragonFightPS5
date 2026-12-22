# Keep only the scenery mesh (node 0) from a Blender glTF export: one node, one
# mesh, its material with the base colour texture, and a tightly packed buffer.
# usage: python3 env_pack.py <in_dir> <key> <out_dir>
import json, os, struct, sys
from PIL import Image

src, key, out = sys.argv[1], sys.argv[2], sys.argv[3]
g = json.load(open(os.path.join(src, key + ".gltf")))
binsrc = open(os.path.join(src, g["buffers"][0]["uri"]), "rb").read()
node = next((n for n in g["nodes"] if n.get("name", "") in ("game_" + key, key) and "mesh" in n), None)
if node is None: sys.exit("no node named game_" + key + " in the export")
mesh = g["meshes"][node["mesh"]]
os.makedirs(out, exist_ok=True)

blob = bytearray()
views, accs = [], []
amap = {}

def copy_acc(i, target):
    if i in amap: return amap[i]
    a = dict(g["accessors"][i]); v = g["bufferViews"][a["bufferView"]]
    start = v.get("byteOffset", 0) + a.get("byteOffset", 0)
    comp = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}[a["componentType"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
    stride = v.get("byteStride", comp * n)
    data = b"".join(binsrc[start + k * stride:start + k * stride + comp * n] for k in range(a["count"])) if stride != comp * n else binsrc[start:start + comp * n * a["count"]]
    while len(blob) % 4: blob.append(0)
    nv = {"buffer": 0, "byteOffset": len(blob), "byteLength": len(data)}
    if target: nv["target"] = target
    blob.extend(data); views.append(nv)
    a["bufferView"] = len(views) - 1; a.pop("byteOffset", None)
    accs.append(a); amap[i] = len(accs) - 1
    return amap[i]

prims = []
mat_index = None
for p in mesh["primitives"]:
    np_ = {"attributes": {k: copy_acc(v, 34962) for k, v in p["attributes"].items()}, "indices": copy_acc(p["indices"], 34963), "mode": p.get("mode", 4)}
    if "material" in p: np_["material"] = 0; mat_index = p["material"]
    prims.append(np_)

mat = dict(g["materials"][mat_index])
for k in ("normalTexture", "occlusionTexture", "emissiveTexture"): mat.pop(k, None)
pbr = dict(mat.get("pbrMetallicRoughness", {})); pbr.pop("metallicRoughnessTexture", None)
tex_i = pbr["baseColorTexture"]["index"]
img = g["images"][g["textures"][tex_i]["source"]]
im = Image.open(os.path.join(src, img["uri"])).convert("RGB")
if max(im.size) > 2048: im = im.resize((2048, 2048), Image.LANCZOS)
im.save(os.path.join(out, key + "_col.jpg"), quality=88)
pbr["baseColorTexture"] = {"index": 0}
pbr["metallicFactor"] = 0.0
mat["pbrMetallicRoughness"] = pbr

o = {
    "asset": {"version": "2.0", "generator": "DragonFight env_pack.py"},
    "scene": 0, "scenes": [{"nodes": [0]}],
    "nodes": [{"name": key, "mesh": 0}],
    "meshes": [{"name": key, "primitives": prims}],
    "materials": [mat],
    "samplers": [g["samplers"][g["textures"][tex_i].get("sampler", 0)]] if g.get("samplers") else [{}],
    "textures": [{"sampler": 0, "source": 0}],
    "images": [{"uri": key + "_col.jpg"}],
    "accessors": accs, "bufferViews": views,
    "buffers": [{"uri": key + ".bin", "byteLength": len(blob)}],
}
open(os.path.join(out, key + ".bin"), "wb").write(blob)
json.dump(o, open(os.path.join(out, key + ".gltf"), "w"), indent=1)
tris = sum(accs[p["indices"]]["count"] // 3 for p in prims)
print(key, "tris", tris, "bin", len(blob), "verts", accs[prims[0]["attributes"]["POSITION"]]["count"],
      "min", [round(v, 3) for v in accs[prims[0]["attributes"]["POSITION"]]["min"]], "max", [round(v, 3) for v in accs[prims[0]["attributes"]["POSITION"]]["max"]])
