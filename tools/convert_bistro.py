# Blender 3.1 script: Bistro Exterior OBJ -> two glTF test scenes for CLR-50.
#   bistro_flat.gltf   - every OBJ group is a root (multi-root traversal)
#   bistro_rooted.gltf - every group under one empty root (sibling append)
# The OBJ's textures (..\BuildingTextures, ..\OtherTextures, ..\PropTextures,
# next to Exterior\) are not in the repo; any missing image is pointed at one
# white placeholder so main.cpp has a texture to bind.
# shortcut: only base color is exported, since the renderer samples nothing
# else; drop the strip below once normal/spec/alpha maps have a consumer.
#
# Run: blender --background --factory-startup --python tools/convert_bistro.py
import os

import bpy
from mathutils import Matrix

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "assets", "scenes", "bistro", "Exterior", "exterior.obj")
OUT = os.path.join(ROOT, "assets", "scenes", "bistro", "glTF")
os.makedirs(OUT, exist_ok=True)

bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete()

bpy.ops.import_scene.obj(filepath=SRC, use_split_objects=True,
                         use_split_groups=True)

placeholder = os.path.join(OUT, "placeholder_white.png")
img = bpy.data.images.new("placeholder_white", 4, 4)
img.pixels = [1.0] * (4 * 4 * 4)
img.filepath_raw = placeholder
img.file_format = "PNG"
img.save()
for image in bpy.data.images:
    if image is not img and not os.path.isfile(bpy.path.abspath(image.filepath)):
        image.filepath = placeholder
        image.reload()

for mat in bpy.data.materials:
    if not mat.use_nodes:
        continue
    for node in mat.node_tree.nodes:
        if node.type != "BSDF_PRINCIPLED":
            continue
        for socket in node.inputs:
            if socket.name != "Base Color":
                for link in list(socket.links):
                    mat.node_tree.links.remove(link)


def export(name):
    bpy.ops.export_scene.gltf(filepath=os.path.join(OUT, name),
                              export_format="GLTF_SEPARATE")


meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
print(f"convert_bistro: {len(meshes)} mesh objects")

# The OBJ is in centimeters; Caldera's unit is 1 m. Baked into the vertices
# so node transforms keep only the axis rotation.
to_meters = Matrix.Scale(0.01, 4)
for mesh in {o.data for o in meshes}:
    mesh.transform(to_meters)
for o in meshes:
    o.location *= 0.01
export("bistro_flat.gltf")

root = bpy.data.objects.new("bistro_root", None)
bpy.context.scene.collection.objects.link(root)
for o in meshes:
    o.parent = root  # root sits at the origin with identity, so no reparent offset
export("bistro_rooted.gltf")
