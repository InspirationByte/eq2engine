//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: eqPhysics bullet indexed mesh
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include <BulletCollision/CollisionShapes/btStridingMeshInterface.h>

class btQuantizedBvh;

// Edges of a mesh triangle against its neighbors, one byte per triangle. The bits of the edges V0V1, V1V2
// and V2V0 go one after another
enum EPhysTriangleEdges : ubyte
{
	PHYS_TRI_EDGE_FLAT		= (1 << 0),		// the neighbor continues the plane of the triangle
	PHYS_TRI_EDGE_CONVEX	= (1 << 3),		// convex edge that is bent enough to be a real edge
	PHYS_TRI_HAS_NEIGHBOR	= (1 << 6),		// at least one edge is shared with another triangle
};

// Triangle mesh over vertex and index buffers kept by the owner. Subparts are the material batches,
// the BVH of the mesh shape reports the subpart of every triangle (the part id of the contacts and hits)
class CEqBulletIndexedMesh : public btStridingMeshInterface
{
public:
	CEqBulletIndexedMesh(ubyte* vertexBase, int vertexStride, ubyte* indexBase, int indexStride, int numVerts, int numIndices);
	
	void			AddSubpart(int firstIndex, int numIndices, int firstVertex, int numVerts, int materialId);
	int				GetSubpartMaterialIdx(int subpart) const;

	int				GetTriangleIndex(int subpart, int subpartTriangle) const;	// index in the whole mesh
	int				GetNumTriangles() const { return m_numTriangles; }

	// makes the BVH of the mesh about 3 times smaller, reorders the triangles inside of the subparts in the index
	// buffer. Other shapes of the mesh must not exist yet
	void			GroupTriangles(btQuantizedBvh& bvh);

	// fills EPhysTriangleEdges of every triangle of the mesh. If more than two triangles share an edge,
	// the last one in the order of the BVH gives the angle
	void			BuildTriangleEdges(btQuantizedBvh& bvh, ArrayRef<ubyte> triangleEdges) const;

	int				getNumSubParts() const { return m_subparts.numElem(); }

	void			getLockedVertexIndexBase(unsigned char** vertexbase, int& numverts, PHY_ScalarType& type, int& stride, unsigned char** indexbase, int& indexstride, int& numfaces, PHY_ScalarType& indicestype, int subpart = 0);
	void			getLockedReadOnlyVertexIndexBase(const unsigned char** vertexbase, int& numverts, PHY_ScalarType& type, int& stride, const unsigned char** indexbase, int& indexstride, int& numfaces, PHY_ScalarType& indicestype, int subpart = 0) const;
	void			unLockVertexBase(int subpart) {};
	void			unLockReadOnlyVertexBase(int subpart) const {};
	void			preallocateVertices(int numverts) {};
	void			preallocateIndices(int numindices) {};

	// bounds of the triangles for the new shapes, without them every shape goes through all triangles
	bool			hasPremadeAabb() const { return m_hasPremadeAabb; }
	void			setPremadeAabb(const btVector3& aabbMin, const btVector3& aabbMax) const;
	void			getPremadeAabb(btVector3* aabbMin, btVector3* aabbMax) const;

protected:
	struct MeshSubPart
	{
		ubyte*	indexData{ nullptr };
		int		firstTriangle{ 0 };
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

	mutable btVector3	m_premadeAabbMin;
	mutable btVector3	m_premadeAabbMax;
	mutable bool		m_hasPremadeAabb{ false };
};
