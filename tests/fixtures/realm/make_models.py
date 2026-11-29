# Writes the models of this fixture: python3 make_models.py packages/base/models
import struct, zlib, json, sys, pathlib

def png(size, pixel):
    def chunk(t, b): return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    raw = b''.join(b'\0' + b''.join(bytes(pixel(x, y)) for x in range(size)) for y in range(size))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))

def bricks(x, y):
    mortar = y % 4 == 0 or (x + (4 if (y // 4) % 2 else 0)) % 8 == 0
    v = 150 if mortar else 255
    return (v, v, v, 255)

def sub(a, b): return [a[i] - b[i] for i in range(3)]
def cross(a, b): return [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]]

class Shape:
    def __init__(self, color, image=None):
        self.color, self.image, self.pos, self.nrm, self.uv, self.idx = color, image, [], [], [], []
    def face(self, *p):  # counter-clockwise seen from outside
        n = cross(sub(p[1], p[0]), sub(p[2], p[0])); l = sum(v*v for v in n) ** .5; n = [v/l for v in n]
        first = len(self.pos)
        uvs = [(0, 1), (1, 1), (1, 0), (0, 0)]
        for i, v in enumerate(p):
            self.pos.append(v); self.nrm.append(n); self.uv.append(uvs[i])
        for i in range(1, len(p) - 1):
            self.idx += [first, first + i, first + i + 1]

def box(s, x0, y0, z0, x1, y1, z1):
    s.face([x0,y0,z1],[x1,y0,z1],[x1,y1,z1],[x0,y1,z1]); s.face([x1,y0,z0],[x0,y0,z0],[x0,y1,z0],[x1,y1,z0])
    s.face([x1,y0,z1],[x1,y0,z0],[x1,y1,z0],[x1,y1,z1]); s.face([x0,y0,z0],[x0,y0,z1],[x0,y1,z1],[x0,y1,z0])
    s.face([x0,y1,z1],[x1,y1,z1],[x1,y1,z0],[x0,y1,z0]); s.face([x0,y0,z0],[x1,y0,z0],[x1,y0,z1],[x0,y0,z1])

def pyramid(s, half, y0, top):
    a, b, c, d = [-half,y0,half], [half,y0,half], [half,y0,-half], [-half,y0,-half]
    t = [0, top, 0]
    for p, q in ((a,b), (b,c), (c,d), (d,a)):
        s.face(p, q, t)

def write(path, shapes):
    blob, views, accessors, prims, materials, images, textures = b'', [], [], [], [], [], []
    def view(data):
        nonlocal blob
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data)})
        blob += data + b'\0' * (-len(data) % 4)
        return len(views) - 1
    def accessor(data, count, kind, component, **extra):
        accessors.append({"bufferView": view(data), "count": count, "type": kind, "componentType": component, **extra})
        return len(accessors) - 1
    for s in shapes:
        n = len(s.pos)
        flat = lambda rows: struct.pack('<%df' % sum(map(len, rows)), *[v for r in rows for v in r])
        attributes = {
            "POSITION": accessor(flat(s.pos), n, "VEC3", 5126, min=[min(p[i] for p in s.pos) for i in range(3)], max=[max(p[i] for p in s.pos) for i in range(3)]),
            "NORMAL": accessor(flat(s.nrm), n, "VEC3", 5126),
            "TEXCOORD_0": accessor(flat(s.uv), n, "VEC2", 5126)}
        indices = accessor(struct.pack('<%dH' % len(s.idx), *s.idx), len(s.idx), "SCALAR", 5123)
        pbr = {"baseColorFactor": [*s.color, 1]}
        if s.image:
            images.append({"bufferView": view(s.image), "mimeType": "image/png"})
            textures.append({"source": len(images) - 1})
            pbr["baseColorTexture"] = {"index": len(textures) - 1}
        materials.append({"pbrMetallicRoughness": pbr})
        prims.append({"attributes": attributes, "indices": indices, "material": len(materials) - 1})
    doc = {"asset": {"version": "2.0", "generator": "ForgeExten test models"}, "buffers": [{"byteLength": len(blob)}],
           "bufferViews": views, "accessors": accessors, "materials": materials, "meshes": [{"primitives": prims}],
           "nodes": [{"mesh": 0}], "scenes": [{"nodes": [0]}], "scene": 0}
    if images: doc["images"], doc["textures"] = images, textures
    text = json.dumps(doc, separators=(',', ':')).encode(); text += b' ' * (-len(text) % 4)
    path.write_bytes(struct.pack('<4sII', b'glTF', 2, 28 + len(text) + len(blob)) + struct.pack('<I4s', len(text), b'JSON') + text
                     + struct.pack('<I4s', len(blob), b'BIN\0') + blob)

out = pathlib.Path(sys.argv[1])
wall = png(16, bricks)
colors = {"red": (.85, .25, .2), "green": (.3, .7, .3), "blue": (.25, .45, .85)}
for name, color in colors.items():
    walls = Shape((.9, .85, .75), wall); box(walls, -.9, 0, -.9, .9, 1.1, .9)
    roof = Shape(color); pyramid(roof, 1.15, 1.1, 2.2)
    write(out / f"granary_{name}.glb", [walls, roof])
    tent = Shape(color); pyramid(tent, .6, 0, 1.1)
    write(out / f"soldiers_{name}.glb", [tent])
    gate = Shape((.6, .6, .6), wall); box(gate, -1.2, 0, -.15, -.35, .8, .15); box(gate, .35, 0, -.15, 1.2, .8, .15)
    banner = Shape(color); box(banner, -.35, .55, -.1, .35, .8, .1)
    write(out / f"gate_{name}.glb", [gate, banner])
    load = Shape(color); box(load, -.3, .2, -.3, .3, .6, .3)
    wheels = Shape((.25, .18, .1)); box(wheels, -.4, 0, -.35, -.2, .25, .35); box(wheels, .2, 0, -.35, .4, .25, .35)
    write(out / f"caravan_{name}.glb", [load, wheels])
post = Shape((.9, .8, .3)); box(post, -.12, 0, -.12, .12, 1.2, .12); box(post, -.4, .8, -.05, .4, 1.15, .05)
write(out / "envoys.glb", [post])
crystal = Shape((.85, .95, 1.0)); pyramid(crystal, .8, 1.5, 3.0); pyramid(crystal, .8, 1.5, .3)
write(out / "frost.glb", [crystal])
