//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: eqPhysics bullet indexed mesh
//////////////////////////////////////////////////////////////////////////////////

#include <BulletCollision/BroadphaseCollision/btQuantizedBvh.h>

#include "core/core_common.h"
#include "eqBulletIndexedMesh.h"
#include "BulletConvert.h"

static constexpr const float MESH_WELD_DISTANCE				= 0.0001f;		// closer vertices are the same vertex
static constexpr const float MESH_WELD_CELLS_PER_UNIT			= 256.0f;
static constexpr const float MESH_WELD_CELL_BORDER				= 0.04f;		// weld distance in cells and the error of the cell position
static constexpr const float MESH_WELD_CELL_OFFSET				= 0.3f;			// moves round coordinates off the cell borders
static constexpr const float MESH_DEGENERATE_TRIANGLE_AREA2	= 1e-8f;		// squared doubled area
static constexpr const float MESH_FLAT_EDGE_SIN2				= 0.0001f;		// squared sine of the angle between the faces
static constexpr const float MESH_CONVEX_EDGE_ANGLE			= 0.35f;		// radians, convex edges bent more are real edges

CEqBulletIndexedMesh::CEqBulletIndexedMesh(ubyte* vertexBase, int vertexStride, ubyte* indexBase, int indexStride, int numVerts, int numIndices)
	: m_vertexData(vertexBase)
	, m_vertexStride(vertexStride)
	, m_indexData(indexBase)
	, m_triangleIndexStride(indexStride * 3)
	, m_indexType(indexStride == sizeof(short) ? PHY_SHORT : PHY_INTEGER)
	, m_numVerts(numVerts)
	, m_numTriangles(numIndices / 3)
{
}

void CEqBulletIndexedMesh::AddSubpart(int firstIndex, int numIndices, int firstVertex, int numVerts, int materialId)
{
	ASSERT(numIndices > 0);
	ASSERT(numVerts > 0);

	MeshSubPart& newPart = m_subparts.append();
	newPart.indexData = m_indexData + firstIndex / 3 * m_triangleIndexStride;
	newPart.firstTriangle = firstIndex / 3;
	newPart.numTriangles = numIndices / 3;
	newPart.materialId = materialId;
}

void CEqBulletIndexedMesh::getLockedVertexIndexBase(unsigned char** vertexbase, int& numverts, PHY_ScalarType& type, int& stride, unsigned char** indexbase, int& indexstride, int& numfaces, PHY_ScalarType& indicestype, int subpart)
{
	const MeshSubPart& part = m_subparts[subpart];

	type = PHY_FLOAT;
	indicestype = m_indexType;

	(*vertexbase) = m_vertexData;
	(*indexbase) = part.indexData;

	stride = m_vertexStride;
	indexstride = m_triangleIndexStride;
	numverts = m_numVerts;
	numfaces = part.numTriangles;
}

void CEqBulletIndexedMesh::getLockedReadOnlyVertexIndexBase(const unsigned char** vertexbase, int& numverts, PHY_ScalarType& type, int& stride, const unsigned char** indexbase, int& indexstride, int& numfaces, PHY_ScalarType& indicestype, int subpart) const
{
	const MeshSubPart& part = m_subparts[subpart];

	type = PHY_FLOAT;
	indicestype = m_indexType;

	(*vertexbase) = m_vertexData;
	(*indexbase) = part.indexData;

	stride = m_vertexStride;
	indexstride = m_triangleIndexStride;
	numverts = m_numVerts;
	numfaces = part.numTriangles;
}

void CEqBulletIndexedMesh::setPremadeAabb(const btVector3& aabbMin, const btVector3& aabbMax) const
{
	m_premadeAabbMin = aabbMin;
	m_premadeAabbMax = aabbMax;
	m_hasPremadeAabb = true;
}

void CEqBulletIndexedMesh::getPremadeAabb(btVector3* aabbMin, btVector3* aabbMax) const
{
	*aabbMin = m_premadeAabbMin;
	*aabbMax = m_premadeAabbMax;
}

int CEqBulletIndexedMesh::GetTriangleIndex(int subpart, int subpartTriangle) const
{
	return m_subparts[subpart].firstTriangle + subpartTriangle;
}

void CEqBulletIndexedMesh::GroupTriangles(btQuantizedBvh& bvh)
{
	btAlignedObjectArray<btAlignedObjectArray<int>> partTriangles;
	partTriangles.resize(m_subparts.numElem());
	bvh.groupLeafNodes(partTriangles);

	Array<ubyte> oldIndexData(PP_SL);
	for (int i = 0; i < m_subparts.numElem(); ++i)
	{
		const MeshSubPart& part = m_subparts[i];
		ASSERT(partTriangles[i].size() == part.numTriangles);

		oldIndexData.setNum(part.numTriangles * m_triangleIndexStride, false);
		memcpy(oldIndexData.ptr(), part.indexData, oldIndexData.numElem());

		for (int j = 0; j < part.numTriangles; ++j)
			memcpy(part.indexData + j * m_triangleIndexStride, &oldIndexData[partTriangles[i][j] * m_triangleIndexStride], m_triangleIndexStride);
	}
}

// gives one index to the vertices at the same position
class PhysVertexWelder
{
public:
	PhysVertexWelder(int maxVertices)
	{
		m_hashMask = maNextPowerOf2(maxVertices) - 1;
		m_first.setNum(m_hashMask + 1);
		memset(m_first.ptr(), 0xff, m_first.numElem() * sizeof(m_first[0]));
		m_vertices.reserve(maxVertices);
	}

	int GetIndex(const maVec3& position)
	{
		int cell[3];
		int firstOffset[3];
		int lastOffset[3];
		for (int i = 0; i < 3; ++i)
		{
			const float cellPosition = position[i] * MESH_WELD_CELLS_PER_UNIT + MESH_WELD_CELL_OFFSET;
			const float cellFloor = floorf(cellPosition);
			cell[i] = static_cast<int>(cellFloor);
			firstOffset[i] = cellPosition - cellFloor < MESH_WELD_CELL_BORDER ? -1 : 0;
			lastOffset[i] = cellPosition - cellFloor > 1.0f - MESH_WELD_CELL_BORDER ? 1 : 0;
		}

		for (int x = firstOffset[0]; x <= lastOffset[0]; ++x)
		for (int y = firstOffset[1]; y <= lastOffset[1]; ++y)
		for (int z = firstOffset[2]; z <= lastOffset[2]; ++z)
		{
			for (int i = m_first[GetHash(cell[0] + x, cell[1] + y, cell[2] + z)]; i != -1; i = m_vertices[i].next)
			{
				if (maLengthSqr(m_vertices[i].position - position) < MESH_WELD_DISTANCE * MESH_WELD_DISTANCE)
					return i;
			}
		}

		int& first = m_first[GetHash(cell[0], cell[1], cell[2])];
		const int index = m_vertices.append({ position, first });
		first = index;
		return index;
	}

private:
	int GetHash(int x, int y, int z) const
	{
		const uint hash = x * 73856093u ^ y * 19349663u ^ z * 83492791u;
		return (hash ^ (hash >> 15)) & m_hashMask;
	}

	struct Vertex
	{
		maVec3	position;
		int		next;
	};

	Array<Vertex>	m_vertices{ PP_SL };
	Array<int>		m_first{ PP_SL };
	uint			m_hashMask{ 0 };
};

void CEqBulletIndexedMesh::BuildTriangleEdges(btQuantizedBvh& bvh, ArrayRef<ubyte> triangleEdges) const
{
	ASSERT(triangleEdges.numElem() == m_numTriangles);
	ASSERT(bvh.isQuantized());

	struct TriangleEdge
	{
		maVec3	faceDir;		// in the face, from the edge to the opposite vertex
		int		vertices[2];	// welded, the smaller goes first
		int		oppositeVertex;
		int		next;			// other edges with the same hash, in the order of the BVH
	};

	Array<TriangleEdge> edges(PP_SL);
	edges.setNum(m_numTriangles * 3);

	Array<maVec3> normals(PP_SL);
	normals.setNum(m_numTriangles);

	const uint hashMask = maNextPowerOf2(m_numTriangles * 3) - 1;
	Array<int> firstEdge(PP_SL);
	firstEdge.setNum(hashMask + 1);
	memset(firstEdge.ptr(), 0xff, firstEdge.numElem() * sizeof(firstEdge[0]));

	Array<int> weldedVertices(PP_SL);
	weldedVertices.setNum(m_numVerts);
	memset(weldedVertices.ptr(), 0xff, weldedVertices.numElem() * sizeof(weldedVertices[0]));
	PhysVertexWelder welder(maMin(m_numVerts, m_numTriangles * 3));

	const auto getEdgeHash = [hashMask](const TriangleEdge& edge) {
		const uint hash = edge.vertices[0] * 73856093u ^ edge.vertices[1] * 19349663u;
		return (hash ^ (hash >> 15)) & hashMask;
	};

	memset(triangleEdges.ptr(), 0, triangleEdges.numElem());

	// the edges are added to the front of the lists, so the triangles go from the last one
	const QuantizedNodeArray& nodes = bvh.getQuantizedNodeArray();
	for (int nodeIdx = nodes.size() - 1; nodeIdx >= 0; --nodeIdx)
	{
		const btQuantizedBvhNode& node = nodes[nodeIdx];
		if (!node.isLeafNode())
			continue;

		for (int leafTriangle = node.getNumTriangles() - 1; leafTriangle >= 0; --leafTriangle)
		{
			const int triangle = GetTriangleIndex(node.getPartId(), node.getTriangleIndex() + leafTriangle);
			const ubyte* indexData = m_indexData + triangle * m_triangleIndexStride;

			maVec3 positions[3];
			int vertices[3];
			for (int i = 0; i < 3; ++i)
			{
				const int index = (m_indexType == PHY_SHORT) ? reinterpret_cast<const uint16*>(indexData)[i] : reinterpret_cast<const int*>(indexData)[i];
				positions[i] = *reinterpret_cast<const maVec3*>(m_vertexData + index * m_vertexStride);
				if (weldedVertices[index] == -1)
					weldedVertices[index] = welder.GetIndex(positions[i]);
				vertices[i] = weldedVertices[index];
			}

			TriangleEdge* triEdges = &edges[triangle * 3];
			triEdges[0].oppositeVertex = -1;

			const maVec3 normal = maCross(positions[1] - positions[0], positions[2] - positions[0]);
			if (maLengthSqr(normal) < MESH_DEGENERATE_TRIANGLE_AREA2 || vertices[0] == vertices[1] || vertices[1] == vertices[2] || vertices[2] == vertices[0])
				continue;

			normals[triangle] = normal;
			for (int i = 0; i < 3; ++i)
			{
				const int i1 = (i + 1) % 3;
				const int i2 = (i + 2) % 3;

				TriangleEdge& edge = triEdges[i];
				edge.faceDir = maNormalize(maCross(normal, positions[i1] - positions[i]));
				edge.vertices[0] = maMin(vertices[i], vertices[i1]);
				edge.vertices[1] = maMax(vertices[i], vertices[i1]);
				edge.oppositeVertex = vertices[i2];

				int& first = firstEdge[getEdgeHash(edge)];
				edge.next = first;
				first = triangle * 3 + i;
			}
		}
	}

	const float convexEdgeCos = -cosf(MESH_CONVEX_EDGE_ANGLE);
	for (const MeshSubPart& part : m_subparts)
	{
		for (int triangle = part.firstTriangle; triangle < part.firstTriangle + part.numTriangles; ++triangle)
		{
			const TriangleEdge* triEdges = &edges[triangle * 3];
			if (triEdges[0].oppositeVertex == -1)
				continue;

			int flags = 0;
			for (int i = 0; i < 3; ++i)
			{
				const TriangleEdge& edge = triEdges[i];

				bool isFlat = false;
				bool isBent = false;
				bool isConvex = false;
				for (int j = firstEdge[getEdgeHash(edge)]; j != -1; j = edges[j].next)
				{
					// skips the triangle itself and its duplicates too, they have the same opposite vertex
					const TriangleEdge& neighbor = edges[j];
					if (neighbor.vertices[0] != edge.vertices[0] || neighbor.vertices[1] != edge.vertices[1] || neighbor.oppositeVertex == edge.oppositeVertex)
						continue;

					flags |= PHYS_TRI_HAS_NEIGHBOR;
					isFlat = maLengthSqr(maCross(edge.faceDir, neighbor.faceDir)) < MESH_FLAT_EDGE_SIN2;
					isBent = !isFlat && maDot(edge.faceDir, neighbor.faceDir) >= convexEdgeCos;
					isConvex |= !isFlat && maDot(normals[triangle], neighbor.faceDir) < 0.0f;
				}

				if (isFlat)
					flags |= PHYS_TRI_EDGE_FLAT << i;
				else if (isBent && isConvex)
					flags |= PHYS_TRI_EDGE_CONVEX << i;
			}
			triangleEdges[triangle] = flags;
		}
	}
}

int CEqBulletIndexedMesh::GetSubpartMaterialIdx(int subpart) const
{
	return m_subparts[subpart].materialId;
}
