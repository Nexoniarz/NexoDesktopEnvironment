# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Renders the pictures for people who have none of their own:

    blender -b --factory-startup -P render.py -- FOLDER [--size=512] [--samples=96] [NAME...]

Each scene is made here from simple shapes, so there is nothing else to keep.
The settings have them as JPEG files of 384 x 384 pixels."""

import math
import random
import sys
from pathlib import Path

import bpy
from mathutils import Quaternion, Vector

SCENES = {}


def scene(function):
    SCENES[function.__name__] = function
    return function


def rgb(text):
    """A colour as in the web, for light that is added up."""
    parts = [int(text[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple(p / 12.92 if p <= 0.04045 else ((p + 0.055) / 1.055) ** 2.4 for p in parts) + (1,)


def material(colour, rough=0.45, glass=0.0, metal=0.0, glow=0.0, coat=0.0, soft=0.0, ior=1.45, film=0.0):
    m = bpy.data.materials.new(colour)
    m.use_nodes = True
    node = m.node_tree.nodes["Principled BSDF"].inputs
    node["Base Color"].default_value = rgb(colour)
    node["Roughness"].default_value = rough
    node["Metallic"].default_value = metal
    node["Transmission Weight"].default_value = glass
    node["IOR"].default_value = ior
    node["Coat Weight"].default_value = coat
    node["Subsurface Weight"].default_value = soft
    node["Subsurface Radius"].default_value = (0.3, 0.15, 0.1)
    node["Thin Film Thickness"].default_value = film
    if glow:
        node["Emission Color"].default_value = rgb(colour)
        node["Emission Strength"].default_value = glow
    return m


def blend(stops, scale=1.0, axis="Z", rough=0.5, glow=0.0, coat=0.0):
    """A material whose colour changes along an axis of the object, from -scale to scale."""
    m = material(stops[0], rough=rough, coat=coat)
    tree = m.node_tree
    place, parts, range_, ramp = (tree.nodes.new("ShaderNode" + n) for n in ("TexCoord", "SeparateXYZ", "MapRange", "ValToRGB"))
    range_.inputs["From Min"].default_value, range_.inputs["From Max"].default_value = -scale, scale
    fill_ramp(ramp, stops)
    tree.links.new(place.outputs["Object"], parts.inputs[0])
    tree.links.new(parts.outputs[axis], range_.inputs["Value"])
    tree.links.new(range_.outputs[0], ramp.inputs[0])
    node = tree.nodes["Principled BSDF"]
    tree.links.new(ramp.outputs[0], node.inputs["Base Color"])
    if glow:
        tree.links.new(ramp.outputs[0], node.inputs["Emission Color"])
        node.inputs["Emission Strength"].default_value = glow
    return m


def fill_ramp(ramp, stops):
    points = ramp.color_ramp.elements
    while len(points) < len(stops):
        points.new(0.5)
    for i, stop in enumerate(stops):
        points[i].position, points[i].color = i / (len(stops) - 1), rgb(stop)


def sky(stops, strength=1.0, stars=False):
    """What is behind: a change of colours from the bottom to the top of the picture, and some of its light."""
    world = bpy.data.worlds.new("sky")
    bpy.context.scene.world = world
    world.use_nodes = True
    tree = world.node_tree
    place, parts, ramp = (tree.nodes.new("ShaderNode" + n) for n in ("TexCoord", "SeparateXYZ", "ValToRGB"))
    fill_ramp(ramp, stops)
    tree.links.new(place.outputs["Window"], parts.inputs[0])
    tree.links.new(parts.outputs["Y"], ramp.inputs[0])
    ground = tree.nodes["Background"]
    ground.inputs[1].default_value = strength
    tree.links.new(ramp.outputs[0], ground.inputs[0])
    if stars:
        rng = random.Random(7)
        white = material("ffffff", glow=6)
        camera = bpy.context.scene.camera
        turn = camera.matrix_world.to_3x3()
        for _ in range(90):
            at = camera.location + turn @ Vector((rng.uniform(-9, 9), rng.uniform(-9, 9), -24))
            ball(at, rng.choice((0.02, 0.025, 0.03, 0.05)), white, 1)


def finish(thing, m, smooth=True):
    thing.data.materials.append(m)
    if smooth:
        for face in thing.data.polygons:
            face.use_smooth = True
    return thing


def ball(at, size, m, detail=4, stretch=(1, 1, 1)):
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=detail, radius=size, location=at)
    thing = bpy.context.object
    thing.scale = stretch
    return finish(thing, m)


def box(at, size, m, round_=0.1, turn=(0, 0, 0)):
    bpy.ops.mesh.primitive_cube_add(size=1, location=at, rotation=turn)
    thing = bpy.context.object
    thing.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False)
    edge = thing.modifiers.new("edge", "BEVEL")
    edge.width, edge.segments = round_, 8
    return finish(thing, m)


def rod(at, size, high, m, top=None, round_=0.05, turn=(0, 0, 0), sides=64):
    bpy.ops.mesh.primitive_cone_add(vertices=sides, radius1=size, radius2=size if top is None else top, depth=high, location=at, rotation=turn)
    thing = bpy.context.object
    if round_:
        edge = thing.modifiers.new("edge", "BEVEL")
        edge.width, edge.segments, edge.limit_method = round_, 6, "ANGLE"
    return finish(thing, m)


def ring(at, size, thick, m, turn=(0, 0, 0)):
    bpy.ops.mesh.primitive_torus_add(major_radius=size, minor_radius=thick, major_segments=128, minor_segments=32, location=at, rotation=turn)
    return finish(bpy.context.object, m)


def spun(outline, m, at=(0, 0, 0), turns=64):
    """A shape as from a potter's wheel; the outline has distances from the axis and heights."""
    verts, faces = [], []
    for i in range(turns):
        angle = 2 * math.pi * i / turns
        verts += [(r * math.cos(angle), r * math.sin(angle), z) for r, z in outline]
    n = len(outline)
    for i in range(turns):
        for k in range(n - 1):
            a, b = i * n + k, (i + 1) % turns * n + k
            faces.append((a, b, b + 1, a + 1))
    mesh = bpy.data.meshes.new("spun")
    mesh.from_pydata(verts, [], faces)
    thing = bpy.data.objects.new("spun", mesh)
    thing.location = at
    bpy.context.collection.objects.link(thing)
    smooth = thing.modifiers.new("smooth", "SUBSURF")
    smooth.levels = smooth.render_levels = 2
    return finish(thing, m)


def line(points, thick, m, closed=False):
    curve = bpy.data.curves.new("line", "CURVE")
    curve.dimensions, curve.bevel_depth, curve.bevel_resolution, curve.use_fill_caps = "3D", thick, 8, True
    spline = curve.splines.new("NURBS")
    spline.points.add(len(points) - 1)
    for p, at in zip(spline.points, points):
        p.co = (*at, 1)
    spline.use_endpoint_u, spline.use_cyclic_u, spline.order_u, spline.resolution_u = not closed, closed, 4, 16
    thing = bpy.data.objects.new("line", curve)
    thing.data.materials.append(m)
    bpy.context.collection.objects.link(thing)
    return thing


def land(height, m, size=12.0, steps=220, at=(0, 0, 0), smooth=True):
    """Ground whose height is a function of the place."""
    bpy.ops.mesh.primitive_grid_add(x_subdivisions=steps, y_subdivisions=steps, size=size, location=at)
    thing = bpy.context.object
    for v in thing.data.vertices:
        v.co.z = height(v.co.x, v.co.y)
    return finish(thing, m, smooth)


def surface(thing, above, towards):
    """Where a look from `above` in this direction meets a thing, and which way its surface looks there."""
    bpy.context.view_layer.update()
    seen = thing.evaluated_get(bpy.context.evaluated_depsgraph_get())
    back = seen.matrix_world.inverted()
    start, end = back @ Vector(above), back @ (Vector(above) + Vector(towards))
    hit, at, normal, _ = seen.ray_cast(start, (end - start).normalized())
    if not hit:
        raise ValueError(f"nothing of {thing.name} there: {above}")
    return seen.matrix_world @ at, (back.transposed().to_3x3() @ normal).normalized()


def facing(normal, turn=0.0):
    """The rotation of a thing that is to stand on a surface."""
    return (Vector(normal).to_track_quat("Z", "Y") @ Quaternion((0, 0, 1), turn)).to_euler()


def sprinkle(rng, thing, place, direction, size, colours):
    """Lies on the surface, and a little in it."""
    at, normal = surface(thing, place, direction)
    lying = Vector(normal).to_track_quat("Z", "Y") @ Quaternion((0, 0, 1), rng.uniform(0, 2 * math.pi)) @ Quaternion((1, 0, 0), math.pi / 2)
    rod(at + normal * size * 0.55, size, size * 5.5, rng.choice(colours), round_=size * 0.9, turn=lying.to_euler(), sides=16)


def light(at, strength, colour="ffffff", size=3.0, to=(0, 0, 0)):
    bpy.ops.object.light_add(type="AREA", location=at)
    lamp = bpy.context.object
    lamp.data.energy, lamp.data.size, lamp.data.color = strength, size, rgb(colour)[:3]
    lamp.rotation_euler = (Vector(to) - Vector(at)).to_track_quat("-Z", "Y").to_euler()
    lamp.visible_camera = False


def studio(key=900, rim="88aaff"):
    light((-4, -5, 6), key, "fff1e0", 3)
    light((5, -3, 2), key * 0.3, "ffffff", 5)
    light((3, 5, 5), key * 0.9, rim, 3)


def look(at, to=(0, 0, 0), lens=60.0, blur=None):
    bpy.ops.object.camera_add(location=at)
    camera = bpy.context.object
    camera.rotation_euler = (Vector(to) - Vector(at)).to_track_quat("-Z", "Y").to_euler()
    camera.data.lens = lens
    if blur:
        camera.data.dof.use_dof, camera.data.dof.aperture_fstop = True, blur
        camera.data.dof.focus_distance = (Vector(to) - Vector(at)).length
    bpy.context.scene.camera = camera
    bpy.context.view_layer.update()


# --- the pictures -----------------------------------------------------------------------

@scene
def duck():
    look((-3.2, -7.5, 2.6), (0, 0, 0.55), 62)
    sky(["1aa6b8", "5fd3d6", "c9f3ee"], 0.7)
    studio(900, "ffffff")
    yellow = material("ffc416", 0.28, coat=0.6, soft=0.15)
    orange, black, white = material("ff7a1a", 0.35, coat=0.4), material("101014", 0.1, coat=1), material("ffffff", 0.2, glow=0.5)
    spun([(0.001, -0.75), (0.8, -0.72), (1.25, -0.35), (1.32, 0.0), (1.1, 0.35), (0.5, 0.55), (0.001, 0.58)], yellow).scale = (1.15, 0.95, 1)
    ball((-0.55, 0, 1.15), 0.78, yellow, 5)
    ball((1.25, 0, 0.35), 0.45, yellow, 4, (1.1, 0.7, 0.9)).rotation_euler = (0, -0.7, 0)
    for side in (-1, 1):
        ball((0.25, side * 1.02, 0.05), 0.6, yellow, 4, (1.15, 0.35, 0.65)).rotation_euler = (0, -0.2, 0)
        ball((-1.1, side * 0.42, 1.4), 0.135, black, 4)
        ball((-1.2, side * 0.44, 1.46), 0.04, white, 3)
    ball((-1.38, 0, 1.12), 0.34, orange, 4, (1.1, 1.05, 0.34))
    ball((-1.33, 0, 1.0), 0.28, orange, 4, (1.0, 0.95, 0.3))
    water = material("1fb5c4", 0.06, glass=0.3, coat=1)
    land(lambda x, y: -0.42 + 0.05 * math.sin(5 * math.hypot(x, y)) * math.exp(-0.18 * math.hypot(x, y)), water, 30, 300)


@scene
def cactus():
    look((0, -8.5, 2.4), (0, 0, 1.0), 62)
    sky(["ff9a7b", "ffb99a", "ffe0c2"], 0.9)
    studio(800, "ffd0a0")
    green, spike = material("3fa66a", 0.5, soft=0.1), material("fff6d8", 0.5)
    clay, earth, pink = material("e8603c", 0.55), material("5b3a2a", 0.9), material("ff5fa2", 0.4, soft=0.2)

    def stem(path, size, ribs):
        """Along a path in the plane of the picture, with a round end and ribs that have spikes."""
        turns, rows = ribs * 12, 90
        length = [0.0]
        for a, b in zip(path, path[1:]):
            length.append(length[-1] + (b - a).length)

        def at(t):
            want = t * length[-1]
            k = next(i for i in range(1, len(length)) if length[i] >= want - 1e-9)
            share = (want - length[k - 1]) / (length[k] - length[k - 1])
            return path[k - 1].lerp(path[k], share), (path[min(k + 1, len(path) - 1)] - path[max(k - 2, 0)]).normalized()

        def point(t, a, more=0.0):
            middle, along = at(t)
            side = Vector((along.z, 0, -along.x))
            left = (1 - t) * length[-1]  # to the end, which is half a ball
            round_ = math.sqrt(max(1 - (1 - left / size) ** 2, 0)) if left < size else 1.0
            out = side * math.cos(a) + Vector((0, 1, 0)) * math.sin(a)
            return middle + out * (size * round_ * (1 + 0.09 * math.cos(ribs * a)) + more), (out * round_ + along * (1 - round_)).normalized()
        stops = [1 - (1 - r / rows) ** 1.8 for r in range(rows + 1)]  # closer together at the round end
        verts = [point(t, 2 * math.pi * i / turns)[0] for t in stops for i in range(turns)]
        faces = [(r * turns + i, r * turns + (i + 1) % turns, (r + 1) * turns + (i + 1) % turns, (r + 1) * turns + i) for r in range(rows) for i in range(turns)]
        mesh = bpy.data.meshes.new("stem")
        mesh.from_pydata(verts, [], faces)
        thing = bpy.data.objects.new("stem", mesh)
        bpy.context.collection.objects.link(thing)
        finish(thing, green)
        count = round(length[-1] / 0.27)
        for i in range(ribs):
            for k in range(1, count):
                foot, out = point(k / count, 2 * math.pi * i / ribs)
                for lean in (-0.5, 0, 0.5):
                    way = (out + Vector((lean * out.z, lean * 0.6, -lean * out.x + lean * 0.5))).normalized()
                    rod(foot + way * 0.045, 0.011, 0.11, spike, 0.002, 0, facing(way), 6)

    def arm(side, low, out, high):
        corner = 0.32
        path = [Vector((side * x, 0, low)) for x in (0.3, 0.5, out - corner)]
        path += [Vector((side * (out - corner + corner * math.sin(a)), 0, low + corner - corner * math.cos(a))) for a in (math.pi / 2 * i / 10 for i in range(1, 11))]
        return path + [Vector((side * out, 0, low + corner + (high - corner) * i / 4)) for i in range(1, 5)]
    stem([Vector((0, 0, z)) for z in (-0.05, 0.5, 1.2, 1.9, 2.55)], 0.66, 12)
    stem(arm(1, 0.95, 1.2, 1.15), 0.27, 9)
    stem(arm(-1, 0.65, 1.15, 0.95), 0.24, 9)
    for i in range(7):
        a = 2 * math.pi * i / 7
        petal = ball((0.15 * math.cos(a), 0.15 * math.sin(a), 2.6), 0.15, pink, 4, (1.15, 0.75, 0.35))
        petal.rotation_euler = (0, -0.45, a)
    ball((0, 0, 2.62), 0.09, material("ffd84d", 0.5), 4)
    spun([(0.001, -1.15), (0.72, -1.15), (0.76, -1.1), (0.95, -0.2), (1.08, -0.18), (1.1, -0.1), (1.1, 0.15), (1.05, 0.2), (0.95, 0.18), (0.93, 0.0)], clay)
    rod((0, 0, 0.0), 0.94, 0.12, earth)
    land(lambda x, y: -1.15 + max(0, y - 2) ** 2 * 0.16, material("ffb08c", 0.8), 40, 120)


@scene
def donut():
    look((0, -5.6, 5.2), (0, 0, -0.05), 62)
    sky(["7b5cff", "9f7bff", "c6a8ff"], 0.8)
    studio(900, "ffb0ff")
    dough, icing = material("e0a35c", 0.6, soft=0.15), material("ff6fb0", 0.2, coat=0.8, soft=0.2)
    ring((0, 0, 0), 1.25, 0.68, dough).scale = (1, 1, 0.85)
    turns, across = 180, 24
    verts, faces = [], []
    for i in range(turns):
        a = 2 * math.pi * i / turns
        drip = 0.16 * math.sin(5 * a) + 0.1 * math.sin(9 * a + 1) + 0.07 * math.sin(14 * a + 2)
        for k in range(across + 1):
            b = -0.35 - drip + (math.pi + 0.7 + 2 * drip) * k / across
            lip = 0.74 - 0.05 * (abs(2 * k / across - 1) ** 8)
            r = 1.25 + lip * math.cos(b)
            verts.append((r * math.cos(a), r * math.sin(a), 0.85 * lip * math.sin(b) + 0.02))
    n = across + 1
    for i in range(turns):
        for k in range(across):
            p, q = i * n + k, (i + 1) % turns * n + k
            faces.append((p, q, q + 1, p + 1))
    mesh = bpy.data.meshes.new("icing")
    mesh.from_pydata(verts, [], faces)
    thing = bpy.data.objects.new("icing", mesh)
    bpy.context.collection.objects.link(thing)
    finish(thing, icing)
    rng = random.Random(4)
    colours = [material(c, 0.3, coat=0.5) for c in ("ffe14d", "5ce1ff", "ffffff", "7dff9a", "ff8a3c")]
    placed = []
    while len(placed) < 85:
        a, b = rng.uniform(0, 2 * math.pi), rng.uniform(0.4, 2.6)
        ring_ = Vector((1.25 * math.cos(a), 1.25 * math.sin(a), 0))
        out = Vector((math.cos(a) * math.cos(b), math.sin(a) * math.cos(b), 0.85 * math.sin(b)))
        place = ring_ + out
        if all((place - other).length > 0.24 for other in placed):
            placed.append(place)
            sprinkle(rng, thing, place, -out, 0.034, colours)
    land(lambda x, y: -0.6, material("8f6bff", 0.7), 40, 2)


@scene
def planet():
    look((0, -9, 1.6), (0, 0, 0), 62)
    sky(["12082e", "2b1160", "5a2a8c"], 0.35, stars=True)
    light((-6, -6, 5), 1900, "ffe3c4", 2)
    light((6, 3, -1), 900, "7a5cff", 3)
    m = blend(["5b2a86", "ff7a59", "ffd08a", "ff9a62", "e8507a", "ffcf9a", "c2457e", "4b2a8a"], 1.55, rough=0.55)
    tree = m.node_tree  # clouds that bend the stripes
    noise, add = tree.nodes.new("ShaderNodeTexNoise"), tree.nodes.new("ShaderNodeVectorMath")
    noise.inputs["Scale"].default_value = 1.6
    noise.inputs["Detail"].default_value = 6
    shrink = tree.nodes.new("ShaderNodeVectorMath")
    shrink.operation, shrink.inputs[1].default_value = "SCALE", (0, 0, 0)
    shrink.inputs["Scale"].default_value = 0.55
    place = next(n for n in tree.nodes if n.type == "TEX_COORD")
    parts = next(n for n in tree.nodes if n.type == "SEPXYZ")
    tree.links.new(place.outputs["Object"], noise.inputs["Vector"])
    tree.links.new(noise.outputs["Color"], shrink.inputs[0])
    tree.links.new(place.outputs["Object"], add.inputs[0])
    tree.links.new(shrink.outputs[0], add.inputs[1])
    tree.links.new(add.outputs[0], parts.inputs[0])
    ball((0, 0, 0), 1.55, m, 6).rotation_euler = (0.35, 0.3, 0)
    for size, thick, colour in ((2.05, 0.1, "ffd9b0"), (2.34, 0.13, "e7a0c8"), (2.66, 0.1, "a98bff"), (2.9, 0.05, "fff0dc")):
        ring((0, 0, 0), size, thick, material(colour, 0.5), (0.32, 0.38, 0)).scale = (1, 1, 0.05)
    ball((2.4, -1.5, 1.75), 0.26, material("bfd4ff", 0.7), 4)


@scene
def mountains():
    look((0, -11, 2.2), (0, 0, 1.75), 50)
    sky(["ffb36b", "ff7e6b", "b0529a", "3b2a78"], 0.9)
    light((-7, -3, 5), 2600, "ffb27a", 2, (0, 2, 1))
    light((6, -6, 6), 500, "8a7bff", 5)
    rng = random.Random(11)
    peaks = [(-2.6, 3.0, 2.9, 1.5), (0.5, 4.0, 4.1, 1.9), (3.4, 3.2, 3.1, 1.6), (-4.9, 4.4, 2.6, 1.8), (1.9, 1.8, 1.6, 1.0), (-1.3, 1.6, 1.3, 1.0), (5.6, 4.6, 2.9, 1.8)]

    def high(x, y):
        h = max(p[2] * max(0, 1 - math.hypot(x - p[0], y - p[1]) / (p[3] * 1.5)) for p in peaks)
        return h + rng.uniform(-0.13, 0.13) * min(1, h * 1.4) - 0.02
    m = blend(["2b2452", "4a3a7c", "7a5aa0", "ffe9dc", "ffffff"], 4.2, rough=0.8)
    range_ = next(n for n in m.node_tree.nodes if n.type == "MAP_RANGE")
    range_.inputs["From Min"].default_value = 0
    land(high, m, 16, 62, (0, 2, 0), smooth=False)
    ball((-1.9, 16, 5.0), 1.15, material("ffe7b0", glow=5), 5)
    water = material("51407f", 0.07, metal=0.4)
    land(lambda x, y: 0.1, water, 60, 2)
    for _ in range(46):
        x, y = rng.uniform(-5, 5), rng.uniform(-1.6, 0.2)
        size = rng.uniform(0.12, 0.24)
        if abs(x) < 1.5:
            continue
        for k in range(3):
            rod((x, y, 0.15 + size * (0.9 + k * 0.95)), size * (1 - k * 0.24), size * 1.7, material("1f2a4d", 0.9), 0.0, 0, sides=7)


@scene
def crystals():
    look((0, -8.2, 2.3), (0, 0, 0.75), 62)
    sky(["160a33", "2a1260", "0f2b5c"], 0.5)
    light((-4, -4, 6), 900, "ffd0ff", 2)
    light((4, 3, 4), 1600, "39d5ff", 2)
    light((-4, 3, 1), 1200, "ff3fc0", 2)
    rng = random.Random(3)
    kinds = [material(c, 0.04, glass=0.85, glow=g, ior=1.5, film=f) for c, g, f in
             (("c38bff", 0.25, 400), ("6fd6ff", 0.2, 300), ("ff8be0", 0.25, 500))]
    places = [(0, 0, 2.5, 0.5, 0, 0)] + [(1.05 * math.cos(a), 0.7 * math.sin(a), rng.uniform(1.0, 1.9), rng.uniform(0.25, 0.4), 0.42 * math.cos(a), 0.42 * math.sin(a))
                                        for a in (i * 2 * math.pi / 8 + 0.2 for i in range(8))]
    for i, (x, y, high, size, lean_x, lean_y) in enumerate(places):
        rod((x, y, high / 2 - 0.3), size, high, kinds[i % 3], size * 0.86, 0.02, (-lean_y, lean_x, i), 6).data.polygons.foreach_set("use_smooth", [False] * 8)
        turn = bpy.context.object.matrix_world.copy()
        bpy.context.view_layer.update()
        turn = bpy.context.object.matrix_world
        rod(turn @ Vector((0, 0, high / 2 + size * 0.5)), size * 0.86, size, kinds[i % 3], 0.0, 0, (-lean_y, lean_x, i), 6).data.polygons.foreach_set("use_smooth", [False] * 7)
    rock = material("2a2248", 0.9)
    for _ in range(26):
        a, r = rng.uniform(0, 7), rng.uniform(0.7, 2.1)
        ball((r * math.cos(a), r * math.sin(a), -0.45), rng.uniform(0.2, 0.5), rock, 1, (1, 1, 0.6)).data.polygons.foreach_set("use_smooth", [False] * 20)
    land(lambda x, y: -0.5, material("1d1740", 0.25), 40, 2)


@scene
def mushroom():
    look((0, -8, 1.5), (0, 0, 1.0), 62, 1.2)
    sky(["2f7d5b", "7cc98a", "e9f7b4"], 0.9)
    studio(900, "eaff9a")
    red, white, stalk = material("e8362e", 0.25, coat=0.7, soft=0.1), material("fff6e6", 0.6), material("f7e8cf", 0.6, soft=0.25)

    def one(x, y, size, lean):
        before = set(bpy.data.objects)
        spun([(0.001, 0), (0.42, 0.0), (0.46, 0.15), (0.32, 0.6), (0.27, 1.2), (0.3, 1.5)], stalk)
        cap = spun([(0.3, 1.42), (1.1, 1.38), (1.32, 1.42), (1.36, 1.55), (1.2, 1.95), (0.75, 2.35), (0.001, 2.5)], red)
        spun([(0.28, 1.4), (1.25, 1.42)], material("ffe9cf", 0.8))
        ring((0, 0, 1.05), 0.33, 0.07, stalk).scale = (1, 1, 0.8)
        for turn, up, big in ((-1.9, 0.55, 0.2), (-1.15, 0.85, 0.24), (-2.6, 0.8, 0.17), (-1.5, 1.25, 0.15), (-0.5, 0.5, 0.18), (-0.45, 1.05, 0.15), (-2.9, 1.25, 0.14), (-1.45, 0.22, 0.13), (-0.9, 0.2, 0.1), (-2.35, 0.25, 0.12)):
            way = Vector((math.cos(turn) * math.cos(up), math.sin(turn) * math.cos(up), math.sin(up)))
            at, normal = surface(cap, Vector((0, 0, 1.5)) + way * 4, -way)
            ball(at, big, white, 4, (1, 1, 0.22)).rotation_euler = facing(normal)
        root = bpy.data.objects.new("root", None)
        bpy.context.collection.objects.link(root)
        for thing in set(bpy.data.objects) - before - {root}:
            thing.parent = root
        root.location, root.scale, root.rotation_euler = (x, y, 0), (size,) * 3, (0, lean, 0)
    one(-0.25, 0, 0.98, -0.06)
    one(1.35, -0.4, 0.45, 0.16)
    one(-1.65, -0.5, 0.33, -0.2)
    grass = [material(c, 0.7) for c in ("4fae5a", "6cc56a", "3c9150")]
    land(lambda x, y: 0.04 * math.sin(3 * x) * math.cos(2 * y), grass[2], 40, 160)
    rng = random.Random(5)
    for _ in range(420):
        x, y = rng.uniform(-3.4, 3.4), rng.uniform(-2.6, 2.5)
        if math.hypot(x + 0.25, y) < 0.6:
            continue
        rod((x, y, 0.16), 0.035, rng.uniform(0.3, 0.6), rng.choice(grass), 0.0, 0, (rng.uniform(-0.4, 0.4), rng.uniform(-0.4, 0.4), 0), 5)


def puffs(rng, places, m):
    for x, y, z, size in places:
        for _ in range(7):
            ball((x + rng.uniform(-1, 1) * size, y + rng.uniform(-0.3, 0.3), z + rng.uniform(-0.15, 0.2) * size), size * rng.uniform(0.4, 0.62), m, 4)


@scene
def balloon():
    look((0, -9.5, 0.2), (0, 0, 0.45), 60)
    sky(["ffe3c2", "9fdcff", "3d9bf0"], 1.0)
    studio(900, "ffe0c0")
    gores, colours = 16, [material(c, 0.45, coat=0.2) for c in ("ff4a5a", "ffc53a", "fff4e2", "ff8a3a")]
    outline = [(0.3, -1.15), (0.55, -0.75), (0.95, -0.15), (1.3, 0.5), (1.38, 1.0), (1.2, 1.55), (0.8, 1.95), (0.35, 2.13), (0.001, 2.16)]
    fine = 6
    verts, faces = [], []
    for i in range(gores * fine):
        a = 2 * math.pi * i / (gores * fine)
        swell = 1 + 0.035 * abs(math.sin(gores * a / 2))
        verts += [(r * swell * math.cos(a), r * swell * math.sin(a), z) for r, z in outline]
    n = len(outline)
    for i in range(gores * fine):
        k = (i + 1) % (gores * fine)
        faces += [(i * n + r, k * n + r, k * n + r + 1, i * n + r + 1) for r in range(n - 1)]
    mesh = bpy.data.meshes.new("balloon")
    mesh.from_pydata(verts, [], faces)
    thing = bpy.data.objects.new("balloon", mesh)
    bpy.context.collection.objects.link(thing)
    for m in colours:
        mesh.materials.append(m)
    for index, face in enumerate(mesh.polygons):
        face.use_smooth, face.material_index = True, index // (n - 1) // fine % len(colours)
    smooth = thing.modifiers.new("smooth", "SUBSURF")
    smooth.levels = smooth.render_levels = 2
    basket, rope = material("b5743c", 0.7), material("6b4526", 0.8)
    box((0, 0, -1.85), (0.5, 0.5, 0.38), basket, 0.08)
    ring((0, 0, -1.66), 0.27, 0.05, rope)
    for x in (-0.2, 0.2):
        for y in (-0.2, 0.2):
            line([(x, y, -1.7), (x * 1.15, y * 1.15, -1.4), (x * 1.3, y * 1.3, -1.08)], 0.016, rope)
    rng = random.Random(2)
    puffs(rng, [(-2.3, 0.8, -1.5, 0.75), (2.2, 1.2, -0.7, 0.65), (-2.3, 2.5, 1.7, 0.5), (1.6, -0.9, -2.15, 0.6)], material("ffffff", 0.9, soft=0.3))


@scene
def robot():
    look((-1.6, -8.4, 1.6), (0, 0, 0.75), 62)
    sky(["ffb52e", "ffc95c", "ffe6a8"], 0.9)
    studio(900, "fff0c0")
    shell, joint = material("48b9c7", 0.3, coat=0.6), material("4b5468", 0.35, metal=0.8)
    face, eye, red = material("10131f", 0.08, coat=1), material("7dfcff", glow=4), material("ff5548", 0.3, coat=0.6)
    box((0, 0, 1.35), (1.9, 1.5, 1.4), shell, 0.36)
    box((0, -0.68, 1.35), (1.5, 0.24, 0.92), face, 0.11)
    for side in (-1, 1):
        ball((side * 0.37, -0.81, 1.45), 0.17, eye, 4, (1, 0.3, 1.2))
        rod((side * 1.0, 0, 1.35), 0.3, 0.22, red, turn=(0, math.pi / 2, 0))
        ball((side * 0.78, 0, 0.16), 0.2, red, 5)  # the shoulder, half in the body
        line([(side * 0.78, 0, 0.16), (side * 1.12, -0.02, 0.1), (side * 1.24, -0.12, -0.2), (side * 1.2, -0.3, -0.58)], 0.1, joint)
        ball((side * 1.2, -0.33, -0.62), 0.23, shell, 5)
        box((side * 0.37, -0.1, -1.12), (0.5, 0.72, 0.3), red, 0.12)
        rod((side * 0.37, 0, -0.9), 0.13, 0.4, joint)
    line([(-0.17, -0.82, 1.14), (0, -0.83, 1.05), (0.17, -0.82, 1.14)], 0.03, eye)
    rod((0, 0, 2.2), 0.035, 0.5, joint)
    ball((0, 0, 2.5), 0.15, material("ff6a4a", glow=2), 4)
    rod((0, 0, 0.55), 0.3, 0.3, joint)
    box((0, 0, -0.15), (1.5, 1.1, 1.2), shell, 0.32)
    box((0, -0.5, -0.1), (0.72, 0.16, 0.46), material("f4f6fa", 0.4), 0.06)
    for i, colour in enumerate(("ff5548", "ffc22e", "4bd07c")):
        ball((-0.2 + i * 0.2, -0.58, -0.1), 0.07, material(colour, 0.25, coat=0.6), 4)
    land(lambda x, y: -1.27 + max(0, y - 2) ** 2 * 0.16, material("ffc452", 0.7), 40, 120)


@scene
def icecream():
    look((0, -10, 1.3), (0, 0, 0.6), 62)
    sky(["5fd9c0", "8eeadb", "d6fff5"], 0.9)
    studio(900, "ffffff")
    wafer = material("e0a050", 0.6)
    rod((0, 0, -0.95), 0.02, 2.3, wafer, 0.82, 0)
    for turn in range(14):  # the lines of the wafer, both ways round
        for way in (-1, 1):
            points = []
            for k in range(13):
                t = k / 12
                a = 2 * math.pi * turn / 14 + way * t * 1.9
                r = 0.03 + 0.8 * t
                points.append((r * math.cos(a), r * math.sin(a), -2.07 + 2.27 * t))
            line(points, 0.022, material("b9762f", 0.6))
    rng = random.Random(6)

    def scoop(at, size, colour):
        m = material(colour, 0.5, soft=0.35)
        verts = ball(at, size, m, 6).data.vertices
        for v in verts:
            x, y, z = v.co
            a = math.atan2(y, x)
            if z < -0.35 * size:  # the rim that has run over
                v.co.x, v.co.y = x * (1.28 + 0.07 * math.sin(7 * a)), y * (1.28 + 0.07 * math.sin(7 * a))
                v.co.z = -0.45 * size + 0.3 * (z + 0.35 * size) + 0.05 * math.sin(5 * a)
            else:
                v.co *= 1 + 0.018 * math.sin(16 * z / size + 3 * math.sin(2 * a)) + 0.01 * math.sin(23 * a + 9 * z)
    scoop((0, 0, 0.62), 0.9, "ff8fb5")
    scoop((0.05, 0, 1.72), 0.76, "fff0c9")
    sauce = material("5a2c18", 0.15, coat=1)
    verts, faces, turns, rows = [], [], 120, 14
    for i in range(turns):
        a = 2 * math.pi * i / turns
        far = 0.95 + 0.2 * math.sin(5 * a) + 0.12 * math.sin(8 * a + 1)
        for k in range(rows + 1):
            b = far * k / rows
            r = 0.83 - 0.06 * (k / rows) ** 8
            verts.append((0.05 + r * math.sin(b) * math.cos(a), r * math.sin(b) * math.sin(a), 1.72 + r * math.cos(b)))
    for i in range(turns):
        for k in range(rows):
            p, q = i * (rows + 1) + k, (i + 1) % turns * (rows + 1) + k
            faces.append((p, p + 1, q + 1, q))
    mesh = bpy.data.meshes.new("sauce")
    mesh.from_pydata(verts, [], faces)
    thing = bpy.data.objects.new("sauce", mesh)
    bpy.context.collection.objects.link(thing)
    finish(thing, sauce)
    ball((0.05, 0, 2.68), 0.23, material("e01030", 0.1, coat=1, soft=0.1), 5)
    line([(0.05, 0, 2.86), (0.12, 0, 3.05), (0.3, 0, 3.2)], 0.018, material("4b8a3a", 0.5))
    colours = [material(c, 0.35) for c in ("ff5f8f", "5fd0ff", "ffd84d", "ffffff")]
    for _ in range(40):
        a, b = rng.uniform(0, 2 * math.pi), rng.uniform(0.3, 0.85)
        out = Vector((math.sin(b) * math.cos(a), math.sin(b) * math.sin(a), math.cos(b)))
        sprinkle(rng, thing, Vector((0.05, 0, 1.72)) + out * 1.2, -out, 0.022, colours)


@scene
def penguin():
    look((0, -8.6, 1.4), (0, 0, 0.75), 62)
    sky(["d9f1ff", "9fd4ff", "4f9cf0"], 0.9)
    studio(850, "cfe6ff")
    coat, belly = material("2a3350", 0.5, coat=0.3), material("fbfbff", 0.6, soft=0.2)
    orange, black, white = material("ff9a2e", 0.4, coat=0.3), material("0d0f18", 0.08, coat=1), material("ffffff", glow=3)
    spun([(0.001, -1.05), (0.75, -1.0), (1.18, -0.5), (1.22, 0.1), (1.05, 0.8), (0.97, 1.3), (0.85, 1.85), (0.45, 2.2), (0.001, 2.28)], coat)
    ball((0, -0.5, -0.08), 0.9, belly, 7, (0.98, 0.87, 1.05))
    for side in (-1, 1):
        ball((side * 0.33, -0.56, 1.42), 0.43, belly, 7, (1, 0.72, 1.08))
        ball((side * 0.36, -0.89, 1.5), 0.13, black, 4, (1, 0.5, 1.2))
        ball((side * 0.36 - 0.045, -0.96, 1.56), 0.04, white, 3)
        ball((side * 0.62, -0.82, 1.18), 0.13, material("ff9fb0", 0.6), 4, (1, 0.35, 0.7))
        ball((side * 1.22, -0.1, 0.2), 0.62, coat, 4, (0.24, 0.6, 1.15)).rotation_euler = (0, side * -0.38, 0)
        ball((side * 0.45, -0.72, -1.02), 0.4, orange, 4, (0.95, 1.15, 0.32))
    ball((0, -0.98, 1.24), 0.2, orange, 4, (1.05, 1.15, 0.62))
    scarf = material("ff4d5e", 0.8)
    ring((0, -0.06, 0.82), 1.02, 0.17, scarf, (0.06, 0, 0)).scale = (1, 1, 0.9)
    ball((0.5, -0.99, 0.8), 0.23, scarf, 5, (1, 0.8, 1))
    box((0.52, -1.2, 0.38), (0.36, 0.13, 0.85), scarf, 0.06, (-0.2, -0.08, 0.3))
    snow, rng = material("f4faff", 0.8, soft=0.2), random.Random(9)
    land(lambda x, y: -1.15 + 0.08 * math.sin(1.3 * x + 1) * math.cos(0.9 * y), snow, 40, 160)
    for _ in range(70):
        ball((rng.uniform(-4, 4), rng.uniform(1.6, 4), rng.uniform(-0.6, 4)), rng.uniform(0.025, 0.06), white, 3)


@scene
def gamepad():
    look((0, -3.7, 9.4), (0, -0.28, 0), 62)
    sky(["ff5a5f", "ff7a6b", "ffb199"], 0.6)
    studio(800, "ffd0e0")
    white, dark, grey = material("f2f2fb", 0.35, coat=0.3), material("23213a", 0.35, coat=0.3), material("3a3758", 0.35, coat=0.4)
    blobs = bpy.data.metaballs.new("body")
    blobs.resolution = blobs.render_resolution = 0.04
    thing = bpy.data.objects.new("body", blobs)
    bpy.context.collection.objects.link(thing)
    places = [(k * 0.35, 0.1, 0, 1.15) for k in range(-4, 5)]
    for side in (-1, 1):
        places += [(side * 1.45, 0.22, 0, 1.4), (side * 1.62, -0.3, -0.04, 1.15), (side * 1.78, -0.8, -0.1, 0.98), (side * 1.9, -1.25, -0.16, 0.86)]
    for x, y, z, r in places:
        part = blobs.elements.new()
        part.co, part.radius = (x, y, z), r
    thing.scale = (1, 1, 0.55)
    bpy.ops.object.select_all(action="DESELECT")
    thing.select_set(True)
    bpy.context.view_layer.objects.active = thing
    bpy.ops.object.convert(target="MESH")
    body = finish(bpy.context.object, white)

    def top(x, y):
        return surface(body, (x, y, 5), (0, 0, -1))

    def on(x, y, size, high, m, sunk=0.03):
        at, normal = top(x, y)
        return rod(at + normal * (high / 2 - sunk), size, high, m, round_=min(0.04, high / 3), turn=facing(normal))
    for x in (-0.72, 0.72):
        at, normal = top(x, -0.36)
        for size, far, high, m in ((0.37, 0.0, 0.09, grey), (0.14, 0.12, 0.3, dark), (0.27, 0.27, 0.1, dark)):
            rod(at + normal * far, size, high, m, round_=0.04, turn=facing(normal))
        ring(at + normal * 0.31, 0.2, 0.035, grey, facing(normal))
    at, normal = top(-1.42, 0.3)
    on(-1.42, 0.3, 0.42, 0.05, grey, 0.02)
    for size in ((0.62, 0.2, 0.16), (0.2, 0.62, 0.16)):
        box(at + normal * 0.08, size, dark, 0.045, facing(normal))
    for (dx, dy), colour in zip(((0, 0.26), (0.26, 0), (0, -0.26), (-0.26, 0)), ("ffc21f", "ff3344", "2fc86a", "2f8bff")):
        on(1.42 + dx, 0.3 + dy, 0.125, 0.14, material(colour, 0.25, coat=1))
    for x in (-0.3, 0.3):
        on(x, 0.22, 0.075, 0.07, dark)
    on(0, 0.42, 0.16, 0.07, material("8a7bff", 0.25, glow=1.5))
    for side in (-1, 1):  # half in the body, and so a part of it
        y = surface(body, (side * 1.4, 5, 0), (0, -1, 0))[0].y
        box((side * 1.4, y - 0.02, 0.02), (0.95, 0.3, 0.3), dark, 0.13, (0, 0, side * -0.1))
    low = min((body.matrix_world @ v.co).z for v in body.data.vertices)
    land(lambda x, y: low, material("ff6f6b", 0.7), 40, 2)


@scene
def orb():
    look((0, -8, 1.3), (0, 0, 0.75), 62)
    sky(["ff8fb1", "ffc3a0", "a0d8ff", "6aa8ff"], 1.0)
    light((-4, -4, 6), 900, "ffffff", 2)
    light((4, 3, 3), 900, "ffb0e0", 3)
    ball((0, 0, 0.85), 1.35, material("ffffff", 0.0, glass=1, ior=1.3, film=450), 6)
    inner = blend(["ff3f8e", "ff8a5a", "ffd75a"], 0.6, rough=0.3, coat=1)
    points = [((0.55 + 0.17 * math.cos(3 * t)) * math.cos(2 * t), (0.55 + 0.17 * math.cos(3 * t)) * math.sin(2 * t), 0.85 + 0.32 * math.sin(3 * t))
              for t in (2 * math.pi * i / 90 for i in range(90))]
    line(points, 0.13, inner, True)
    for x, y, z, r, c in ((-1.9, 1.1, 0.0, 0.5, "7ad7ff"), (1.95, 0.7, -0.1, 0.4, "ffd75a"), (1.35, -1.5, -0.24, 0.26, "ff6fae"), (-1.35, -1.6, -0.3, 0.2, "9a7bff")):
        ball((x, y, z), r, material(c, 0.15, coat=1), 5)
    land(lambda x, y: -0.5, material("ffd3dc", 0.15), 50, 2)


@scene
def rocket():
    look((-1.5, -9, 1.0), (0, 0, 0.2), 60)
    sky(["ff9a62", "c8508f", "4a2a8c", "1b1450"], 0.6, stars=True)
    studio(900, "8fa8ff")
    white, red, glass = material("f7f5ff", 0.3, coat=0.5), material("ff4a55", 0.3, coat=0.6), material("59c8ff", 0.05, coat=1, glow=0.4)
    before = set(bpy.data.objects)
    spun([(0.001, -1.1), (0.52, -1.1), (0.68, -0.7), (0.78, 0.0), (0.7, 0.75), (0.5, 1.25)], white)
    spun([(0.52, 1.22), (0.3, 1.62), (0.1, 1.9), (0.001, 1.97)], red)
    ring((0, -0.72, 0.35), 0.3, 0.075, material("ffc44d", 0.3, metal=0.8), (math.pi / 2, 0, 0))
    ball((0, -0.66, 0.35), 0.29, glass, 4, (1, 0.35, 1))
    rod((0, 0, -1.2), 0.4, 0.25, material("4a4668", 0.4, metal=0.6), 0.34)
    for i in range(3):
        a = -math.pi / 2 + 2 * math.pi * i / 3 + 0.52
        ball((0.78 * math.cos(a), 0.78 * math.sin(a), -0.95), 0.5, red, 4, (0.85, 0.16, 1.15)).rotation_euler = (0, 0.35, a)
    for z, size, colour, glow in ((-1.62, 0.36, "ffd14d", 5), (-2.0, 0.27, "ff9a3c", 5), (-2.35, 0.16, "ff5a3c", 5)):
        ball((0, 0, z), size, material(colour, glow=glow), 4, (1, 1, 1.5))
    root = bpy.data.objects.new("root", None)
    bpy.context.collection.objects.link(root)
    for thing in set(bpy.data.objects) - before - {root}:
        thing.parent = root
    root.rotation_euler, root.location = (0, 0.5, 0), (0.15, 0, 0.35)
    cloud, rng = material("ffd9e4", 0.9, soft=0.3), random.Random(8)
    for _ in range(38):
        ball((rng.uniform(-4, 3.5), rng.uniform(-0.3, 1.5), rng.uniform(-3.1, -2.45)), rng.uniform(0.4, 0.8), cloud, 4)


@scene
def cat():
    look((0, -8.2, 1.3), (0, 0, 0.95), 62)
    sky(["2f6bff", "5b9bff", "a9d4ff"], 0.8)
    studio(850, "dbe8ff")
    fur, dark, pink = material("3a3550", 0.75, soft=0.05), material("15121f", 0.1, coat=1), material("ff9ab5", 0.5, soft=0.2)
    gold, white = material("ffd23f", 0.08, coat=1, glow=0.25), material("ffffff", glow=3)
    ball((0, 0, 1.15), 1.2, fur, 5, (1.1, 0.92, 0.95))
    ball((0, 0.2, -0.65), 1.15, fur, 5, (1, 0.85, 1))
    for side in (-1, 1):
        for size, at, m in ((1.0, 0.0, fur), (0.62, -0.13, pink)):
            ear = rod((side * 0.78, -0.02 + at, 2.15 - (1 - size) * 0.2), 0.5 * size, 0.95 * size, m, 0.03, 0.06, (0.1, side * 0.3, 0), 48)
            ear.scale = (1, 0.5 if m is fur else 0.35, 1)
        ball((side * 0.48, -0.93, 1.28), 0.29, gold, 5, (1, 0.5, 1.05))
        ball((side * 0.47, -1.05, 1.28), 0.19, dark, 4, (0.72, 0.4, 1.15))
        ball((side * 0.47 - 0.07, -1.14, 1.4), 0.05, white, 3)
        ball((side * 0.15, -1.05, 0.83), 0.19, material("544d70", 0.75), 4, (1, 0.6, 0.78))
        for k in (-1, 0, 1):
            line([(side * 0.3, -1.12, 0.84 + k * 0.05), (side * 0.85, -1.15, 0.86 + k * 0.13), (side * 1.45, -0.95, 0.84 + k * 0.24)], 0.012, white)
        ball((side * 0.45, -0.85, -1.1), 0.36, fur, 4, (1, 1, 0.8))
    ball((0, -1.15, 0.98), 0.09, pink, 4, (1.25, 0.7, 0.85))
    ring((0, -0.05, 0.12), 0.86, 0.09, material("ff4a5e", 0.35, coat=0.4), (0.12, 0, 0))
    ball((0, -0.98, -0.02), 0.17, material("ffc93f", 0.2, metal=0.9), 5)


def prepare(size, samples):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    s.cycles.device, s.cycles.samples, s.cycles.use_denoising = "CPU", samples, True
    s.cycles.max_bounces, s.cycles.transmission_bounces, s.cycles.sample_clamp_indirect = 10, 10, 4
    s.render.resolution_x = s.render.resolution_y = size
    s.render.image_settings.file_format, s.render.image_settings.color_mode = "PNG", "RGB"
    s.view_settings.view_transform = "Khronos PBR Neutral"  # leaves colours as they are


def main():
    words = sys.argv[sys.argv.index("--") + 1:]
    options = dict(w[2:].split("=", 1) for w in words if w.startswith("--"))
    folder, *names = [w for w in words if not w.startswith("--")]
    for name in names or SCENES:
        prepare(int(options.get("size", 512)), int(options.get("samples", 96)))
        SCENES[name]()
        bpy.context.scene.render.filepath = str(Path(folder).resolve() / f"{name}.png")
        bpy.ops.render.render(write_still=True)


main()
