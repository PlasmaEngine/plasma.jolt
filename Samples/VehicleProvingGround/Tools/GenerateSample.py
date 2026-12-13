"""Generates the Vehicle Proving Ground sample project and the package's template car prefab.

Usage: python Tools/GenerateSample.py <sdk root> [--project <dir>] [--no-template]

  sdk root       the engine checkout whose Data/Base the sample uses (meshes, prototype materials)
  --project      where the project is written; the sample folder this script lives in by default
  --no-template  leave the package's Assets/Prefabs/Vehicles template alone

Writes, under the project:
  plProject, RuntimeConfigs/*, Editor/*        the project files, with plasma.jolt, plasma.cameras, plasma.angelscript and
                                              plasma.gameui
  Surfaces/Asphalt|Grass|Ice.plSurfaceAsset   friction 1.0, 0.6 and 0.05
  Meshes/*Wheel.plMeshAsset                   cylinder primitives along the wheel axle
  Prefabs/Car|Bike|Tank|Jeep|DriftCar|Truck.plPrefab   the vehicles, each with a Driver child (player input) and a chase camera
  UI/VehicleMenu.plUiDocumentAsset            the menu that picks the vehicle
  Scripts/VehicleSelect.as + .plAngelScriptAsset   spawns the vehicle picked in the menu (or with 1 to 6) and deletes the last one
  Scenes/ProvingGround.plScene                the test track, with no vehicle in it: the script spawns the one you drive

and, in the package, Assets/Prefabs/Vehicles/JoltCar.plPrefab with its wheel mesh.

The files are written the way hand-authored assets are: an empty Types block and a hash taken from the content. Asset
GUIDs are fixed, so references stay valid when the sample is generated again. The editor transforms each file once; to
edit one in the editor, open and save it there first (it then becomes a normal document).
"""

import argparse
import hashlib
import math
import re
import struct
import uuid
from pathlib import Path

SAMPLE = Path(__file__).resolve().parent.parent
PACKAGE = SAMPLE.parent.parent

# the versions of the other packages the project lists; plasma.jolt's comes from its manifest
CAMERAS_VERSION = "1.2.0"
ANGELSCRIPT_VERSION = "1.4.0"
GAMEUI_VERSION = "1.6.0"

NAMESPACE = uuid.UUID("2c7d40a6-5a8e-4f61-9b1e-0f7a3c9d5e21")

# the document root of every editor document has this id
DOCUMENT_ROOT_ID = "u4{18096612296587978288,6449934965513159559}"

# the template scene's ids that this generator changes
TEMPLATE_SCENE_ID = "u4{14841776606954812814,5457590759842316574}"
TEMPLATE_HASH = "u4 %Hash{16167880805885724146}"

# the start pad: the vehicle you pick appears in its middle, facing +X
START = (0.0, 0.0, 0.0)

# GUIDs of the assets this script writes
ASPHALT = "surface:asphalt"
GRASS = "surface:grass"
ICE = "surface:ice"
CAR_WHEEL_MESH = "mesh:car wheel"
TRUCK_WHEEL_MESH = "mesh:truck wheel"
JEEP_WHEEL_MESH = "mesh:jeep wheel"
BIKE_WHEEL_MESH = "mesh:bike wheel"
TANK_WHEEL_MESH = "mesh:tank wheel"
CAR_PREFAB = "prefab:car"
TRUCK_PREFAB = "prefab:truck"
JEEP_PREFAB = "prefab:jeep"
DRIFT_PREFAB = "prefab:drift car"
BIKE_PREFAB = "prefab:bike"
TANK_PREFAB = "prefab:tank"
SELECT_SCRIPT = "script:vehicle select"
VEHICLE_MENU = "ui:vehicle menu"

# The vehicles in menu and key order (1 to 6), each with its prefab, its file name and the label of its menu button.
DRIVABLE = (
    ("car", CAR_PREFAB, "Car", "Car"),
    ("bike", BIKE_PREFAB, "Bike", "Motorcycle"),
    ("tank", TANK_PREFAB, "Tank", "Tank"),
    ("jeep", JEEP_PREFAB, "Jeep", "Jeep"),
    ("drift", DRIFT_PREFAB, "DriftCar", "Drift car"),
    ("truck", TRUCK_PREFAB, "Truck", "Truck"),
)

# The global key of the vehicle you drive: the script finds it with this.
DRIVEN_KEY = "DrivenVehicle"
SCENE = "scene:proving ground"
TEMPLATE_PREFAB = "template:jolt car"
TEMPLATE_WHEEL_MESH = "template:jolt car wheel"


# ----------------------------------------------------------------------------------------------------------------------
# DDL values


def guid(name: str) -> uuid.UUID:
    return uuid.uuid5(NAMESPACE, name)


def u4(value) -> str:
    """value: a uuid or a name for guid()."""
    g = value if isinstance(value, uuid.UUID) else guid(value)
    b = g.fields[0] | (g.fields[1] << 32) | (g.fields[2] << 48)
    a = int.from_bytes(g.bytes[8:], "little")
    return f"u4{{{a},{b}}}"


def guid_from_u4(a: int, b: int) -> uuid.UUID:
    tail = a.to_bytes(8, "little")
    return uuid.UUID(fields=(b & 0xFFFFFFFF, (b >> 32) & 0xFFFF, (b >> 48) & 0xFFFF, tail[0], tail[1], int.from_bytes(tail[2:], "big")))


def ref(value) -> str:
    g = value if isinstance(value, uuid.UUID) else guid(value)
    return "{ " + str(g) + " }"


def f32(value: float) -> str:
    if value == 0.0:
        return "0"
    return "0x" + struct.pack("<f", value).hex().upper()


def f64(value: float) -> str:
    if value == 0.0:
        return "0"
    return "0x" + struct.pack("<d", value).hex().upper()


def vec(values) -> str:
    return "f{" + ",".join(f32(v) for v in values) + "}"


def text(value: str) -> str:
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t") + '"'


def yaw(degrees: float):
    half = math.radians(degrees) * 0.5
    return (0.0, 0.0, math.sin(half), math.cos(half))


def quat_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def axis_angle(axis, degrees: float):
    half = math.radians(degrees) * 0.5
    s = math.sin(half)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(half))


def content_hash(value: str) -> int:
    digest = hashlib.sha256(value.encode("utf-8")).digest()
    return (int.from_bytes(digest[:8], "little") | 1) & 0xFFFFFFFFFFFFFFFF


def var_array(name: str, items, indent: str = "\t\t") -> str:
    if not items:
        return f"{indent}VarArray %{name}{{}}\n"
    body = "".join(f"{indent}\t{i}\n" for i in items)
    return f"{indent}VarArray %{name}\n{indent}{{\n{body}{indent}}}\n"


def write(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8", newline="\n")


def document_guid(path: Path) -> uuid.UUID:
    match = re.search(r"Uuid %DocumentID\{u4\{(\d+),(\d+)\}\}", path.read_text(encoding="utf-8"))
    assert match, f"{path} has no document id"
    return guid_from_u4(int(match.group(1)), int(match.group(2)))


def package_version(package: Path) -> str:
    manifest = (package / "Package.plPackage").read_text(encoding="utf-8")
    return re.search(r'string %Version\{"([^"]+)"\}', manifest).group(1)


# ----------------------------------------------------------------------------------------------------------------------
# Documents


def obj(obj_id: str, type_name: str, version: int, properties: str, name: str = None) -> str:
    named = f'\ts %n{{"{name}"}}\n' if name else ""
    return f"o\n{{\n\tUuid %id{{{obj_id}}}\n\ts %t{{\"{type_name}\"}}\n\tu3 %v{{{version}}}\n{named}\tp\n\t{{\n{properties}\t}}\n}}\n"


def header(asset_type: str, doc_id: str, references, body: str, meta_id: str = None, dependencies=(), extra: str = "") -> str:
    """A HeaderV2 block. references: asset GUID strings the document uses. body: the rest of the document, for the hash."""
    refs = sorted(set(references))
    props = f'\t\ts %AssetType{{"{asset_type}"}}\n'
    props += var_array("Dependencies", [f"s{{{text(d)}}}" for d in dependencies])
    props += f"\t\tUuid %DocumentID{{{doc_id}}}\n"
    props += f"\t\tu4 %Hash{{{content_hash(asset_type + doc_id + body)}}}\n"
    props += var_array("MetaInfo", [f"Uuid{{{meta_id}}}"] if meta_id else [])
    props += "\t\tVarArray %Outputs{}\n"
    props += var_array("PackageDeps", [f"s{{{text(r)}}}" for r in refs])
    props += var_array("References", [f"s{{{text(r)}}}" for r in refs + list(dependencies)])
    return "HeaderV2\n{\n" + extra + obj(doc_id, "plAssetDocumentInfo", 2, props, name="Header") + "}\n"


def simple_document(asset_type: str, doc_name: str, root_type: str, root_version: int, properties: str, references=(), dependencies=(), extra_objects: str = "", children_ids=None) -> str:
    doc_id = u4(doc_name)
    root_id = u4(doc_name + "/properties")
    objects = extra_objects + obj(root_id, root_type, root_version, properties)
    objects += obj(DOCUMENT_ROOT_ID, "plDocumentRoot", 1, var_array("Children", [f"Uuid{{{c}}}" for c in (children_ids or [root_id])]), name="ObjectTree")
    body = "Objects\n{\n" + objects + "}\nTypes\n{\n}\n"
    return header(asset_type, doc_id, references, body, dependencies=dependencies) + body


def surface_asset(name: str, friction: float, restitution: float = 0.1) -> str:
    props = '\t\ts %BaseSurface{""}\n'
    props += f"\t\tf %DynamicFriction{{{f32(friction)}}}\n"
    props += "\t\ti1 %GroundType{-1}\n"
    props += "\t\tVarArray %Interactions{}\n"
    props += '\t\ts %OnCollideInteraction{""}\n'
    props += f"\t\tf %Restitution{{{f32(restitution)}}}\n"
    props += '\t\ts %RollReaction{""}\n'
    props += '\t\ts %SlideReaction{""}\n'
    props += f"\t\tf %SoundObstruction{{{f32(0.5)}}}\n"
    props += f"\t\tf %StaticFriction{{{f32(friction)}}}\n"
    return simple_document("Surface", name, "plSurfaceResourceDescriptor", 2, props)


def wheel_mesh_asset(name: str, radius: float, width: float, material: uuid.UUID) -> str:
    """A cylinder whose axis is the wheel axle (+Y). The primitive is built along its Z axis, which RightDir +Z maps to +Y."""
    slot_id = u4(name + "/slot")
    slot = obj(slot_id, "plMaterialResourceSlot", 1, '\t\ts %Label{"Default"}\n' + f"\t\ts %Resource{{{text(ref(material))}}}\n")
    props = f"\t\tAngle %Angle{{f{{{f32(2.0 * math.pi)}}}}}\n"
    props += "\t\tb %Cap{1}\n\t\tb %Cap2{1}\n\t\tu2 %Detail{24}\n\t\tu2 %Detail2{1}\n\t\tb %FlipForwardDir{0}\n"
    props += f"\t\tf %Height{{{f32(width)}}}\n"
    props += '\t\ts %ImportTransform{"plMeshImportTransform::Custom"}\n'
    props += var_array("Materials", [f"Uuid{{{slot_id}}}"])
    props += '\t\ts %MeshFile{""}\n'
    props += '\t\ts %PrimitiveType{"plMeshPrimitive::Cylinder"}\n'
    props += f"\t\tf %Radius{{{f32(radius)}}}\n\t\tf %Radius2{{{f32(radius)}}}\n"
    props += "\t\tb %RecalculateNormals{0}\n\t\tb %RecalculateTangents{1}\n"
    props += '\t\ts %RightDir{"plBasisAxis::PositiveZ"}\n'
    props += f"\t\tf %UniformScaling{{{f32(1.0)}}}\n"
    props += '\t\ts %UpDir{"plBasisAxis::PositiveY"}\n'
    props += "\t\tb %VirtualGeometry{0}\n"
    return simple_document("Mesh", name, "plMeshAssetProperties", 9, props, references=[ref(material)], extra_objects=slot)


# ----------------------------------------------------------------------------------------------------------------------
# Scene objects


class Objects:
    """Collects game objects and their components for a scene or prefab document."""

    def __init__(self, seed: str):
        self.seed = seed
        self.text = ""
        self.references = set()

    def id(self, name: str) -> str:
        return u4(f"{self.seed}/{name}")

    def game_object(self, path: str, name: str, position=(0, 0, 0), rotation=(0, 0, 0, 1), scale=(1, 1, 1), components=(), children=(), global_key: str = "", tags=("CastShadow",)) -> str:
        obj_id = self.id(path)
        props = "\t\tb %Active{1}\n"
        props += var_array("Children", [f"Uuid{{{c}}}" for c in children])
        props += var_array("Components", [f"Uuid{{{c}}}" for c in components])
        props += f"\t\ts %GlobalKey{{{text(global_key)}}}\n"
        props += f"\t\tVec3 %LocalPosition{{{vec(position)}}}\n"
        props += f"\t\tQuat %LocalRotation{{{vec(rotation)}}}\n"
        props += f"\t\tVec3 %LocalScaling{{{vec(scale)}}}\n"
        props += f"\t\tf %LocalUniformScaling{{{f32(1.0)}}}\n"
        props += '\t\ts %Mode{"plObjectMode::Automatic"}\n'
        props += f"\t\ts %Name{{{text(name)}}}\n"
        props += var_array("Tags", [f"s{{{text(t)}}}" for t in tags])
        self.text += obj(obj_id, "plGameObject", 1, props)
        return obj_id

    def component(self, path: str, type_name: str, version: int, properties: str = "") -> str:
        comp_id = self.id(path)
        self.text += obj(comp_id, type_name, version, "\t\tb %Active{1}\n" + properties)
        return comp_id

    def plain(self, path: str, type_name: str, version: int, properties: str = "") -> str:
        """An object that is not a component, such as a camera modifier in a component's list."""
        plain_id = self.id(path)
        self.text += obj(plain_id, type_name, version, properties)
        return plain_id

    def asset(self, value) -> str:
        r = ref(value)
        self.references.add(r)
        return text(r)

    def mesh(self, path: str, mesh, material, shadow: bool = True) -> str:
        props = f"\t\tColor %Color{{{vec((1, 1, 1, 1))}}}\n"
        props += var_array("Materials", [f"s{{{self.asset(material)}}}"])
        props += f"\t\ts %Mesh{{{self.asset(mesh)}}}\n"
        props += f'\t\ts %ShadowCastMode{{"plShadowCastMode::{"Normal" if shadow else "None"}"}}\n'
        return self.component(path, "plMeshComponent", 3, props)

    def box_shape(self, path: str, half_extents) -> str:
        return self.component(path, "plJoltShapeBoxComponent", 1, f"\t\tVec3 %HalfExtents{{{vec(half_extents)}}}\n")

    def static_actor(self, path: str, surface=None) -> str:
        props = f"\t\ts %Surface{{{self.asset(surface)}}}\n" if surface is not None else ""
        return self.component(path, "plJoltStaticActorComponent", 1, props)


class Base:
    """Assets of the engine's Data/Base that the sample uses."""

    def __init__(self, sdk: Path):
        data = sdk / "Data/Base"
        self.box = document_guid(data / "Meshes/Box.plMeshAsset")
        self.sphere = document_guid(data / "Meshes/Sphere.plMeshAsset")
        materials = data / "Materials/Prototyping"
        self.black = document_guid(materials / "PrototypeBlack.plMaterialAsset")
        self.grey = document_guid(materials / "PrototypeGrey.plMaterialAsset")
        self.red = document_guid(materials / "PrototypeRed.plMaterialAsset")
        self.orange = document_guid(materials / "PrototypeOrange.plMaterialAsset")
        self.yellow = document_guid(materials / "PrototypeYellow.plMaterialAsset")
        self.blue = document_guid(materials / "PrototypeBlue.plMaterialAsset")
        self.green = document_guid(materials / "PrototypeGreen.plMaterialAsset")
        self.white = document_guid(materials / "PrototypeWhite.plMaterialAsset")
        self.default = document_guid(materials / "PrototypeDefault.plMaterialAsset")


def slab(o: Objects, path: str, name: str, base: Base, position, half_extents, material, rotation=(0, 0, 0, 1), surface=None, collision: bool = True) -> str:
    """A box of level geometry: a static actor with a box shape, and a box mesh on a scaled child for the look."""
    visual = o.game_object(f"{path}/visual", "Visual", scale=tuple(2.0 * h for h in half_extents), components=[o.mesh(f"{path}/visual/mesh", base.box, material)])
    components = [o.static_actor(f"{path}/actor", surface), o.box_shape(f"{path}/shape", half_extents)] if collision else []
    return o.game_object(path, name, position, rotation, components=components, children=[visual])


# ----------------------------------------------------------------------------------------------------------------------
# Vehicles


class VehicleDesc:
    def __init__(self, kind: str):
        self.kind = kind
        self.name = kind.capitalize()
        self.component = "plJoltWheeledVehicleComponent"
        self.mass = 1300.0
        self.center_of_mass_z = None  # the wheel height when None
        self.body_half = (2.1, 0.9, 0.3)
        self.body_z = 0.05
        self.cabin_half = (1.0, 0.8, 0.3)
        self.cabin_pos = (-0.3, 0.0, 0.62)
        self.body_material = None
        self.cabin_material = None
        self.wheel_x = 1.35
        self.wheel_y = 0.82
        self.wheel_z = -0.3
        self.wheel_radius = 0.36
        self.wheel_width = 0.24
        self.wheel_mesh = CAR_WHEEL_MESH
        self.max_steer = 32.0
        self.front_driven = True
        self.rear_driven = True
        self.brake = 1500.0
        self.handbrake = 4000.0
        self.suspension = (0.3, 0.5, 1.6, 0.5)  # min, max, frequency, damping
        self.max_torque = 500.0
        self.max_rpm = 6000.0
        self.differential = 3.42
        self.anti_roll = 1500.0
        self.front_lateral_grip = 1.0
        self.rear_lateral_grip = 1.0
        self.wheels_per_side = 2  # 1: a motorcycle, on the centre line
        self.vehicle_props = ""  # more properties of the vehicle component
        self.extras = []  # visual-only boxes: (name, position, half extents, material)
        self.camera_distance = 6.0
        self.camera_height = 1.4
        self.drivable = True
        self.camera = True

    def spawn_height(self) -> float:
        """How high above the ground the root goes so that the wheels at full droop just touch it."""
        return -self.wheel_z + self.wheel_radius + 0.05


def float_array(name: str, values) -> str:
    return var_array(name, [f"f{{{f32(v)}}}" for v in values])


def car_desc(base: Base, kind: str) -> VehicleDesc:
    d = VehicleDesc(kind)
    d.body_material = base.red
    d.cabin_material = base.black
    if kind == "jeep":
        # Long, soft suspension travel, big wheels and all-wheel drive, for the bumps, the ramp and the grass.
        d.mass = 1800.0
        d.body_half = (2.0, 0.95, 0.4)
        d.body_z = 0.3
        d.cabin_half = (0.95, 0.9, 0.38)
        d.cabin_pos = (-0.45, 0.0, 1.08)
        d.body_material = base.green
        d.cabin_material = base.black
        d.wheel_x = 1.45
        d.wheel_y = 0.98
        d.wheel_z = -0.25
        d.wheel_radius = 0.46
        d.wheel_width = 0.32
        d.wheel_mesh = JEEP_WHEEL_MESH
        d.max_steer = 34.0
        d.suspension = (0.3, 0.75, 1.1, 0.45)
        d.max_torque = 700.0
        d.max_rpm = 5000.0
        d.differential = 4.3
        d.anti_roll = 600.0
        d.extras = [("RollBar", (-0.45, 0.0, 1.62), (0.08, 0.9, 0.08), base.black)]
        d.camera_distance = 6.5
        d.camera_height = 1.8
    elif kind == "drift":
        # Rear-wheel drive with a strong engine, a locked differential, sharp steering and less grip at the back.
        d.name = "DriftCar"
        d.mass = 1250.0
        d.body_half = (2.1, 0.88, 0.25)
        d.body_z = 0.0
        d.cabin_half = (0.9, 0.78, 0.25)
        d.cabin_pos = (-0.4, 0.0, 0.5)
        d.body_material = base.orange
        d.cabin_material = base.black
        d.max_steer = 45.0
        d.front_driven = False
        d.handbrake = 6000.0
        d.suspension = (0.25, 0.42, 2.2, 0.6)
        d.max_torque = 650.0
        d.max_rpm = 7500.0
        d.differential = 3.7
        d.anti_roll = 3000.0
        d.front_lateral_grip = 1.15
        d.rear_lateral_grip = 0.75
        d.vehicle_props = f"\t\tf %LimitedSlipRatio{{{f32(1.05)}}}\n"
        d.extras = [("Spoiler", (-2.0, 0.0, 0.42), (0.15, 0.85, 0.03), base.black)]
    elif kind == "bike":
        # A 240 kg motorcycle: two wheels on the centre line, 150 Nm up to 10000 RPM and six gears. The lean controller keeps it up.
        d.component = "plJoltMotorcycleComponent"
        d.mass = 240.0
        d.center_of_mass_z = -0.2
        d.body_half = (0.7, 0.16, 0.2)
        d.body_z = 0.05
        d.cabin_half = (0.28, 0.18, 0.12)
        d.cabin_pos = (0.2, 0.0, 0.35)
        d.body_material = base.blue
        d.cabin_material = base.black
        d.wheels_per_side = 1
        d.wheel_x = 0.75
        d.wheel_y = 0.0
        d.wheel_z = -0.3
        d.wheel_radius = 0.31
        d.wheel_width = 0.12
        d.wheel_mesh = BIKE_WHEEL_MESH
        d.max_steer = 30.0
        d.front_driven = False
        d.brake = 500.0
        d.handbrake = 250.0
        d.suspension = (0.3, 0.5, 1.6, 0.5)
        d.max_torque = 150.0
        d.max_rpm = 10000.0
        d.differential = 1.93 * 40.0 / 16.0
        d.anti_roll = 0.0
        d.vehicle_props = float_array("GearRatios", (2.27, 1.63, 1.3, 1.09, 0.96, 0.88)) + float_array("ReverseGearRatios", (4.0,))
        d.vehicle_props += f"\t\tf %ClutchStrength{{{f32(2.0)}}}\n"
        d.extras = [("Rider", (-0.15, 0.0, 0.75), (0.18, 0.2, 0.38), base.white), ("Handlebar", (0.55, 0.0, 0.6), (0.04, 0.35, 0.03), base.black)]
        d.camera_distance = 4.5
        d.camera_height = 1.3
    elif kind == "tank":
        # Tracks: six road wheels a side, the rearmost driving each track. Steering slows one track; with no throttle the tracks run
        # in opposite directions and the tank turns on the spot.
        d.component = "plJoltTrackedVehicleComponent"
        d.mass = 5000.0
        d.body_half = (2.8, 1.0, 0.45)
        d.body_z = 0.3
        d.cabin_half = (1.1, 0.9, 0.35)
        d.cabin_pos = (-0.3, 0.0, 1.1)
        d.body_material = base.green
        d.cabin_material = base.grey
        d.wheels_per_side = 6
        d.wheel_x = 2.2
        d.wheel_y = 1.25
        d.wheel_z = -0.2
        d.wheel_radius = 0.35
        d.wheel_width = 0.4
        d.wheel_mesh = TANK_WHEEL_MESH
        d.max_steer = 0.0
        d.brake = 4000.0
        d.handbrake = 0.0
        d.suspension = (0.3, 0.55, 1.4, 0.7)
        d.max_torque = 1400.0
        d.max_rpm = 3500.0
        d.differential = 6.0
        d.anti_roll = 0.0
        d.vehicle_props = float_array("GearRatios", (4.0, 3.0, 2.0, 1.0)) + float_array("ReverseGearRatios", (2.0,))
        d.extras = [
            ("Barrel", (1.9, 0.0, 1.2), (1.2, 0.09, 0.09), base.grey),
            ("FenderLeft", (0.0, -1.25, 0.5), (2.95, 0.27, 0.05), base.black),
            ("FenderRight", (0.0, 1.25, 0.5), (2.95, 0.27, 0.05), base.black),
        ]
        d.camera_distance = 9.0
        d.camera_height = 2.6
    elif kind == "truck":
        d.mass = 3500.0
        d.body_half = (2.8, 1.1, 0.45)
        d.body_z = 0.25
        d.cabin_half = (0.75, 1.05, 0.6)
        d.cabin_pos = (1.95, 0.0, 1.25)
        d.body_material = base.blue
        d.cabin_material = base.white
        d.wheel_x = 1.9
        d.wheel_y = 1.0
        d.wheel_z = -0.25
        d.wheel_radius = 0.48
        d.wheel_width = 0.32
        d.wheel_mesh = TRUCK_WHEEL_MESH
        d.max_steer = 28.0
        d.front_driven = False
        d.brake = 4000.0
        d.handbrake = 8000.0
        d.suspension = (0.35, 0.6, 1.3, 0.6)
        d.max_torque = 1100.0
        d.max_rpm = 4500.0
        d.differential = 4.1
        d.anti_roll = 4000.0
        d.camera_distance = 8.5
        d.camera_height = 2.4
    return d


def wheel_layout(d: VehicleDesc):
    """(label, x, y) of every wheel, front to back. Left is -Y."""
    if d.wheels_per_side == 1:
        return [("Front", d.wheel_x, 0.0), ("Rear", -d.wheel_x, 0.0)]
    if d.wheels_per_side == 2:
        return [("FrontLeft", d.wheel_x, -d.wheel_y), ("FrontRight", d.wheel_x, d.wheel_y), ("RearLeft", -d.wheel_x, -d.wheel_y), ("RearRight", -d.wheel_x, d.wheel_y)]
    wheels = []
    for i in range(d.wheels_per_side):
        x = d.wheel_x - 2.0 * d.wheel_x * i / (d.wheels_per_side - 1)
        wheels += [(f"Left{i + 1}", x, -d.wheel_y), (f"Right{i + 1}", x, d.wheel_y)]
    return wheels


def vehicle_objects(o: Objects, base: Base, d: VehicleDesc, wheel_material) -> str:
    """The vehicle as objects under one root, which carries the actor and the vehicle. A drivable vehicle has a Driver child with
    the player input, and a chase camera: deactivating the Driver takes the controls away and keeps the camera. Returns the root id."""
    children = []

    body_visual = o.game_object("body/visual", "Visual", scale=tuple(2.0 * h for h in d.body_half), components=[o.mesh("body/visual/mesh", base.box, d.body_material)])
    children.append(o.game_object("body", "Body", (0, 0, d.body_z), components=[o.box_shape("body/shape", d.body_half)], children=[body_visual]))

    cabin_visual = o.game_object("cabin/visual", "Visual", scale=tuple(2.0 * h for h in d.cabin_half), components=[o.mesh("cabin/visual/mesh", base.box, d.cabin_material)])
    children.append(o.game_object("cabin", "Cabin", d.cabin_pos, components=[o.box_shape("cabin/shape", d.cabin_half)], children=[cabin_visual]))

    for name, position, half, material in d.extras:
        path = f"extra {name}"
        visual = o.game_object(f"{path}/visual", "Visual", scale=tuple(2.0 * h for h in half), components=[o.mesh(f"{path}/visual/mesh", base.box, material)])
        children.append(o.game_object(path, name, position, children=[visual]))

    s_min, s_max, s_freq, s_damp = d.suspension
    for label, x, y in wheel_layout(d):
        front = x > 0 if d.wheels_per_side <= 2 else False
        path = f"wheel {label}"
        props = f"\t\tf %Radius{{{f32(d.wheel_radius)}}}\n"
        props += f"\t\tf %Width{{{f32(d.wheel_width)}}}\n"
        props += f"\t\tf %SuspensionMinLength{{{f32(s_min)}}}\n"
        props += f"\t\tf %SuspensionMaxLength{{{f32(s_max)}}}\n"
        props += f"\t\tf %SuspensionFrequency{{{f32(s_freq)}}}\n"
        props += f"\t\tf %SuspensionDamping{{{f32(s_damp)}}}\n"
        props += f"\t\tAngle %MaxSteerAngle{{f{{{f32(math.radians(d.max_steer if front else 0.0))}}}}}\n"
        props += f"\t\tb %Driven{{{1 if (d.front_driven if front else d.rear_driven) else 0}}}\n"
        props += f"\t\tf %BrakeTorque{{{f32(d.brake)}}}\n"
        props += f"\t\tf %HandbrakeTorque{{{f32(0.0 if front else d.handbrake)}}}\n"
        props += f"\t\tf %LateralGrip{{{f32(d.front_lateral_grip if front else d.rear_lateral_grip)}}}\n"
        wheel = o.component(f"{path}/wheel", "plJoltVehicleWheelComponent", 1, props)
        tyre = o.game_object(f"{path}/tyre", "Tyre", components=[o.mesh(f"{path}/tyre/mesh", d.wheel_mesh, wheel_material)])
        children.append(o.game_object(path, f"Wheel{label}", (x, y, d.wheel_z), components=[wheel], children=[tyre]))

    components = []

    actor = f"\t\tu1 %WeightCategory{{1}}\n\t\tf %Mass{{{f32(d.mass)}}}\n"
    actor += f"\t\tf %LinearDamping{{{f32(0.05)}}}\n\t\tf %AngularDamping{{{f32(0.05)}}}\n"
    actor += "\t\tb %CustomCenterOfMass{1}\n"
    actor += f"\t\tVec3 %CenterOfMass{{{vec((0.0, 0.0, d.wheel_z if d.center_of_mass_z is None else d.center_of_mass_z))}}}\n"
    actor += "\t\tb %ContinuousCollisionDetection{1}\n"
    components.append(o.component("actor", "plJoltDynamicActorComponent", 7, actor))

    vehicle = f"\t\tf %MaxTorque{{{f32(d.max_torque)}}}\n"
    vehicle += f"\t\tf %MaxRPM{{{f32(d.max_rpm)}}}\n"
    vehicle += f"\t\tf %ShiftUpRPM{{{f32(d.max_rpm * 0.75)}}}\n"
    vehicle += f"\t\tf %ShiftDownRPM{{{f32(d.max_rpm * 0.35)}}}\n"
    vehicle += f"\t\tf %DifferentialRatio{{{f32(d.differential)}}}\n"
    vehicle += f"\t\tf %AntiRollStiffness{{{f32(d.anti_roll)}}}\n"
    vehicle += d.vehicle_props
    components.append(o.component("vehicle", d.component, 1, vehicle))

    if d.drivable:
        driver = [o.component("driver/player input", "plJoltVehiclePlayerInputComponent", 1), o.component("driver/input", "plInputComponent", 4, '\t\ts %InputSet{"Default"}\n')]
        children.append(o.game_object("driver", "Driver", components=driver, tags=()))
    if d.camera:
        children.append(chase_camera(o, d))

    return o.game_object("root", d.name, components=components, children=children)


def chase_camera(o: Objects, d: VehicleDesc) -> str:
    """The game camera: a Main View camera, a camera director and a third-person view that follows the car."""
    camera = '\t\ts %UsageHint{"plCameraUsageHint::MainView"}\n'
    camera += f"\t\tf %FOV{{{f32(70.0)}}}\n\t\tf %NearPlane{{{f32(0.1)}}}\n\t\tf %FarPlane{{{f32(1000.0)}}}\n"

    fov_kick = o.plain("camera/fov kick", "plCameraFovKickModifier", 1, f"\t\tf %SpeedThreshold{{{f32(15.0)}}}\n\t\tf %FullSpeed{{{f32(40.0)}}}\n\t\tf %MaxKick{{{f32(12.0)}}}\n")
    damping = o.plain("camera/damping", "plCameraDampingModifier", 1)

    director = var_array("Modifiers", [f"Uuid{{{damping}}}", f"Uuid{{{fov_kick}}}"])

    # The camera is a child of the vehicle's root: ".." is the vehicle.
    view = '\t\ts %TargetObject{".."}\n'
    view += f"\t\tVec3 %TargetOffsetLow{{{vec((0, 0, d.camera_height))}}}\n\t\tVec3 %TargetOffsetHigh{{{vec((0, 0, d.camera_height + 0.4))}}}\n"
    view += f"\t\tf %MinDistance{{{f32(2.0)}}}\n\t\tf %MaxDistance{{{f32(d.camera_distance)}}}\n"
    view += f"\t\tf %CeilingHeight{{{f32(12.0)}}}\n\t\tf %FloorHeight{{{f32(-2.0)}}}\n"
    view += "\t\tb %HitDynamicShapes{0}\n"
    view += '\t\ts %YawMode{"plCameraYawMode::FollowTarget"}\n'
    view += f"\t\tTime %PositionLag{{d{{{f64(0.12)}}}}}\n"
    view += "\t\tb %AutoRecenter{1}\n"
    view += f"\t\tTime %RecenterDelay{{d{{{f64(1.0)}}}}}\n"
    view += f"\t\tf %LookAhead{{{f32(2.0)}}}\n"

    components = [
        o.component("camera/camera", "plCameraComponent", 16, camera),
        o.component("camera/director", "plCameraDirectorComponent", 1, director),
        o.component("camera/view", "plThirdPersonViewComponent", 2, view),
    ]
    return o.game_object("camera", "ChaseCamera", (-d.camera_distance, 0.0, d.camera_height + 1.1), components=components, tags=())


def prefab_document(doc_name: str, o: Objects, roots) -> str:
    doc_id = u4(doc_name)
    params_id = u4(doc_name + "/exposed parameters")
    settings_id = u4(doc_name + "/settings")

    objects = o.text
    objects += obj(settings_id, "plPrefabDocumentSettings", 1, "\t\tVarArray %ExposedProperties{}\n")
    objects += obj(DOCUMENT_ROOT_ID, "plSceneDocumentRoot", 2, var_array("Children", [f"Uuid{{{r}}}" for r in roots]) + f"\t\tUuid %Settings{{{settings_id}}}\n", name="ObjectTree")
    body = "Objects\n{\n" + objects + "}\nTypes\n{\n}\n"

    params = obj(params_id, "plExposedParameters", 4, "\t\tVarArray %Parameters{}\n\t\tUuid %SubAssetGuid{u4{0,0}}\n")
    return header("Prefab", doc_id, o.references, body, meta_id=params_id, extra=params) + body


def vehicle_prefab(doc_name: str, base: Base, d: VehicleDesc) -> str:
    o = Objects(doc_name)
    root = vehicle_objects(o, base, d, base.black)
    return prefab_document(doc_name, o, [root])


# ----------------------------------------------------------------------------------------------------------------------
# The selection script and its menu


def select_source(vehicles) -> str:
    """The selection script. vehicles: (VehicleDesc, prefab, menu label) in menu and key order."""
    count = len(vehicles)
    names_case = "".join(f"            case {i + 1}: return \"{d.name}\";\n" for i, (d, _, _) in enumerate(vehicles))
    labels_case = "".join(f"            case {i + 1}: return \"{label}\";\n" for i, (_, _, label) in enumerate(vehicles))
    prefabs_case = "".join(f"            case {i + 1}: return \"{ref(prefab)}\";\n" for i, (_, prefab, _) in enumerate(vehicles))
    heights_case = "".join(f"            case {i + 1}: return {d.spawn_height():.2f};\n" for i, (d, _, _) in enumerate(vehicles))
    selects = "".join(f"        else if (msg.InputAction == \"Select{i + 1}\")\n            Choose({i + 1});\n" for i in range(count))

    return f"""// Puts the vehicle you pick on the start pad. Only that vehicle exists: picking another deletes it and spawns the new one.
//
// Pick in the menu (Tab, or X on a gamepad, opens and closes it), or with 1 to {count} on the keyboard. R (Y on a gamepad) puts the
// vehicle back on the start pad. While the menu is open the vehicle holds its brakes, so the arrow keys and the stick move between
// the buttons instead of driving.
//
// This object needs an Input component with the input set that has the Menu, Reset and Select actions, and a child called Menu
// with the UI Canvas: its buttons raise plMsgUiEvent with the vehicle's name, "Reset" or "Close". Each vehicle prefab has a root
// named like the vehicle and a Driver child with the player input; deactivating the Driver takes the controls away.
class VehicleSelect : plAngelScriptClass
{{
    // The vehicle on the start pad when the game starts, 1 to {count}.
    int Selected = 1;

    // Whether the menu shows when the game starts.
    bool MenuOpen = true;

    void OnSimulationStarted()
    {{
        Choose(Selected);
        SetMenuOpen(MenuOpen);
    }}

    void Update()
    {{
        plStringBuilder sText;
        sText.Set("Driving: ", LabelOf(Selected).GetView(), "\\nTab (X on a gamepad): vehicle menu   R (Y): back to the start pad");
        plDebug::DrawInfoText(sText.GetView(), plDebugTextPlacement::TopLeft, "Vehicles", plColor(1, 1, 1, 1));
    }}

    void OnMsgInputActionTriggered(plMsgInputActionTriggered@ msg)
    {{
        if (msg.TriggerState != plTriggerState::Activated)
            return;

        if (msg.InputAction == "Menu")
            SetMenuOpen(!MenuOpen);
        else if (msg.InputAction == "Reset")
            ResetVehicle();
{selects}    }}

    void OnMsgUiEvent(plMsgUiEvent@ msg)
    {{
        if (msg.Identifier == "Reset")
        {{
            ResetVehicle();
        }}
        else if (msg.Identifier != "Close")
        {{
            for (int i = 1; i <= {count}; ++i)
            {{
                if (msg.Identifier == NameOf(i).GetView())
                    Choose(i);
            }}
        }}

        SetMenuOpen(false);
    }}

    // The name of the vehicle's root object.
    plString NameOf(int iVehicle)
    {{
        switch (iVehicle)
        {{
{names_case}        }}
        return "";
    }}

    plString LabelOf(int iVehicle)
    {{
        switch (iVehicle)
        {{
{labels_case}        }}
        return "";
    }}

    plString PrefabOf(int iVehicle)
    {{
        switch (iVehicle)
        {{
{prefabs_case}        }}
        return "";
    }}

    // How high above this object the vehicle's root goes, so that its wheels touch down without a drop.
    float HeightOf(int iVehicle)
    {{
        switch (iVehicle)
        {{
{heights_case}        }}
        return 1;
    }}

    plGameObject@ FindVehicle()
    {{
        plGameObject@ vehicle;
        if (!GetWorld().TryGetObjectWithGlobalKey(plTempHashedString("{DRIVEN_KEY}"), vehicle))
            return null;
        return vehicle;
    }}

    void Choose(int iVehicle)
    {{
        if (iVehicle < 1 || iVehicle > {count})
            return;

        plGameObject@ old = FindVehicle();
        if (old !is null)
        {{
            // Picking the vehicle you drive puts it back on the start pad.
            if (iVehicle == Selected)
            {{
                ResetVehicle();
                return;
            }}

            // The old vehicle is deleted at the end of the frame; its key goes now, so that the new one can take it.
            old.SetGlobalKey("");
            GetWorld().DeleteObjectDelayed(old.GetHandle());
        }}

        Selected = iVehicle;

        // Spawned under this object to find it by name, then detached: it drives on its own.
        plPrefabs::SpawnPrefabAsChild(PrefabOf(iVehicle).GetView(), GetOwner(), plTransform(plVec3(0, 0, HeightOf(iVehicle))));

        plGameObject@ vehicle = GetOwner().FindChildByName(plTempHashedString(NameOf(iVehicle).GetView()), false);
        if (vehicle is null)
            return;

        vehicle.SetGlobalKey("{DRIVEN_KEY}");
        GetOwner().DetachChild(vehicle.GetHandle());

        SetDriving(!MenuOpen);
    }}

    void SetMenuOpen(bool bOpen)
    {{
        MenuOpen = bOpen;

        plGameObject@ menu = GetOwner().FindChildByName(plTempHashedString("Menu"), false);
        if (menu !is null)
            menu.SetActiveFlag(bOpen);

        SetDriving(!bOpen);
    }}

    void SetDriving(bool bDriving)
    {{
        plGameObject@ vehicle = FindVehicle();
        if (vehicle is null)
            return;

        plGameObject@ driver = vehicle.FindChildByName(plTempHashedString("Driver"), false);
        if (driver !is null)
            driver.SetActiveFlag(bDriving);

        // Deactivating the player input lets go of every input; the vehicle holds its brakes instead.
        plJoltVehicleComponent@ component;
        if (!bDriving && vehicle.TryGetComponentOfBaseType(@component))
            component.SetDriverInput(0, 0, 1, 1);
    }}

    void ResetVehicle()
    {{
        plGameObject@ vehicle = FindVehicle();
        if (vehicle is null)
            return;

        plJoltVehicleComponent@ component;
        if (!vehicle.TryGetComponentOfBaseType(@component))
            return;

        const plTransform pad = GetOwner().GetGlobalTransform();
        component.Teleport(pad.m_vPosition + plVec3(0, 0, HeightOf(Selected)), pad.m_qRotation);
    }}
}}
"""


def menu_document() -> str:
    """The vehicle menu: a panel on the left with a button per vehicle, Reset and Close. Each button raises its name as a
    plMsgUiEvent (ClickEvent); the texts use the debug font, so the document needs no font asset."""
    o = Objects(VEHICLE_MENU)

    def element(path: str, type_name: str, version: int, anchor_min, anchor_max, offsets, properties: str = "", children=()) -> str:
        props = var_array("Children", [f"Uuid{{{c}}}" for c in children])
        props += f"\t\tVec2 %AnchorMin{{{vec(anchor_min)}}}\n\t\tVec2 %AnchorMax{{{vec(anchor_max)}}}\n\t\tVec4 %Offsets{{{vec(offsets)}}}\n"
        return o.plain(path, type_name, version, props + properties)

    def label(path: str, value: str, size: int, color, h_align: str = "Center") -> str:
        props = f"\t\ts %Text{{{text(value)}}}\n\t\tu3 %FontSize{{{size}}}\n\t\tColorGamma %TextColor{{u1{{{','.join(str(c) for c in color)}}}}}\n"
        props += f'\t\ts %HAlign{{"plUiTextHAlign::{h_align}"}}\n\t\ts %VAlign{{"plUiTextVAlign::Center"}}\n'
        return element(path, "plUiText", 1, (0, 0), (1, 1), (0, 0, 0, 0), props)

    def button(path: str, event: str, caption: str, y: float, focus: bool = False) -> str:
        props = '\t\tColorGamma %Color{u1{39,39,42,255}}\n\t\tColorGamma %HoverColor{u1{20,184,166,255}}\n\t\tColorGamma %PressedColor{u1{13,148,136,255}}\n'
        props += "\t\tVec4 %CornerRadius{" + vec((6, 6, 6, 6)) + "}\n"
        props += f"\t\ts %ClickEvent{{{text(event)}}}\n\t\ts %Name{{{text(event)}}}\n"
        props += f"\t\tb %DefaultFocus{{{1 if focus else 0}}}\n"
        return element(path, "plUiButton", 1, (0, 0), (0, 0), (20, y, 280, 44), props, [label(path + "/label", caption, 22, (244, 244, 245, 255))])

    children = [element("title", "plUiText", 1, (0, 0), (0, 0), (24, 14, 272, 44),
                        f"\t\ts %Text{{{text('Choose a vehicle')}}}\n\t\tu3 %FontSize{{26}}\n\t\tColorGamma %TextColor{{u1{{255,255,255,255}}}}\n"
                        '\t\ts %HAlign{"plUiTextHAlign::Left"}\n\t\ts %VAlign{"plUiTextVAlign::Center"}\n')]

    y = 68.0
    for i, (kind, _, name, caption) in enumerate(DRIVABLE):
        children.append(button(f"button {kind}", name, f"{i + 1}   {caption}", y, focus=i == 0))
        y += 52.0

    y += 12.0
    children.append(button("button reset", "Reset", "Back to the start pad", y))
    y += 52.0
    children.append(button("button close", "Close", "Close (Tab)", y))
    y += 52.0

    panel_props = '\t\tColorGamma %Color{u1{24,24,27,235}}\n\t\tColorGamma %BorderColor{u1{63,63,70,255}}\n'
    panel_props += f"\t\tf %BorderWidth{{{f32(1.0)}}}\n\t\tVec4 %CornerRadius{{{vec((10, 10, 10, 10))}}}\n"
    height = y + 8.0
    panel = element("panel", "plUiPanel", 1, (0, 0.5), (0, 0.5), (32, -height / 2.0, 320, height), panel_props, children)

    props_id = u4(VEHICLE_MENU + "/properties")
    objects = o.text + obj(props_id, "plUiDocumentAssetProperties", 1, var_array("Children", [f"Uuid{{{panel}}}"]))
    objects += obj(DOCUMENT_ROOT_ID, "plDocumentRoot", 1, var_array("Children", [f"Uuid{{{props_id}}}"]), name="ObjectTree")
    body = "Objects\n{\n" + objects + "}\nTypes\n{\n}\n"
    return header("UI Document", u4(VEHICLE_MENU), [], body) + body


def select_script_asset(source: str, prefabs) -> str:
    """prefabs: the prefabs the script spawns; the asset references them, so that they are packaged with it."""
    doc_id = u4(SELECT_SCRIPT)
    meta_id = u4(SELECT_SCRIPT + "/exposed parameters")
    props_id = u4(SELECT_SCRIPT + "/properties")

    props = '\t\ts %ClassName{"VehicleSelect"}\n'
    props += f"\t\ts %Code{{{text('')}}}\n"
    props += "\t\tVarArray %Dependencies{}\n"
    props += "\t\tVarArray %Parameters{}\n"
    props += '\t\ts %Source{"plAngelScriptCodeMode::FromFile"}\n'
    props += '\t\ts %SourceFile{"Scripts/VehicleSelect.as"}\n'
    objects = obj(props_id, "plAngelScriptAssetProperties", 1, props)
    objects += obj(DOCUMENT_ROOT_ID, "plDocumentRoot", 1, var_array("Children", [f"Uuid{{{props_id}}}"]), name="ObjectTree")
    body = "Objects\n{\n" + objects + "}\nTypes\n{\n}\n"

    exposed = obj(meta_id, "plExposedParameters", 3, "\t\tVarArray %Parameters{}\n")
    return header("AngelScript", doc_id, [ref(p) for p in prefabs], body + source, meta_id=meta_id, dependencies=["Scripts/VehicleSelect.as"], extra=exposed) + body


# ----------------------------------------------------------------------------------------------------------------------
# The scene


def track(o: Objects, base: Base):
    """The proving ground's areas. Returns the root object ids."""
    roots = []

    # The ground: 400 m x 400 m of asphalt, its top at z = 0.
    roots.append(slab(o, "ground", "Ground", base, (0, 0, -0.5), (200.0, 200.0, 0.5), base.grey, surface=ASPHALT))

    # Start pad, with the selection script, its input and the vehicle menu. The script spawns the vehicle you pick in its middle.
    select_props = "\t\tb %HandleGlobalEvents{0}\n"
    select_props += "\t\tVarDict %Parameters{}\n"
    select_props += "\t\tb %PassThroughUnhandledEvents{0}\n"
    select_props += f"\t\ts %ScriptClass{{{o.asset(SELECT_SCRIPT)}}}\n"
    select_props += "\t\tTime %UpdateInterval{d{0}}\n"
    select = o.component("start/select", "plScriptComponent", 3, select_props)
    select_input = o.component("start/input", "plInputComponent", 4, '\t\ts %InputSet{"Default"}\n')
    pad_visual = o.game_object("start/visual", "Visual", (0, 0, 0.005), scale=(9.0, 6.0, 0.01), components=[o.mesh("start/visual/mesh", base.box, base.yellow, shadow=False)])
    # The menu on the screen, 1080 px high at any window size. Its buttons' events go up to the script on the start pad; B on a
    # gamepad (or Escape) raises Close.
    canvas_props = f"\t\ts %UiDocument{{{o.asset(VEHICLE_MENU)}}}\n"
    canvas_props += '\t\ts %ScaleMode{"plUiCanvasScaleMode::ScaleWithHeight"}\n\t\tu3 %ReferenceHeight{1080}\n'
    canvas_props += '\t\ts %CancelEvent{"Close"}\n'
    menu = o.game_object("start/menu", "Menu", components=[o.component("start/menu/canvas", "plUiCanvasComponent", 7, canvas_props)], tags=())
    roots.append(o.game_object("start", "StartPad", START, components=[select, select_input], children=[pad_visual, menu]))

    # The straight: 200 m of darker lane along +X, with 50 m markers.
    lane = o.game_object("straight/visual", "Visual", (110.0, 0, 0.004), scale=(200.0, 8.0, 0.008), components=[o.mesh("straight/visual/mesh", base.box, base.black, shadow=False)])
    markers = [lane]
    for i, x in enumerate((60.0, 110.0, 160.0, 210.0)):
        markers.append(o.game_object(f"straight/marker {i}", f"Marker{int(x - 10)}m", (x, 0, 0.006), scale=(0.5, 8.0, 0.012), components=[o.mesh(f"straight/marker {i}/mesh", base.box, base.white, shadow=False)]))
    roots.append(o.game_object("straight", "Straight", children=markers))

    # Slalom: cones every 15 m, which the car can knock over.
    cones = []
    for i in range(8):
        x = 25.0 + 15.0 * i
        path = f"slalom/cone {i}"
        visual = o.game_object(f"{path}/visual", "Visual", scale=(0.4, 0.4, 0.7), components=[o.mesh(f"{path}/visual/mesh", base.box, base.orange)])
        actor = o.component(f"{path}/actor", "plJoltDynamicActorComponent", 7, f"\t\tu1 %WeightCategory{{1}}\n\t\tf %Mass{{{f32(4.0)}}}\n")
        cones.append(o.game_object(path, f"Cone{i + 1}", (x, 25.0, 0.36), components=[actor, o.box_shape(f"{path}/shape", (0.2, 0.2, 0.35))], children=[visual]))
    roots.append(o.game_object("slalom", "Slalom", children=cones))

    # Speed bumps: 12 cm high, 3 m apart, across a lane at y = -25.
    bumps = []
    for i in range(10):
        x = 30.0 + 3.0 * i
        bumps.append(slab(o, f"bumps/bump {i}", f"Bump{i + 1}", base, (x, -25.0, 0.0), (0.3, 3.0, 0.12), base.yellow, surface=ASPHALT))
    roots.append(o.game_object("bumps", "SpeedBumps", children=bumps))

    # The ramp: 12 degrees up to a 2 m high deck, then 12 degrees down.
    ramp_angle = 12.0
    ramp_length = 2.0 / math.sin(math.radians(ramp_angle))
    ramp_run = ramp_length * math.cos(math.radians(ramp_angle))
    up = axis_angle((0, 1, 0), -ramp_angle)
    down = axis_angle((0, 1, 0), ramp_angle)
    thickness = 0.3
    ramp_x = 110.0
    ramp_y = -45.0
    centre_z = 1.0 - thickness * 0.5 * math.cos(math.radians(ramp_angle))
    roots.append(o.game_object("ramp", "Ramp", children=[
        slab(o, "ramp/up", "RampUp", base, (ramp_x - 6.0 - ramp_run * 0.5, ramp_y, centre_z), (ramp_length * 0.5, 3.5, thickness * 0.5), base.default, rotation=up, surface=ASPHALT),
        slab(o, "ramp/deck", "Deck", base, (ramp_x, ramp_y, 1.0), (6.0, 3.5, 1.0), base.default, surface=ASPHALT),
        slab(o, "ramp/down", "RampDown", base, (ramp_x + 6.0 + ramp_run * 0.5, ramp_y, centre_z), (ramp_length * 0.5, 3.5, thickness * 0.5), base.default, rotation=down, surface=ASPHALT),
    ]))

    # A banked hairpin at the end of the straight: half a ring of slabs tilted 12 degrees, the inner edge at the ground.
    bank = 12.0
    width = 8.0
    radius = 22.0
    segments = 14
    centre = (225.0, 22.0)
    seg_len = 2.0 * math.pi * radius / (2 * segments) * 1.08
    bank_z = width * 0.5 * math.sin(math.radians(bank)) - 0.2 * math.cos(math.radians(bank))
    hairpin = []
    for i in range(segments + 1):
        angle = -90.0 + 180.0 * i / segments
        a = math.radians(angle)
        mid = radius + width * 0.5 * math.cos(math.radians(bank))
        pos = (centre[0] + math.cos(a) * mid, centre[1] + math.sin(a) * mid, bank_z)
        # turned so that local +X runs along the curve, then rolled so that the outer edge (local -Y) rises
        rotation = quat_mul(yaw(angle + 90.0), axis_angle((1, 0, 0), -bank))
        hairpin.append(slab(o, f"hairpin/segment {i}", f"Segment{i + 1}", base, pos, (seg_len * 0.5, width * 0.5, 0.2), base.default if i % 2 else base.white, rotation=rotation, surface=ASPHALT))
    roots.append(o.game_object("hairpin", "BankedHairpin", children=hairpin))

    # Grass and ice: low pads of their own surfaces, side by side.
    roots.append(slab(o, "grass", "GrassPad", base, (45.0, -80.0, -0.47), (15.0, 15.0, 0.5), base.green, surface=GRASS))
    roots.append(slab(o, "ice", "IcePad", base, (80.0, -80.0, -0.47), (15.0, 15.0, 0.5), base.white, surface=ICE))

    return roots


def scene_document(sdk: Path, base: Base) -> str:
    template = (sdk / "Data/Base/Editor/DocumentTemplates/Default.plScene").read_text(encoding="utf-8")
    doc = template.replace(TEMPLATE_SCENE_ID, u4(SCENE))

    # The template's main camera stays for the editor's game view, but the car's chase camera renders the game.
    main_hint = 's %UsageHint{"plCameraUsageHint::MainView"}'
    assert doc.count(main_hint) == 1, "the template's main camera was not found"
    doc = doc.replace(main_hint, 's %UsageHint{"plCameraUsageHint::None"}')

    # The template's floor and box: the track has its own ground.
    old_box = "Vec3 %LocalPosition{f{0x54245B3F,0xD1DCACC0,0x00D27EBC}}"
    assert old_box in doc, "the template's box was not found"
    doc = doc.replace(old_box, f"Vec3 %LocalPosition{{{vec((0.0, -300.0, -40.0))}}}")
    floor = 'b %GenerateCollision{1}\n\t\tb %IncludeInNavmesh{1}\n\t\ts %Material{"{ 6c1be2e8-0926-447e-ae8c-b5216f6ea9f5 }"}'
    assert floor in doc, "the template's floor was not found"
    doc = doc.replace(floor, floor.replace("GenerateCollision{1}", "GenerateCollision{0}"))
    doc = doc.replace("Vec3 %LocalPosition{f{0,0,0}}\n\t\tQuat %LocalRotation{f{0,0,0,0x0000803F}}\n\t\tVec3 %LocalScaling{f{0x0000803F,0x0000803F,0x0000803F}}\n\t\tf %LocalUniformScaling{0x0000803F}\n\t\ts %Mode{\"plObjectMode::Automatic\"}\n\t\ts %Name{\"Floor\"}",
                      f"Vec3 %LocalPosition{{{vec((0.0, 0.0, -0.05))}}}\n\t\tQuat %LocalRotation{{f{{0,0,0,0x0000803F}}}}\n\t\tVec3 %LocalScaling{{f{{0x0000803F,0x0000803F,0x0000803F}}}}\n\t\tf %LocalUniformScaling{{0x0000803F}}\n\t\ts %Mode{{\"plObjectMode::Automatic\"}}\n\t\ts %Name{{\"Floor\"}}")

    # The editor camera starts behind the start pad.
    old_rig = "Vec3 %LocalPosition{f{0x2B90E6C0,0xB4998B3F,0xF4469B40}}\n\t\tQuat %LocalRotation{f{0x6E9DFA3C,0x0BD2B93D,0x36D5A2BE,0xA877713F}}"
    assert old_rig in doc, "the template's camera rig was not found"
    doc = doc.replace(old_rig, f"Vec3 %LocalPosition{{{vec((-14.0, -9.0, 6.0))}}}\n\t\tQuat %LocalRotation{{{vec(quat_mul(yaw(30.0), axis_angle((0, 1, 0), 15.0)))}}}")

    # No vehicle is placed: the selection script on the start pad spawns the one you drive.
    o = Objects(SCENE)
    roots = track(o, base)

    marker = "Objects\n{\n"
    assert marker in doc
    doc = doc.replace(marker, marker + o.text, 1)

    root_children = "\t\tVarArray %Children\n\t\t{\n\t\t\tUuid{u4{15628317284442516612,4804267580480477271}}"
    assert root_children in doc, "the template's root children were not found"
    doc = doc.replace(root_children, root_children + "".join(f"\n\t\t\tUuid{{{r}}}" for r in roots), 1)

    refs = sorted(o.references)
    for block in ("VarArray %PackageDeps\n\t\t{\n", "VarArray %References\n\t\t{\n"):
        assert block in doc, block
        doc = doc.replace(block, block + "".join(f"\t\t\ts{{{text(r)}}}\n" for r in refs), 1)

    assert TEMPLATE_HASH in doc
    return doc.replace(TEMPLATE_HASH, f"u4 %Hash{{{content_hash(doc)}}}")


# ----------------------------------------------------------------------------------------------------------------------
# The project


INPUT_ACTIONS = (
    ("Throttle", ("keyboard_w", "keyboard_up", "controller0_right_trigger")),
    ("Brake", ("keyboard_s", "keyboard_down", "controller0_left_trigger")),
    ("SteerLeft", ("keyboard_a", "keyboard_left", "controller0_leftstick_negx")),
    ("SteerRight", ("keyboard_d", "keyboard_right", "controller0_leftstick_posx")),
    ("Handbrake", ("keyboard_space", "controller0_button_a")),
    ("ShiftUp", ("keyboard_e", "controller0_right_shoulder")),
    ("ShiftDown", ("keyboard_q", "controller0_left_shoulder")),
    ("Reset", ("keyboard_r", "controller0_button_y")),
    ("Menu", ("keyboard_tab", "controller0_button_x")),
) + tuple((f"Select{i + 1}", (f"keyboard_{i + 1}",)) for i in range(len(DRIVABLE)))


def input_config() -> str:
    out = ""
    for action, keys in INPUT_ACTIONS:
        out += f'InputAction\n{{\n\tstring %Set{{"Default"}}\n\tstring %Action{{"{action}"}}\n\tbool %TimeScale{{false}}\n'
        for key in keys:
            out += f'\tSlot\n\t{{\n\t\tstring %Key{{"{key}"}}\n\t\tfloat %Scale{{1}}\n\t}}\n'
        out += "}\n"
    return out


def write_project(sdk: Path, project: Path) -> None:
    versions = {
        "plasma.jolt": package_version(PACKAGE),
        "plasma.cameras": CAMERAS_VERSION,
        "plasma.angelscript": ANGELSCRIPT_VERSION,
        "plasma.gameui": GAMEUI_VERSION,
    }

    write(project / "plProject", "plEditor Project File")
    write(project / "RuntimeConfigs/DataDirectories.ddl", """DataDir
{
	string %Path{">sdk/Data/Base"}
	string %RootName{"base"}
	bool %Writable{false}
}
DataDir
{
	string %Path{">project/"}
	string %RootName{"project"}
	bool %Writable{true}
}
""")
    # The Game UI loads before AngelScript, so that scripts know its messages.
    write(project / "RuntimeConfigs/Plugins.ddl", "".join(f'Plugin\n{{\n\tstring %Path{{"{p}"}}\n\tbool %LoadCopy{{false}}\n}}\n' for p in ("plJoltPlugin", "plCamerasPlugin", "plGameUiPlugin", "plAngelScriptPlugin")))
    write(project / "RuntimeConfigs/InputConfig.ddl", input_config())
    # The menu is used with the mouse: the cursor shows and may leave the window.
    write(project / "RuntimeConfigs/Window.ddl", """WindowDesc
{
	string %Title{"Vehicle Proving Ground"}
	string %Mode{"Window"}
	Vec2u %Resolution{uint32{1600,900}}
	bool %ClipMouseCursor{false}
	bool %ShowMouseCursor{true}
	bool %SetForegroundOnInit{true}
	bool %CenterWindowOnDisplay{true}
}
""")
    write(project / "Editor/Packages.ddl", "".join(f'Package\n{{\n\tstring %Id{{"{i}"}}\n\tstring %Version{{"{v}"}}\n}}\n' for i, v in versions.items()))

    basics = sdk / "Data/UnitTests/GameEngineTest/Basics"
    (project / "Editor").mkdir(parents=True, exist_ok=True)
    (project / "Editor/AssetProfiles.ddl").write_bytes((basics / "Editor/AssetProfiles.ddl").read_bytes())
    (project / "RuntimeConfigs/Default.plProfile").write_bytes((basics / "RuntimeConfigs/Default.plProfile").read_bytes())
    # The lock records the hashes of the local package builds Cook.ps1 installs, which no registry download matches.
    write(project / ".gitignore", "AssetCache/\nPlugins/\nEditorSession/\nEditor/Packages.lock\nCook.log*\n")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("--project", type=Path, default=SAMPLE)
    parser.add_argument("--no-template", action="store_true")
    args = parser.parse_args()

    base = Base(args.sdk)
    project = args.project

    write_project(args.sdk, project)

    write(project / "Surfaces/Asphalt.plSurfaceAsset", surface_asset(ASPHALT, 1.0))
    write(project / "Surfaces/Grass.plSurfaceAsset", surface_asset(GRASS, 0.6))
    write(project / "Surfaces/Ice.plSurfaceAsset", surface_asset(ICE, 0.05, 0.05))

    # The drift car shares the car's wheels.
    wheel_meshes = {CAR_WHEEL_MESH: "CarWheel", JEEP_WHEEL_MESH: "JeepWheel", BIKE_WHEEL_MESH: "BikeWheel", TANK_WHEEL_MESH: "TankWheel", TRUCK_WHEEL_MESH: "TruckWheel"}
    drivable = []
    for kind, prefab, name, label in DRIVABLE:
        d = car_desc(base, kind)
        assert d.name == name, f"{kind}: the root is called {d.name}, the script looks for {name}"
        if d.wheel_mesh in wheel_meshes:
            write(project / f"Meshes/{wheel_meshes.pop(d.wheel_mesh)}.plMeshAsset", wheel_mesh_asset(d.wheel_mesh, d.wheel_radius, d.wheel_width, base.black))
        write(project / f"Prefabs/{name}.plPrefab", vehicle_prefab(prefab, base, d))
        drivable.append((d, prefab, label))

    source = select_source(drivable)
    write(project / "Scripts/VehicleSelect.as", source)
    write(project / "Scripts/VehicleSelect.plAngelScriptAsset", select_script_asset(source, [prefab for _, prefab, _, _ in DRIVABLE]))
    write(project / "UI/VehicleMenu.plUiDocumentAsset", menu_document())

    write(project / "Scenes/ProvingGround.plScene", scene_document(args.sdk, base))

    if not args.no_template:
        # The package's template: the same car without the chase camera, which would need plasma.cameras.
        template = car_desc(base, "car")
        template.camera = False
        template.wheel_mesh = TEMPLATE_WHEEL_MESH
        prefabs = PACKAGE / "Assets/Prefabs/Vehicles"
        write(prefabs / "JoltCarWheel.plMeshAsset", wheel_mesh_asset(TEMPLATE_WHEEL_MESH, template.wheel_radius, template.wheel_width, base.black))
        o = Objects(TEMPLATE_PREFAB)
        root = vehicle_objects(o, base, template, base.black)
        write(prefabs / "JoltCar.plPrefab", prefab_document(TEMPLATE_PREFAB, o, [root]))

    print(f"Vehicle Proving Ground written to {project}")


if __name__ == "__main__":
    main()
