//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: eqPhysics bullet indexed mesh
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "eqBulletIndexedMesh.h"
#include "BulletConvert.h"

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

int CEqBulletIndexedMesh::GetSubpartMaterialIdx(int subpart) const
{
	return m_subparts[subpart].materialId;
}
