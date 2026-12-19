//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: eqPhysics bullet indexed mesh
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include <BulletCollision/CollisionShapes/btStridingMeshInterface.h>

// Triangle mesh over vertex and index buffers kept by the owner. Subparts are the material batches,
// the BVH of the mesh shape reports the subpart of every triangle (the part id of the contacts and hits)
class CEqBulletIndexedMesh : public btStridingMeshInterface
{
public:
	CEqBulletIndexedMesh(ubyte* vertexBase, int vertexStride, ubyte* indexBase, int indexStride, int numVerts, int numIndices);
	
	void			AddSubpart(int firstIndex, int numIndices, int firstVertex, int numVerts, int materialId);
	int				GetSubpartMaterialIdx(int subpart) const;

	int				getNumSubParts() const { return m_subparts.numElem(); }

	void			getLockedVertexIndexBase(unsigned char** vertexbase, int& numverts, PHY_ScalarType& type, int& stride, unsigned char** indexbase, int& indexstride, int& numfaces, PHY_ScalarType& indicestype, int subpart = 0);
	void			getLockedReadOnlyVertexIndexBase(const unsigned char** vertexbase, int& numverts, PHY_ScalarType& type, int& stride, const unsigned char** indexbase, int& indexstride, int& numfaces, PHY_ScalarType& indicestype, int subpart = 0) const;
	void			unLockVertexBase(int subpart) {};
	void			unLockReadOnlyVertexBase(int subpart) const {};
	void			preallocateVertices(int numverts) {};
	void			preallocateIndices(int numindices) {};

protected:
	struct MeshSubPart
	{
		ubyte*	indexData{ nullptr };
		int		numTriangles{ 0 };
		int		materialId{ -1 };
	};

	Array<MeshSubPart>	m_subparts{ PP_SL }; // or batches

	ubyte*		m_vertexData{ nullptr };
	ubyte*		m_indexData{ nullptr };
	PHY_ScalarType	m_indexType{ PHY_UCHAR };
	int			m_vertexStride{ 0 };
	int			m_triangleIndexStride{ 0 };
	int			m_numTriangles{ 0 };
	int			m_numVerts{ 0 };
};
