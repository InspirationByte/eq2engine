"""The Blender part of the egf protocol of egfMan2 (bpy): Send to egfMan2.

The selected objects are sent to the script open in egfMan2 as source files, the way the EGF tools
read them from an export (`blink.blender.esm`):

- `<name>.esm`: the model of a mesh object (its armature bones and weights);
- `<name>.esx`: the shape keys of a mesh object and its model, `<name>.esm`, which the shapes reference;
- `<name>.esa`: an action of an armature object, a file per checked action (`armature_actions`).

The extension is the kind of the object (`file_extension`), the user gives the name without it,
relative to the source directory of the script; a mesh keeps the last file in `eq_egf_source`, an
action keeps its own.
"""

import bpy

from .. import esm
from . import esm as besm

SOURCE_KEY = "eq_egf_source"
EXTENSIONS = (".esm", ".esx", ".esa")


def source_files(obj, target, action=None):
	"""[(file name, bytes)] of the object for the target file name (an armature: of the action, its
	current one by default); raises ValueError."""
	ext = target[-4:].lower()
	if ext == ".esa":
		if obj.type != "ARMATURE":
			raise ValueError("%s is not an armature" % obj.name)
		if action is None:
			action = obj.animation_data.action if obj.animation_data else None
		if action is None:
			raise ValueError("%s has no action" % obj.name)
		return [(target, esm.write_esa(besm.animation_from_action(obj, action)))]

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


def _action_fcurves(action):
	for layer in action.layers:
		for strip in layer.strips:
			for channelbag in strip.channelbags:
				yield from channelbag.fcurves


def armature_actions(armature):
	"""The actions that animate the bones of the armature, by name, its current action first."""
	bones = {bone.name for bone in armature.data.bones}
	current = armature.animation_data.action if armature.animation_data else None
	actions = []
	for action in bpy.data.actions:
		if action == current:
			continue
		for fcurve in _action_fcurves(action):
			path = fcurve.data_path
			if path.startswith('pose.bones["') and path[12:].split('"]', 1)[0] in bones:
				actions.append(action)
				break
	actions.sort(key=lambda action: action.name)
	return ([current] if current else []) + actions


def _script_source(script, stem, kinds):
	"""The script source of the kinds named stem (the file name), without the extension."""
	names = [name for name, received in script.sources] if script else []
	for kind in kinds:
		for name in names:
			lower = name.lower()
			if lower.endswith(kind) and lower.replace("\\", "/").rsplit("/", 1)[-1][:-len(kind)] == stem.lower():
				return name[:-len(kind)]
	return None


def default_target(obj, script, single=True):
	"""The file name of a mesh without the extension: the last one it was sent as, else of the
	script source of its kind named as the object, else (single: the only object sent) of the first
	script source of its kind, else the object name."""
	target = obj.get(SOURCE_KEY)
	if target:
		return strip_extension(target)
	ext = file_extension(obj)
	kinds = (ext, ".esm") if ext == ".esx" else (ext,)		# the model of the shape keys is a source too
	name = _script_source(script, obj.name, kinds)
	if name is not None:
		return name
	if single and script:
		for kind in kinds:
			for name, received in script.sources:
				if name.lower().endswith(kind):
					return name[:-len(kind)]
	return obj.name


def default_action_target(action, script):
	"""The file name of an action without the extension: the last one it was sent as, else of the
	script source named as the action, else anims/<action>."""
	target = action.get(SOURCE_KEY)
	if target:
		return strip_extension(target)
	name = _script_source(script, action.name, (".esa",))
	return name if name is not None else "anims/" + action.name


def send_objects(context):
	"""The selected meshes and armatures (the active object when none is selected), by name."""
	objects = [obj for obj in context.selected_objects if obj.type in ("MESH", "ARMATURE")]
	active = context.active_object
	if not objects and active is not None and active.type in ("MESH", "ARMATURE"):
		objects = [active]
	return sorted(objects, key=lambda obj: obj.name)


def make_send_classes(ns, get_egf):
	"""The classes of the `<ns>.egf_send` operator (register them in order); get_egf() is the
	`EgfLink` of the addon client. Every selected mesh is sent as its own file, every checked action
	of a selected armature as its own file."""

	item_class = type(ns.upper() + "_PG_egf_send_item", (bpy.types.PropertyGroup,), {
		"__annotations__": {
			"action": bpy.props.StringProperty(name="Action", description="The action of the armature"),
			"send": bpy.props.BoolProperty(name="Send", default=True, description="Send this action"),
			"target": bpy.props.StringProperty(name="File",
				description="The source file name without the extension, relative to the source directory of the "
					"script; the extension of the object is added (.esm, .esx, .esa)"),
		},
	})

	def fill_items(op, context):
		"""An item per mesh, an item per action of an armature (its current one checked)."""
		objects = send_objects(context)
		script = get_egf().script
		op.items.clear()
		for obj in objects:
			if obj.type == "ARMATURE":
				current = obj.animation_data.action if obj.animation_data else None
				for action in armature_actions(obj):
					item = op.items.add()
					item.name = obj.name
					item.action = action.name
					item.send = action == current
					item.target = default_action_target(action, script)
				continue
			item = op.items.add()
			item.name = obj.name
			item.target = default_target(obj, script, single=len(objects) == 1)

	def poll(cls, context):
		egf = get_egf()
		return egf.active and egf.script is not None and egf.script.open and bool(send_objects(context))

	def invoke(op, context, event):
		fill_items(op, context)
		return context.window_manager.invoke_props_dialog(op, title="Send to egfMan2", confirm_text="Send", width=460)

	def draw(op, context):
		script = get_egf().script
		layout = op.layout
		layout.label(text="Script: %s" % script.name)
		column = layout.column(align=True)
		armature = None
		for item in op.items:
			if item.action:
				if item.name != armature:
					armature = item.name
					column.label(text=item.name, icon="ARMATURE_DATA")
				row = column.row(align=True)
				row.prop(item, "send", text=item.action)
				sub = row.row(align=True)
				sub.active = item.send
				sub.prop(item, "target", text="")
				sub.label(text=".esa")
				continue
			armature = None
			obj = bpy.data.objects.get(item.name)
			row = column.row(align=True)
			row.prop(item, "target", text=item.name)
			row.label(text=file_extension(obj) if obj else "")
		listed = {item.name for item in op.items}
		for obj in send_objects(context):
			if obj.name not in listed:
				column.label(text="%s: no actions of its bones" % obj.name, icon="ARMATURE_DATA")
		if not any(item.send for item in op.items):
			layout.label(text="Nothing is checked", icon="ERROR")
		if script.sources:
			layout.label(text="The script sources:")
			for name, received in script.sources:
				layout.label(text="  " + name)

	def execute(op, context):
		if not op.items:
			fill_items(op, context)		# EXEC_DEFAULT: the selected objects with their defaults

		# the file of an item is its name with the extension of the object
		sends = []		# (object, action or None, target)
		targets = {}
		for item in op.items:
			if not item.send:
				continue
			obj = bpy.data.objects.get(item.name)
			if obj is None:
				op.report({"ERROR"}, "No object %s" % item.name)
				return {"CANCELLED"}
			action = None
			label = item.name
			if item.action:
				action = bpy.data.actions.get(item.action)
				label = "%s %s" % (item.name, item.action)
				if action is None:
					op.report({"ERROR"}, "No action %s" % item.action)
					return {"CANCELLED"}
			stem = strip_extension(item.target.strip())
			if not stem:
				op.report({"ERROR"}, "%s: no file name" % label)
				return {"CANCELLED"}
			target = stem + file_extension(obj)
			if target.lower() in targets:
				op.report({"ERROR"}, "%s and %s are sent as the same file %s" % (targets[target.lower()], label, target))
				return {"CANCELLED"}
			targets[target.lower()] = label
			sends.append((obj, action, target))

		if not sends:
			op.report({"ERROR"}, "Nothing to send")
			return {"CANCELLED"}

		if context.mode != "OBJECT":
			bpy.ops.object.mode_set(mode="OBJECT")		# the mesh of Edit Mode is not complete

		# every file is made before anything is sent
		files = []
		for obj, action, target in sends:
			try:
				files.extend(source_files(obj, target, action))
			except ValueError as error:
				op.report({"ERROR"}, str(error))
				return {"CANCELLED"}

		names = {}
		for name, data in files:
			if name.lower() in names:
				op.report({"ERROR"}, "%s is sent twice: an .esx sends its model too" % name)
				return {"CANCELLED"}
			names[name.lower()] = True

		for obj, action, target in sends:
			(action or obj)[SOURCE_KEY] = target

		get_egf().send(files)
		op.report({"INFO"}, "Sending %s to egfMan2" % ", ".join(name for name, data in files))
		return {"FINISHED"}

	op_class = type(ns.upper() + "_OT_egf_send", (bpy.types.Operator,), {
		"bl_idname": ns + ".egf_send",
		"bl_label": "Send to egfMan2",
		"bl_description": ("Sends the selected objects to the script open in egfMan2 as its source files, "
			"a file per mesh (.esm model, .esx shape keys with the model) and per checked action of an "
			"armature (.esa), as if they were exported; egfMan2 previews the script with them and writes "
			"them on Save"),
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
