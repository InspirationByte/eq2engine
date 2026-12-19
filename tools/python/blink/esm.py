"""Binary ESM2 / ESX2 / ESA2: the model, shape key and animation sources of the EGF tools (numpy).

The layout is the one of eq2engine shared/egf/dsm_esm_loader (`WriteESM` / `ReadESM` and the ESX,
ESA pair); eq2engine/docs/tools_overview.md describes it. A lump file: the header (identifier,
version, lump count), then each lump as (type, size) and its data, little-endian. A string is an
int32 length and the bytes, an array an int32 count and the items. Readers skip the lump types they
don't know, so a new data stream is a new lump type.

The data here is what the engine `DSModel`, `DSShapeData` and `DSAnimData` hold, no coordinates are
converted: the application fills it the way the engine loaders do.
"""

import struct

ESM_IDENT = b"ESM2"
ESX_IDENT = b"ESX2"
ESA_IDENT = b"ESA2"
VERSION = 1

# lump types (EESMBinaryLump)
LUMP_BONES = 0			# int count, per bone: name, parent name, int index, int parent, position, angles
LUMP_MESH = 1			# starts a mesh: material name, int vertex count; the stream lumps after it fill it
LUMP_POSITIONS = 2		# array of float3
LUMP_NORMALS = 3		# array of float3
LUMP_TEXCOORDS = 4		# array of float2
LUMP_COLORS = 5			# array of float4 (MColor)
LUMP_WEIGHTS = 6		# per vertex: uint8 count, (int32 bone, float weight)[count]
LUMP_VERTEX_IDS = 7		# array of int32
LUMP_INDICES = 8		# array of int32
LUMP_ESX_REFERENCE = 9	# reference model name
LUMP_ESX_SHAPE_KEY = 10	# name, int time, array of SHAPE_VERT
LUMP_ESA_FRAMES = 11	# int bone count, per bone an array of (position, angles) frames

MAX_WEIGHTS = 48		# DSWeightList capacity


def _dtypes():
	import numpy
	weight = numpy.dtype([("bone", "<i4"), ("weight", "<f4")])
	shape_vert = numpy.dtype([("position", "<f4", 3), ("normal", "<f4", 3), ("vertex_id", "<i4")])
	return weight, shape_vert


class Bone:
	"""A `DSBone`: index is its place in the list, parent the parent index or -1."""
	__slots__ = ("name", "parent_name", "index", "parent", "position", "angles")

	def __init__(self, name, parent_name="", index=0, parent=-1, position=(0.0, 0.0, 0.0), angles=(0.0, 0.0, 0.0)):
		self.name = name
		self.parent_name = parent_name
		self.index = index
		self.parent = parent
		self.position = tuple(position)
		self.angles = tuple(angles)


class ModelMesh:
	"""A `DSMesh`: numpy arrays per vertex and the triangle indices.

	A stream that is None is not written, the engine keeps the `DSVertex` default for it.
	weight_counts (n,) uint8 and weights (sum of the counts,) `WEIGHT` go together: the weights of
	each vertex in turn.
	"""
	__slots__ = ("material", "positions", "normals", "texcoords", "colors", "weight_counts", "weights", "vertex_ids", "indices")

	def __init__(self, material, positions, indices, normals=None, texcoords=None, colors=None,
			weight_counts=None, weights=None, vertex_ids=None):
		self.material = material
		self.positions = positions
		self.normals = normals
		self.texcoords = texcoords
		self.colors = colors
		self.weight_counts = weight_counts
		self.weights = weights
		self.vertex_ids = vertex_ids
		self.indices = indices


class Model:
	"""A `DSModel`: bones and meshes."""
	__slots__ = ("bones", "meshes")

	def __init__(self, bones=None, meshes=None):
		self.bones = bones if bones is not None else []
		self.meshes = meshes if meshes is not None else []


class ShapeKey:
	"""A `DSShapeKey`: verts is a (n,) `SHAPE_VERT` array."""
	__slots__ = ("name", "time", "verts")

	def __init__(self, name, time, verts):
		self.name = name
		self.time = time
		self.verts = verts


class ShapeData:
	"""A `DSShapeData`: the reference model name and the shape keys."""
	__slots__ = ("reference", "keys")

	def __init__(self, reference="", keys=None):
		self.reference = reference
		self.keys = keys if keys is not None else []


class Animation:
	"""A `DSAnimData` with its skeleton: frames has a (k, 6) float32 array (position, angles) per bone."""
	__slots__ = ("bones", "frames")

	def __init__(self, bones=None, frames=None):
		self.bones = bones if bones is not None else []
		self.frames = frames if frames is not None else []


#------------------------------------------------------------------------------
# writing

class _Writer:
	def __init__(self):
		self.data = bytearray()
		self.num_lumps = 0
		self._lump_start = None

	def begin(self, lump_type):
		assert self._lump_start is None
		self._lump_start = len(self.data)
		self.data += struct.pack("<ii", lump_type, 0)

	def end(self):
		size = len(self.data) - self._lump_start - 8
		struct.pack_into("<i", self.data, self._lump_start + 4, size)
		self._lump_start = None
		self.num_lumps += 1

	def pack(self, fmt, *values):
		self.data += struct.pack("<" + fmt, *values)

	def string(self, value):
		data = value.encode("utf-8")
		self.pack("i", len(data))
		self.data += data

	def array(self, values, dtype, components=1):
		"""An int32 count and the items; values is a numpy array or a list of items."""
		import numpy
		items = numpy.ascontiguousarray(values, dtype=dtype)
		if components > 1:
			items = items.reshape(-1, components)
		self.pack("i", len(items))
		self.data += items.tobytes()

	def bones(self, bones):
		self.begin(LUMP_BONES)
		self.pack("i", len(bones))
		for bone in bones:
			self.string(bone.name)
			self.string(bone.parent_name)
			self.pack("ii3f3f", bone.index, bone.parent, *bone.position, *bone.angles)
		self.end()

	def finish(self, ident):
		return ident + struct.pack("<ii", VERSION, self.num_lumps) + bytes(self.data)


def _weights_bytes(counts, weights):
	"""The WEIGHTS lump data: per vertex the uint8 count and its weights."""
	import numpy
	weight_dtype, _ = _dtypes()
	counts = numpy.ascontiguousarray(counts, dtype=numpy.uint8)
	weights = numpy.ascontiguousarray(weights, dtype=weight_dtype)
	if int(counts.max(initial=0)) > MAX_WEIGHTS:
		raise ValueError("more than %d weights on a vertex" % MAX_WEIGHTS)
	if int(counts.sum(dtype=numpy.int64)) != len(weights):
		raise ValueError("the weight counts don't match the weights")

	weight_size = weight_dtype.itemsize
	record_sizes = 1 + counts.astype(numpy.int64) * weight_size
	record_starts = numpy.concatenate(([0], numpy.cumsum(record_sizes)[:-1])) if len(counts) else numpy.zeros(0, numpy.int64)

	out = numpy.empty(int(record_sizes.sum()), dtype=numpy.uint8)
	out[record_starts] = counts

	# the byte offsets of each weight: its vertex record start + 1 + its place in the vertex * size
	vertex_of_weight = numpy.repeat(numpy.arange(len(counts)), counts)
	first_weight = numpy.concatenate(([0], numpy.cumsum(counts, dtype=numpy.int64)[:-1])) if len(counts) else numpy.zeros(0, numpy.int64)
	place = numpy.arange(len(weights)) - first_weight[vertex_of_weight]
	weight_starts = record_starts[vertex_of_weight] + 1 + place * weight_size
	out[(weight_starts[:, None] + numpy.arange(weight_size)).ravel()] = weights.view(numpy.uint8)
	return out.tobytes()


def write_esm(model):
	"""The ESM2 bytes of a Model."""
	import numpy

	writer = _Writer()
	writer.bones(model.bones)
	for mesh in model.meshes:
		num_verts = len(mesh.positions)
		writer.begin(LUMP_MESH)
		writer.string(mesh.material)
		writer.pack("i", num_verts)
		writer.end()

		streams = (
			(LUMP_POSITIONS, mesh.positions, numpy.float32, 3),
			(LUMP_NORMALS, mesh.normals, numpy.float32, 3),
			(LUMP_TEXCOORDS, mesh.texcoords, numpy.float32, 2),
			(LUMP_COLORS, mesh.colors, numpy.float32, 4),
		)
		for lump_type, values, dtype, components in streams:
			if values is None:
				continue
			if len(values) != num_verts:
				raise ValueError("a stream of mesh '%s' doesn't have a value per vertex" % mesh.material)
			writer.begin(lump_type)
			writer.array(values, dtype, components)
			writer.end()

		if mesh.weight_counts is not None:
			if len(mesh.weight_counts) != num_verts:
				raise ValueError("the weights of mesh '%s' are not per vertex" % mesh.material)
			writer.begin(LUMP_WEIGHTS)
			writer.data += _weights_bytes(mesh.weight_counts, mesh.weights)
			writer.end()

		if mesh.vertex_ids is not None:
			if len(mesh.vertex_ids) != num_verts:
				raise ValueError("the vertex ids of mesh '%s' are not per vertex" % mesh.material)
			writer.begin(LUMP_VERTEX_IDS)
			writer.array(mesh.vertex_ids, numpy.int32)
			writer.end()

		if len(mesh.indices):
			writer.begin(LUMP_INDICES)
			writer.array(mesh.indices, numpy.int32)
			writer.end()

	return writer.finish(ESM_IDENT)


def write_esx(shape_data):
	"""The ESX2 bytes of a ShapeData."""
	_, shape_vert = _dtypes()

	writer = _Writer()
	writer.begin(LUMP_ESX_REFERENCE)
	writer.string(shape_data.reference)
	writer.end()
	for key in shape_data.keys:
		writer.begin(LUMP_ESX_SHAPE_KEY)
		writer.string(key.name)
		writer.pack("i", key.time)
		writer.array(key.verts, shape_vert)
		writer.end()
	return writer.finish(ESX_IDENT)


def write_esa(animation):
	"""The ESA2 bytes of an Animation; frames has an array per bone."""
	import numpy

	if len(animation.frames) != len(animation.bones):
		raise ValueError("the animation has %d frame arrays for %d bones" % (len(animation.frames), len(animation.bones)))

	writer = _Writer()
	writer.bones(animation.bones)
	writer.begin(LUMP_ESA_FRAMES)
	writer.pack("i", len(animation.frames))
	for frames in animation.frames:
		writer.array(frames, numpy.float32, 6)
	writer.end()
	return writer.finish(ESA_IDENT)


#------------------------------------------------------------------------------
# reading

class _LumpReader:
	def __init__(self, data, pos, end):
		self.data = data
		self.pos = pos
		self.end = end

	def unpack(self, fmt):
		layout = struct.Struct("<" + fmt)
		if self.pos + layout.size > self.end:
			raise ValueError("a lump is shorter than its data")
		values = layout.unpack_from(self.data, self.pos)
		self.pos += layout.size
		return values

	def int32(self):
		return self.unpack("i")[0]

	def string(self):
		length = self.int32()
		if length < 0 or self.pos + length > self.end:
			raise ValueError("a string is out of its lump")
		value = bytes(self.data[self.pos:self.pos + length]).decode("utf-8", "replace")
		self.pos += length
		return value

	def items(self, dtype, count):
		import numpy
		dtype = numpy.dtype(dtype)
		if count < 0 or self.pos + count * dtype.itemsize > self.end:
			raise ValueError("an array is out of its lump")
		values = numpy.frombuffer(self.data, dtype=dtype, count=count, offset=self.pos).copy()
		self.pos += count * dtype.itemsize
		return values

	def array(self, dtype, components=1):
		values = self.items(dtype, self.int32() * components)
		return values.reshape(-1, components) if components > 1 else values

	def bones(self):
		bones = []
		for _ in range(self.int32()):
			name = self.string()
			parent_name = self.string()
			index, parent, *rest = self.unpack("ii3f3f")
			bones.append(Bone(name, parent_name, index, parent, rest[0:3], rest[3:6]))
		return bones


def _lumps(data, ident):
	"""(type, reader) of each lump of the bytes."""
	if len(data) < 12 or bytes(data[0:4]) != ident:
		raise ValueError("not %s data" % ident.decode())
	version, num_lumps = struct.unpack_from("<ii", data, 4)
	if version != VERSION:
		raise ValueError("unknown %s version %d" % (ident.decode(), version))

	pos = 12
	for _ in range(num_lumps):
		if pos + 8 > len(data):
			raise ValueError("a lump is out of the data")
		lump_type, size = struct.unpack_from("<ii", data, pos)
		pos += 8
		if size < 0 or pos + size > len(data):
			raise ValueError("a lump is out of the data")
		yield lump_type, _LumpReader(data, pos, pos + size)
		pos += size


def read_esm(data):
	"""The Model of ESM2 bytes."""
	import numpy
	weight_dtype, _ = _dtypes()

	model = Model()
	mesh = None
	num_verts = 0
	streams = {
		LUMP_POSITIONS: ("positions", numpy.float32, 3),
		LUMP_NORMALS: ("normals", numpy.float32, 3),
		LUMP_TEXCOORDS: ("texcoords", numpy.float32, 2),
		LUMP_COLORS: ("colors", numpy.float32, 4),
		LUMP_VERTEX_IDS: ("vertex_ids", numpy.int32, 1),
		LUMP_INDICES: ("indices", numpy.int32, 1),
	}
	for lump_type, reader in _lumps(data, ESM_IDENT):
		if lump_type == LUMP_BONES:
			model.bones = reader.bones()
		elif lump_type == LUMP_MESH:
			material = reader.string()
			num_verts = reader.int32()
			mesh = ModelMesh(material, numpy.zeros((num_verts, 3), numpy.float32), numpy.zeros(0, numpy.int32))
			model.meshes.append(mesh)
		elif lump_type in streams or lump_type == LUMP_WEIGHTS:
			if mesh is None:
				raise ValueError("a mesh stream before its mesh")
			if lump_type == LUMP_WEIGHTS:
				counts = numpy.zeros(num_verts, numpy.uint8)
				weights = []
				for i in range(num_verts):
					counts[i] = reader.unpack("B")[0]
					weights.append(reader.items(weight_dtype, int(counts[i])))
				mesh.weight_counts = counts
				mesh.weights = numpy.concatenate(weights) if weights else numpy.zeros(0, weight_dtype)
			else:
				name, dtype, components = streams[lump_type]
				values = reader.array(dtype, components)
				if lump_type != LUMP_INDICES and len(values) != num_verts:
					raise ValueError("a stream of mesh '%s' doesn't have a value per vertex" % mesh.material)
				setattr(mesh, name, values)
	return model


def read_esx(data):
	"""The ShapeData of ESX2 bytes."""
	_, shape_vert = _dtypes()

	shape_data = ShapeData()
	for lump_type, reader in _lumps(data, ESX_IDENT):
		if lump_type == LUMP_ESX_REFERENCE:
			shape_data.reference = reader.string()
		elif lump_type == LUMP_ESX_SHAPE_KEY:
			name = reader.string()
			time = reader.int32()
			shape_data.keys.append(ShapeKey(name, time, reader.array(shape_vert)))
	return shape_data


def read_esa(data):
	"""The Animation of ESA2 bytes."""
	import numpy

	animation = Animation()
	for lump_type, reader in _lumps(data, ESA_IDENT):
		if lump_type == LUMP_BONES:
			animation.bones = reader.bones()
		elif lump_type == LUMP_ESA_FRAMES:
			animation.frames = [reader.array(numpy.float32, 6) for _ in range(reader.int32())]
	return animation


def __getattr__(name):
	# WEIGHT and SHAPE_VERT need numpy, the module imports without it
	if name == "WEIGHT":
		return _dtypes()[0]
	if name == "SHAPE_VERT":
		return _dtypes()[1]
	raise AttributeError(name)
