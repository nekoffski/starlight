"""Rebuild the original Starlight trail marker fixture with Blender 4.5 LTS."""

import math
from pathlib import Path

import bpy


def face_color(x, y):
    navy = (0.12, 0.24, 0.32)
    if not (9 <= x <= 118 and 8 <= y <= 55):
        return navy

    arrowhead = 32 <= y <= 50 and abs(x - 40) <= 50 - y
    stem = 14 <= y <= 32 and abs(x - 40) <= 6
    bars = 76 <= x <= 108 and (17 <= y <= 21 or 27 <= y <= 31)
    if arrowhead or stem or bars:
        return navy
    if 76 <= x <= 108 and 37 <= y <= 48:
        return (0.94, 0.43, 0.12)
    return (0.78, 0.86, 0.79)


def paint_material():
    width, height = 128, 64
    image = bpy.data.images.new("trail_marker_face", width, height, alpha=False)
    pixels = [
        channel
        for y in range(height)
        for x in range(width)
        for channel in (*face_color(x, y), 1.0)
    ]
    image.pixels.foreach_set(pixels)
    image.file_format = "PNG"
    image.pack()

    material = bpy.data.materials.new("Painted marker")
    material.use_nodes = True
    material.use_backface_culling = True
    tree = material.node_tree
    surface = tree.nodes["Principled BSDF"]
    surface.inputs["Roughness"].default_value = 0.78
    texture = tree.nodes.new("ShaderNodeTexImage")
    texture.image = image
    tree.links.new(texture.outputs["Color"], surface.inputs["Base Color"])
    return material


def box(name, size, position, parent, material):
    bpy.ops.mesh.primitive_cube_add(size=1)
    obj = bpy.context.object
    obj.name = name
    obj.data.name = name
    obj.parent = parent
    obj.location = position
    for vertex in obj.data.vertices:
        for axis, length in enumerate(size):
            vertex.co[axis] *= length
    obj.data.update()
    obj.data.materials.append(material)
    return obj


def create_marker():
    scene = bpy.context.scene
    root = bpy.data.objects.new("Trail marker", None)
    scene.collection.objects.link(root)
    root.location.z = 0.12
    root.rotation_euler.z = math.radians(8)

    width, height = 1.44, 0.94
    housing = box(
        "Housing", (width, 0.62, height), (0, 0, 0.71), root, paint_material()
    )
    mesh = housing.data
    for face in mesh.polygons:
        for loop_index in face.loop_indices:
            vertex = mesh.vertices[mesh.loops[loop_index].vertex_index]
            # The label faces Blender -Y, which exports as glTF +Z.
            uv = (vertex.co.x / width + 0.5, vertex.co.z / height + 0.5)
            mesh.uv_layers.active.data[loop_index].uv = (
                uv if face.normal.y < -0.5 else (0.03, 0.03)
            )

    foot_material = bpy.data.materials.new("Mounting feet")
    foot_material.use_nodes = True
    foot_material.use_backface_culling = True
    surface = foot_material.node_tree.nodes["Principled BSDF"]
    surface.inputs["Base Color"].default_value = (0.14, 0.23, 0.34, 1.0)
    surface.inputs["Metallic"].default_value = 0.30
    surface.inputs["Roughness"].default_value = 0.57
    foot = box("Left foot", (0.35, 0.92, 0.25), (-0.46, 0, 0.125), root, foot_material)
    foot.data.name = "Mounting foot"
    foot.data.uv_layers.remove(foot.data.uv_layers.active)
    other = foot.copy()
    other.name = "Right foot"
    other.location.x = 0.46
    scene.collection.objects.link(other)


def main():
    import addon_utils

    bpy.ops.wm.read_factory_settings(use_empty=True)
    addon_utils.enable("io_scene_gltf2", default_set=False)
    create_marker()
    directory = Path(__file__).resolve().parent
    for extension, export_format in (("glb", "GLB"), ("gltf", "GLTF_SEPARATE")):
        bpy.ops.export_scene.gltf(
            filepath=str(directory / f"trail_marker.{extension}"),
            export_format=export_format,
            export_copyright="Starlight contributors (MIT)",
            export_animations=False,
            export_morph=False,
            export_skins=False,
        )


if __name__ == "__main__":
    main()
