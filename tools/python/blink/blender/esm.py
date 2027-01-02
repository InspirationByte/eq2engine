"""The ESM2 / ESX2 / ESA2 data (`blink.esm`) of Blender objects, as the engine FBX loader makes it.

The engine compiles EGF from `DSModel`, `DSShapeData` and `DSAnimData`; the FBX loader
(shared/egf/dsm_fbx_loader.cpp) fills them from a file of the Blender FBX exporter with the axes the
EGF sources are exported with: forward Z, up Y (the file has CoordAxisSign -1, the loader mirrors X).
This module fills the same data straight from the Blender scene:

- coordinates: Blender (x, y, z) is (-x, z, y), the FBX space of the export (`AXES`); the loader
  mirrors X of the mesh coordinates before the object transform (`MIRROR`), reverses the triangles
  and mirrors the bone and animation transforms (`mirror_bone`); meshes are in world space;
- a mesh object is a Model, a ModelMesh per material, a vertex per triangle corner (the UVs, normals
  and colors stay per corner), vertex_ids are the Blender vertex indices, V is 1 - v;
- the bones are the armature bones in their order (the FBX clusters); a bone is relative to its
  parent, a root bone is in world space; the angles are `EulerMatrixXYZ` of the engine matrix;
- the weights of a vertex are its bone vertex groups, sorted and balanced like
  `SortAndBalanceBones` (4 bones at most, the ones under 0.05 dropped, the sum is 1);
- shape keys are the vertices that differ from the relative key, with the position and normal
  differences;
- an animation frame of a bone is its pose relative to the rest pose (Blender `matrix_basis` with
  the constraints evaluated), sampled like the loader resamples an FBX take.

The rest pose is the armature object at its current transform; the motion of the armature object
relative to it during an action goes to the root bones, as the FBX take has it.
"""

import math

import bpy
import numpy

from .. import esm


# Blender to the FBX space of the export with forward Z, up Y: (x, y, z) -> (-x, z, y)
AXES = numpy.array([[-1.0, 0.0, 0.0], [0.0, 0.0, 1.0], [0.0, 1.0, 0.0]])

# the X mirror of the loader for CoordAxisSign -1 (FixOrient), applied to the mesh coordinates
MIRROR = numpy.diag([-1.0, 1.0, 1.0])

MAX_WEIGHTS = 4			# MAX_MODEL_VERTEX_WEIGHTS
MIN_WEIGHT = 0.05		# SortAndBalanceBones
_FLT_EPSILON = 1.1920929e-07


def _axes4():
	m = numpy.identity(4)
	m[:3, :3] = AXES
	return m


def _matrix(m):
	return numpy.array(m, dtype=numpy.float64)


def euler_xyz(rows):
	"""`EulerMatrixXYZ` of the rows of an engine (row-vector) 3x3 rotation."""
	angle_y = -math.asin(max(-1.0, min(1.0, rows[0][2])))
	c = math.cos(angle_y)
	if c * 8192.0 > _FLT_EPSILON:
		angle_x = math.atan2(-rows[1][2] / c, rows[2][2] / c)
		angle_z = math.atan2(-rows[0][1] / c, rows[0][0] / c)
	else:
		angle_x = 0.0
		angle_z = math.atan2(rows[1][0], rows[1][1])
	return (-angle_x, angle_y, -angle_z)


def position_angles(m):
	"""The position and angles of a Blender (column-vector) 4x4 matrix in the engine form, mirrored
	in X as the loader mirrors the bones and the animation frames (`mirror_bone`)."""
	m = _matrix(m)
	return mirror_bone(tuple(m[:3, 3]), euler_xyz(m[:3, :3].T))


def mirror_bone(position, angles):
	"""The loader mirror of a bone or frame transform for CoordAxisSign -1: the position X and the
	angles Y and Z change their sign."""
	return (-position[0], position[1], position[2]), (angles[0], -angles[1], -angles[2])


def balance_weights(bones, weights, max_count=MAX_WEIGHTS, min_weight=MIN_WEIGHT):
	"""`SortAndBalanceBones`: the (bones, weights) a vertex keeps."""
	bones = list(bones)
	weights = list(weights)
	count = len(bones)
	if not count:
		return [], []

	# collapse the duplicate bones into the first one
	for i in range(count - 1):
		for j in range(i + 1, count):
			if bones[i] == bones[j]:
				weights[i] += weights[j]
				weights[j] = 0.0

	# the stable sort the bubble sort gives, heaviest first
	order = sorted(range(count), key=lambda i: -weights[i])
	bones = [bones[i] for i in order]
	weights = [weights[i] for i in order]

	while count > 1 and weights[count - 1] < min_weight:
		count -= 1
	count = min(count, max_count)
	bones = bones[:count]
	weights = weights[:count]

	total = sum(weights)
	if total <= 0.0:
		weights = [1.0 / count] * count
	else:
		weights = [w / total for w in weights]
	return bones, weights


#------------------------------------------------------------------------------
# skeleton

def skeleton_bones(armature):
	"""The `esm.Bone` list of an armature object: its bones in order, at rest."""
	world = _axes4() @ _matrix(armature.matrix_world)
	bones = []
	names = [bone.name for bone in armature.data.bones]
	for bone in armature.data.bones:
		if bone.parent:
			local = numpy.linalg.inv(_matrix(bone.parent.matrix_local)) @ _matrix(bone.matrix_local)
		else:
			local = world @ _matrix(bone.matrix_local)
		position, angles = position_angles(local)
		parent = names.index(bone.parent.name) if bone.parent else -1
		bones.append(esm.Bone(bone.name, bone.parent.name if bone.parent else "", len(bones), parent, position, angles))
	return bones


#------------------------------------------------------------------------------
# model

class _RestMesh:
	"""with: the evaluated mesh of the object with its modifiers except the armature ones (the rest
	pose) and without the shape keys (the basis, like FBX); the object is restored on exit."""

	def __init__(self, obj, depsgraph):
		self.obj = obj
		self.depsgraph = depsgraph
		self.disabled = [mod for mod in obj.modifiers if mod.type == 'ARMATURE' and mod.show_viewport]
		self.shape_state = (obj.show_only_shape_key, obj.active_shape_key_index)
		self.evaluated = None

	def __enter__(self):
		for mod in self.disabled:
			mod.show_viewport = False
		if self.obj.data.shape_keys:
			self.obj.show_only_shape_key = True
			self.obj.active_shape_key_index = 0
		self.depsgraph.update()
		self.evaluated = self.obj.evaluated_get(self.depsgraph)
		return self.evaluated.to_mesh()

	def __exit__(self, *exc):
		if self.evaluated is not None:
			self.evaluated.to_mesh_clear()
		for mod in self.disabled:
			mod.show_viewport = True
		self.obj.show_only_shape_key, self.obj.active_shape_key_index = self.shape_state
		self.depsgraph.update()
		return False


def _vertex_weights(obj, mesh, armature):
	"""Per vertex the balanced (bones, weights) of the bone vertex groups."""
	bone_index = {bone.name: i for i, bone in enumerate(armature.data.bones)}
	group_bone = {group.index: bone_index[group.name] for group in obj.vertex_groups if group.name in bone_index}

	result = []
	for vert in mesh.vertices:
		bones = []
		weights = []
		for elem in vert.groups:
			bone = group_bone.get(elem.group)
			if bone is not None and elem.weight > 0.0:
				bones.append(bone)
				weights.append(elem.weight)
		result.append(balance_weights(bones, weights))
	return result


def _corner_colors(mesh):
	"""The first color attribute as sRGB floats per corner, None without one."""
	if not len(mesh.color_attributes):
		return None
	attribute = mesh.color_attributes[0]
	values = numpy.empty(len(attribute.data) * 4, numpy.float32)
	attribute.data.foreach_get("color_srgb", values)
	values = values.reshape(-1, 4)
	if attribute.domain == 'POINT':
		loop_verts = numpy.empty(len(mesh.loops), numpy.int32)
		mesh.loops.foreach_get("vertex_index", loop_verts)
		values = values[loop_verts]
	return values


def model_from_object(obj, armature=None, depsgraph=None):
	"""The `esm.Model` and the `esm.ShapeData` (None without shape keys) of a mesh object.

	armature: the armature of the bones and weights, by default the one of its Armature modifier.
	"""
	if armature is None:
		armature = obj.find_armature()
	if depsgraph is None:
		depsgraph = bpy.context.evaluated_depsgraph_get()

	with _RestMesh(obj, depsgraph) as mesh:
		world = _axes4() @ _matrix(obj.matrix_world)
		# the loader mirrors the mesh coordinates, then transforms them by the object
		linear = world[:3, :3] @ MIRROR
		normal_rotation = (world[:3, :3] / numpy.linalg.norm(world[:3, :3], axis=0)) @ MIRROR		# the loader normalizes the matrix rows

		mesh.calc_loop_triangles()
		num_tris = len(mesh.loop_triangles)
		tri_loops = numpy.empty(num_tris * 3, numpy.int32)
		mesh.loop_triangles.foreach_get("loops", tri_loops)
		tri_loops = tri_loops.reshape(-1, 3)[:, ::-1].ravel()		# the mirror reverses the triangles
		tri_materials = numpy.empty(num_tris, numpy.int32)
		mesh.loop_triangles.foreach_get("material_index", tri_materials)

		loop_verts = numpy.empty(len(mesh.loops), numpy.int32)
		mesh.loops.foreach_get("vertex_index", loop_verts)

		positions = numpy.empty(len(mesh.vertices) * 3, numpy.float32)
		mesh.vertices.foreach_get("co", positions)
		positions = positions.reshape(-1, 3) @ linear.T + world[:3, 3]

		normals = numpy.empty(len(mesh.loops) * 3, numpy.float32)
		mesh.corner_normals.foreach_get("vector", normals)
		normals = normals.reshape(-1, 3) @ normal_rotation.T

		texcoords = None
		if len(mesh.uv_layers):
			texcoords = numpy.empty(len(mesh.loops) * 2, numpy.float32)
			mesh.uv_layers[0].data.foreach_get("uv", texcoords)
			texcoords = texcoords.reshape(-1, 2)
			texcoords[:, 1] = 1.0 - texcoords[:, 1]

		colors = _corner_colors(mesh)
		weights = _vertex_weights(obj, mesh, armature) if armature else None

		meshes = []
		for material_index in numpy.unique(tri_materials):
			corners = tri_loops.reshape(-1, 3)[tri_materials == material_index].ravel()
			verts = loop_verts[corners]
			material = obj.material_slots[material_index].material if material_index < len(obj.material_slots) else None

			model_mesh = esm.ModelMesh(material.name if material else "", positions[verts].astype(numpy.float32),
				numpy.arange(len(corners), dtype=numpy.int32),
				normals=normals[corners].astype(numpy.float32), vertex_ids=verts.astype(numpy.int32))
			if texcoords is not None:
				model_mesh.texcoords = texcoords[corners]
			if colors is not None:
				model_mesh.colors = colors[corners]
			if weights is not None:
				vertex_weights = [weights[v] for v in verts]
				model_mesh.weight_counts = numpy.array([len(b) for b, _ in vertex_weights], numpy.uint8)
				model_mesh.weights = numpy.array([pair for b, w in vertex_weights for pair in zip(b, w)], dtype=esm.WEIGHT)
			meshes.append(model_mesh)

		model = esm.Model(skeleton_bones(armature) if armature else [], meshes)
		shape_data = _shape_data(obj, linear, normal_rotation)
		return model, shape_data


def _shape_data(obj, linear, normal_rotation, threshold=1e-6, normal_threshold=1e-4):
	"""The shape keys of the object mesh: the vertices whose position or normal differs from the
	relative key (the FBX exporter test)."""
	shape_keys = obj.data.shape_keys
	if not shape_keys or len(shape_keys.key_blocks) < 2:
		return None

	cache = {}

	def co_normals(key):
		if key.name not in cache:
			cos = numpy.empty(len(key.points) * 3, numpy.float32)
			key.points.foreach_get("co", cos)
			normals = numpy.array(key.normals_vertex_get(), numpy.float32)
			cache[key.name] = (cos.reshape(-1, 3), normals.reshape(-1, 3))
		return cache[key.name]

	shape_data = esm.ShapeData(obj.name)
	for key in shape_keys.key_blocks[1:]:
		verts = numpy.zeros(0, dtype=esm.SHAPE_VERT)
		if key.relative_key != key:
			cos, normals = co_normals(key)
			ref_cos, ref_normals = co_normals(key.relative_key)
			similar = numpy.isclose(cos, ref_cos, rtol=threshold, atol=0.0) & numpy.isclose(normals, ref_normals, rtol=threshold, atol=normal_threshold)
			changed = numpy.flatnonzero(~numpy.all(similar, axis=1))
			verts = numpy.zeros(len(changed), dtype=esm.SHAPE_VERT)
			verts["position"] = (cos[changed] - ref_cos[changed]) @ linear.T		# a difference has no translation
			verts["normal"] = (normals[changed] - ref_normals[changed]) @ normal_rotation.T
			verts["vertex_id"] = changed
		shape_data.keys.append(esm.ShapeKey(key.name, 0, verts))
	return shape_data


#------------------------------------------------------------------------------
# animation

def animation_from_action(armature, action, frame_start=None, frame_end=None, scene=None, num_frames=None):
	"""The `esm.Animation` of an action on an armature object.

	The frames are sampled like the loader resamples an FBX take of [frame_start, frame_end]:
	max(round(frame_end - frame_start), 2) samples spread evenly over it (subframes in between), or
	num_frames samples.
	The range is the action frame range by default. The armature action and frame are restored.
	"""
	scene = scene or bpy.context.scene
	if frame_start is None or frame_end is None:
		frame_start, frame_end = action.frame_range

	duration = frame_end - frame_start
	if num_frames is None:
		num_frames = max(int(duration + 0.5), 2)

	anim_data = armature.animation_data or armature.animation_data_create()
	saved_action = anim_data.action
	saved_slot = anim_data.action_slot
	saved_frame = (scene.frame_current, scene.frame_subframe)

	bones = armature.data.bones
	rest_inv = []
	for bone in bones:
		rest = _matrix(bone.matrix_local)
		if bone.parent:
			rest = numpy.linalg.inv(_matrix(bone.parent.matrix_local)) @ rest
		rest_inv.append(numpy.linalg.inv(rest))

	# the root bones move with the armature object relative to its transform now (the rest one)
	rest_world_inv = numpy.linalg.inv(_matrix(armature.matrix_world))

	frames = [numpy.empty((num_frames, 6), numpy.float32) for _ in bones]
	try:
		anim_data.action = action
		if anim_data.action_slot is None and anim_data.action_suitable_slots:
			anim_data.action_slot = anim_data.action_suitable_slots[0]		# an action of another object
		for i in range(num_frames):
			frame = frame_start + duration * i / (num_frames - 1)
			scene.frame_set(int(math.floor(frame)), subframe=frame - math.floor(frame))
			pose_bones = armature.pose.bones
			object_motion = rest_world_inv @ _matrix(armature.matrix_world)
			for j, bone in enumerate(bones):
				pose = _matrix(pose_bones[bone.name].matrix)
				if bone.parent:
					pose = numpy.linalg.inv(_matrix(pose_bones[bone.parent.name].matrix)) @ pose
				else:
					pose = object_motion @ pose
				position, angles = position_angles(rest_inv[j] @ pose)
				frames[j][i, 0:3] = position
				frames[j][i, 3:6] = angles
	finally:
		anim_data.action = saved_action
		if saved_action is not None:
			anim_data.action_slot = saved_slot
		scene.frame_set(saved_frame[0], subframe=saved_frame[1])

	return esm.Animation(skeleton_bones(armature), frames)
