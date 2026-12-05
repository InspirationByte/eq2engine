"""The Blender part of the egf protocol of egfMan2 (bpy): Send to egfMan2.

The selected objects are sent to the script open in egfMan2, each as a source file, the way the
EGF tools read it from an export (`blink.blender.esm`):

- `<name>.esm`: the model of a mesh object (its armature bones and weights);
- `<name>.esx`: the shape keys of a mesh object and its model, `<name>.esm`, which the shapes reference;
- `<name>.esa`: the action of an armature object.

The extension is the kind of the object (`file_extension`), the user gives the name without it,
relative to the source directory of the script; the object keeps the last file in `eq_egf_source`. An addon adds the classes of `make_send_classes` to its classes and draws
`draw_status` / `draw_commands` while `EgfLink.active`.
"""

import bpy

from .. import esm
from . import esm as besm

SOURCE_KEY = "eq_egf_source"
EXTENSIONS = (".esm", ".esx", ".esa")


def _armature(obj):
	if obj.type == "ARMATURE":
		return obj
	return obj.find_armature() if obj.type == "MESH" else None


def source_files(obj, target):
	"""[(file name, bytes)] of the object for the target file name; raises ValueError."""
	ext = target[-4:].lower()
	if ext == ".esa":
		armature = _armature(obj)
		if armature is None:
			raise ValueError("%s has no armature" % obj.name)
		action = armature.animation_data.action if armature.animation_data else None
		if action is None:
			raise ValueError("%s has no action" % armature.name)
		return [(target, esm.write_esa(besm.animation_from_action(armature, action)))]

	if obj.type != "MESH":
		raise ValueError("%s is not a mesh" % obj.name)
	model, shapes = besm.model_from_object(obj)
	if ext == ".esm":
		return [(target, esm.write_esm(model))]
	if ext == ".esx":
		if shapes is None:
			raise ValueError("%s has no shape keys" % obj.name)
		model_name = target[:-4] + ".esm"
		shapes.reference = model_name.replace("\\", "/").rsplit("/", 1)[-1]
		return [(model_name, esm.write_esm(model)), (target, esm.write_esx(shapes))]
	raise ValueError("%s is not an .esm, .esx or .esa file" % target)


def file_extension(obj):
	"""The source file extension of the object: .esa of an armature, .esx of a mesh with shape keys
	(its .esm model is sent too), .esm of a mesh."""
	if obj.type == "ARMATURE":
		return ".esa"
	return ".esx" if obj.data.shape_keys is not None else ".esm"


def strip_extension(name):
	"""The file name without a source file extension."""
	return name[:-4] if name.lower().endswith(EXTENSIONS) else name


def default_target(obj, script, single=True):
	"""The file name without the extension: the last one the object was sent as, else of the script
	source of its kind named as the object, else (single: the only object sent) of the first script
	source of its kind, else named as the object (an armature: as its action, in anims)."""
	target = obj.get(SOURCE_KEY)
	if target:
		return strip_extension(target)
	ext = file_extension(obj)
	kinds = (ext, ".esm") if ext == ".esx" else (ext,)		# the model of the shape keys is a source too
	names = [name for name, received in script.sources] if script else []
	stem = obj.name.lower()
	for kind in kinds:
		for name in names:
			lower = name.lower()
			if lower.endswith(kind) and lower.replace("\\", "/").rsplit("/", 1)[-1][:-len(kind)] == stem:
				return name[:-len(kind)]
	if single:
		for kind in kinds:
			for name in names:
				if name.lower().endswith(kind):
					return name[:-len(kind)]
	if obj.type == "ARMATURE" and obj.animation_data and obj.animation_data.action:
		return "anims/" + obj.animation_data.action.name
	return obj.name


def send_objects(context):
	"""The selected meshes and armatures (the active object when none is selected), by name."""
	objects = [obj for obj in context.selected_objects if obj.type in ("MESH", "ARMATURE")]
	active = context.active_object
	if not objects and active is not None and active.type in ("MESH", "ARMATURE"):
		objects = [active]
	return sorted(objects, key=lambda obj: obj.name)


def make_send_classes(ns, get_egf):
	"""The classes of the `<ns>.egf_send` operator (register them in order); get_egf() is the
	`EgfLink` of the addon client. Every selected mesh and armature is sent as its own file."""

	item_class = type(ns.upper() + "_PG_egf_send_item", (bpy.types.PropertyGroup,), {
		"__annotations__": {
			"target": bpy.props.StringProperty(name="File",
				description="The source file name without the extension, relative to the source directory of the "
					"script; the extension of the object is added (.esm, .esx, .esa)"),
		},
	})

	def poll(cls, context):
		egf = get_egf()
		return egf.active and egf.script is not None and egf.script.open and bool(send_objects(context))

	def invoke(op, context, event):
		objects = send_objects(context)
		script = get_egf().script
		op.items.clear()
		for obj in objects:
			item = op.items.add()
			item.name = obj.name
			item.target = default_target(obj, script, single=len(objects) == 1)
		return context.window_manager.invoke_props_dialog(op, title="Send to egfMan2", confirm_text="Send", width=420)

	def draw(op, context):
		script = get_egf().script
		layout = op.layout
		layout.label(text="Script: %s" % script.name)
		column = layout.column(align=True)
		for item in op.items:
			obj = bpy.data.objects.get(item.name)
			row = column.row(align=True)
			row.prop(item, "target", text=item.name)
			row.label(text=file_extension(obj) if obj else "")
		if script.sources:
			layout.label(text="The script sources:")
			for name, received in script.sources:
				layout.label(text="  " + name)

	def execute(op, context):
		if not op.items:
			# EXEC_DEFAULT: the selected objects with their default files
			objects = send_objects(context)
			for obj in objects:
				item = op.items.add()
				item.name = obj.name
				item.target = default_target(obj, get_egf().script, single=len(objects) == 1)

		# the file of an object is its name with the extension of the object
		targets = {}
		for item in op.items:
			obj = bpy.data.objects.get(item.name)
			if obj is None:
				op.report({"ERROR"}, "No object %s" % item.name)
				return {"CANCELLED"}
			stem = strip_extension(item.target.strip())
			if not stem:
				op.report({"ERROR"}, "%s: no file name" % item.name)
				return {"CANCELLED"}
			target = stem + file_extension(obj)
			if target.lower() in targets:
				op.report({"ERROR"}, "%s and %s are sent as the same file %s" % (targets[target.lower()][0], item.name, target))
				return {"CANCELLED"}
			targets[target.lower()] = (item.name, target)

		if context.mode != "OBJECT":
			bpy.ops.object.mode_set(mode="OBJECT")		# the mesh of Edit Mode is not complete

		# every object is checked before anything is sent
		files = []
		for name, target in targets.values():
			obj = bpy.data.objects[name]
			try:
				files.extend(source_files(obj, target))
			except ValueError as error:
				op.report({"ERROR"}, str(error))
				return {"CANCELLED"}

		names = {}
		for name, data in files:
			if name.lower() in names:
				op.report({"ERROR"}, "%s is sent twice: an .esx sends its model too" % name)
				return {"CANCELLED"}
			names[name.lower()] = True

		for name, target in targets.values():
			bpy.data.objects[name][SOURCE_KEY] = target

		get_egf().send(files)
		op.report({"INFO"}, "Sending %s to egfMan2" % ", ".join(name for name, data in files))
		return {"FINISHED"}

	op_class = type(ns.upper() + "_OT_egf_send", (bpy.types.Operator,), {
		"bl_idname": ns + ".egf_send",
		"bl_label": "Send to egfMan2",
		"bl_description": ("Sends the selected objects to the script open in egfMan2 as its source files, "
			"a file per object (.esm model, .esx shape keys with the model, .esa action), as if they "
			"were exported; egfMan2 previews the script with them and writes them on Save"),
		"__annotations__": {
			"items": bpy.props.CollectionProperty(type=item_class, options={"SKIP_SAVE"}),
		},
		"poll": classmethod(poll),
		"invoke": invoke,
		"draw": draw,
		"execute": execute,
	})
	return (item_class, op_class)


def draw_status(layout, egf):
	for line in egf.status_lines():
		layout.label(text=line)


def draw_commands(layout, ns):
	layout.operator_context = "INVOKE_DEFAULT"
	layout.operator(ns + ".egf_send", icon="EXPORT")
