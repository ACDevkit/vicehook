"""Blender side of tools/previews.py: renders each glTF model it is given to a 400 x 225 PNG. Not run by hand.

    blender -b --factory-startup -P tools/previews_blender.py -- LIST.tsv

LIST.tsv: one line per model, "<model .glb>\t<picture .png>"; several models joined by "|" go in one picture (a weapon:
its frame and a part of each kind, which sit in place on it). A third column "x,y,z" looks from that direction (the
default is a three-quarter view from the front left, a little above). A model that fails to import or has no mesh is skipped
and named on standard output ("skip <glb>: <why>"); every picture written is named too ("done <png>").
"""
import math
import sys

import bpy
from mathutils import Vector


def setup_scene():
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE"
    scene.display.shading.show_shadows = False
    scene.render.resolution_x, scene.render.resolution_y = 400, 225
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = False
    scene.render.image_settings.file_format = "PNG"
    scene.display.shading.background_type = "VIEWPORT"
    scene.display.shading.background_color = (0.09, 0.09, 0.11)
    cam_data = bpy.data.cameras.new("cam")
    cam_data.lens = 50
    cam = bpy.data.objects.new("cam", cam_data)
    scene.collection.objects.link(cam)
    scene.camera = cam
    return scene, cam


def clear_models(keep):
    for ob in list(bpy.data.objects):
        if ob not in keep:
            bpy.data.objects.remove(ob, do_unlink=True)
    for coll in (bpy.data.meshes, bpy.data.materials, bpy.data.images, bpy.data.armatures):
        for block in list(coll):
            if block.users == 0:
                coll.remove(block)


def frame(cam, meshes, direction=Vector((-0.6, -1.0, 0.55))):
    # the vertices themselves, not the bound boxes: a skinned part's box can be far larger than its mesh
    pts = [ob.matrix_world @ v.co for ob in meshes for v in ob.data.vertices]
    # 1st to 99th percentile on each axis: a few stray vertices (a part parked far off) mustn't shrink the model
    def band(axis):
        vals = sorted(p[axis] for p in pts)
        return vals[len(vals) // 100], vals[-1 - len(vals) // 100]
    (x0, x1), (y0, y1), (z0, z1) = band(0), band(1), band(2)
    lo, hi = Vector((x0, y0, z0)), Vector((x1, y1, z1))
    centre, radius = (lo + hi) / 2, max((hi - lo).length / 2, 0.01)
    # three-quarter view from the front left and a little above; far enough for the sphere around the model to fit
    # the narrower (vertical) field of view
    fov = 2 * math.atan(cam.data.sensor_width / 2 / cam.data.lens) * 225 / 400
    dist = radius / math.tan(fov / 2) * 1.1
    direction = direction.normalized()
    cam.location = centre + direction * dist
    cam.rotation_euler = (-direction).to_track_quat("-Z", "Y").to_euler()
    cam.data.clip_start, cam.data.clip_end = dist / 100, dist * 4


def main(listing):
    scene, cam = setup_scene()
    keep = {cam}
    for line in open(listing, encoding="utf-8"):
        glbs, png, *view = line.rstrip("\n").split("\t")
        glb = glbs.split("|")[0]
        clear_models(keep)
        try:
            for one in glbs.split("|"):
                bpy.ops.import_scene.gltf(filepath=one)
        except Exception as e:  # a model this importer can't read: named, not fatal
            print(f"skip {glb}: {e}".replace("\n", " "), flush=True)
            continue
        # the model's own parts are named after its entry (dzy.zft_0_skinned); other meshes in the file (a Cube or an
        # Icosphere as big as a car beside a small drone) are left out of the picture
        stems = tuple(g.replace("\\", "/").rsplit("/", 1)[-1][:-len(".glb")] for g in glbs.split("|"))
        meshes = [ob for ob in bpy.data.objects if ob.type == "MESH"]
        own = [ob for ob in meshes if ob.name.startswith(stems)]
        if own:
            for ob in meshes:
                if ob not in own:
                    bpy.data.objects.remove(ob, do_unlink=True)
            meshes = own
        if not meshes:
            print(f"skip {glb}: no mesh", flush=True)
            continue
        frame(cam, meshes, *([Vector(float(v) for v in view[0].split(","))] if view else []))
        scene.render.filepath = png
        bpy.ops.render.render(write_still=True)
        print(f"done {png}", flush=True)


main(sys.argv[sys.argv.index("--") + 1])
