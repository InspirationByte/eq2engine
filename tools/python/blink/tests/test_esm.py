"""blink.esm: ESM2 / ESX2 / ESA2 writing and reading (numpy, no Blender)."""

import struct
import unittest

try:
	import numpy
except ImportError:
	numpy = None

from blink import esm


def _bones():
	return [esm.Bone("root", "", 0, -1, (0, 1, 2), (0.1, 0.2, 0.3)), esm.Bone("child", "root", 1, 0, (1, 0, 0), (0, 0, 0))]


@unittest.skipIf(numpy is None, "numpy is not installed")
class ESMTests(unittest.TestCase):
	def _mesh(self):
		counts = numpy.array([0, 1, 2], numpy.uint8)
		weights = numpy.array([(0, 1.0), (0, 0.25), (1, 0.75)], dtype=esm.WEIGHT)
		return esm.ModelMesh("models/test", numpy.arange(9, dtype=numpy.float32).reshape(3, 3), numpy.array([0, 1, 2], numpy.int32),
			normals=numpy.ones((3, 3), numpy.float32), texcoords=numpy.zeros((3, 2), numpy.float32),
			colors=numpy.full((3, 4), 0.5, numpy.float32), weight_counts=counts, weights=weights,
			vertex_ids=numpy.array([7, 8, 9], numpy.int32))

	def test_esm_round_trip(self):
		model = esm.Model(_bones(), [self._mesh(), esm.ModelMesh("other", numpy.zeros((1, 3), numpy.float32), numpy.zeros(0, numpy.int32))])
		data = esm.write_esm(model)
		self.assertEqual(data[0:4], b"ESM2")
		self.assertEqual(struct.unpack_from("<ii", data, 4)[0], esm.VERSION)

		back = esm.read_esm(data)
		self.assertEqual([(b.name, b.parent_name, b.index, b.parent) for b in back.bones], [("root", "", 0, -1), ("child", "root", 1, 0)])
		numpy.testing.assert_allclose(back.bones[0].angles, (0.1, 0.2, 0.3), rtol=1e-6)

		mesh = back.meshes[0]
		self.assertEqual(mesh.material, "models/test")
		numpy.testing.assert_array_equal(mesh.positions, model.meshes[0].positions)
		numpy.testing.assert_array_equal(mesh.weight_counts, [0, 1, 2])
		numpy.testing.assert_array_equal(mesh.weights["bone"], [0, 0, 1])
		numpy.testing.assert_allclose(mesh.weights["weight"], [1.0, 0.25, 0.75])
		numpy.testing.assert_array_equal(mesh.vertex_ids, [7, 8, 9])

		# the missing streams are not written
		other = back.meshes[1]
		self.assertIsNone(other.normals)
		self.assertIsNone(other.weight_counts)
		self.assertEqual(len(other.indices), 0)

		self.assertEqual(esm.write_esm(back), data)

	def test_weights_layout(self):
		# per vertex: uint8 count, then (int32 bone, float weight) per weight
		data = esm._weights_bytes(numpy.array([2, 0, 1], numpy.uint8),
			numpy.array([(1, 0.5), (2, 0.5), (3, 1.0)], dtype=esm.WEIGHT))
		self.assertEqual(data, struct.pack("<BififBBif", 2, 1, 0.5, 2, 0.5, 0, 1, 3, 1.0))

	def test_bad_weights(self):
		mesh = self._mesh()
		mesh.weights = mesh.weights[:2]
		with self.assertRaises(ValueError):
			esm.write_esm(esm.Model(_bones(), [mesh]))

	def test_unknown_lump_skipped(self):
		data = bytearray(esm.write_esm(esm.Model(_bones())))
		struct.pack_into("<i", data, 8, 2)		# one more lump
		data += struct.pack("<ii", 1000, 4) + b"skip"
		self.assertEqual(len(esm.read_esm(bytes(data)).bones), 2)

	def test_esx_round_trip(self):
		verts = numpy.zeros(2, dtype=esm.SHAPE_VERT)
		verts["position"] = [[1, 2, 3], [4, 5, 6]]
		verts["vertex_id"] = [5, 6]
		shape_data = esm.ShapeData("reference.esm", [esm.ShapeKey("smile", 3, verts)])
		data = esm.write_esx(shape_data)
		self.assertEqual(data[0:4], b"ESX2")

		back = esm.read_esx(data)
		self.assertEqual(back.reference, "reference.esm")
		self.assertEqual((back.keys[0].name, back.keys[0].time), ("smile", 3))
		numpy.testing.assert_array_equal(back.keys[0].verts, verts)
		self.assertEqual(esm.write_esx(back), data)

	def test_esa_round_trip(self):
		frames = [numpy.arange(12, dtype=numpy.float32).reshape(2, 6), numpy.zeros((2, 6), numpy.float32)]
		data = esm.write_esa(esm.Animation(_bones(), frames))
		self.assertEqual(data[0:4], b"ESA2")

		back = esm.read_esa(data)
		self.assertEqual(len(back.bones), 2)
		numpy.testing.assert_array_equal(back.frames[0], frames[0])
		self.assertEqual(esm.write_esa(back), data)

		with self.assertRaises(ValueError):
			esm.write_esa(esm.Animation(_bones(), frames[:1]))

	def test_wrong_identifier(self):
		with self.assertRaises(ValueError):
			esm.read_esm(esm.write_esx(esm.ShapeData()))


if __name__ == "__main__":
	unittest.main()
