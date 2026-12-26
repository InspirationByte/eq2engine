//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Collision object with shape data
//////////////////////////////////////////////////////////////////////////////////

#include <btBulletCollisionCommon.h>

#include "core/core_common.h"
#include "core/ConVar.h"
#include "egf/model.h"
#include "eqCollision_Object.h"
#include "physics/BulletConvert.h"
#include "eqBulletIndexedMesh.h"

DECLARE_CVAR(ph_margin, "0.0001", nullptr, CV_CHEAT | CV_UNREGISTERED);

static constexpr const float EQPHYSICS_AABB_EXPAND = 0.15f;

// Baked triangle mesh shape: the header, btQuantizedBvhNode of the BVH, EPhysTriangleEdges of the triangles.
// Change the version when the nodes, the edge flags or the way they are built change
static constexpr const int BAKED_MESH_SHAPE_VERSION = 1;

struct BakedMeshShapeHdr
{
	int		version{ BAKED_MESH_SHAPE_VERSION };
	int		numTriangles{ 0 };
	int		numNodes{ 0 };
	int		numTriangleEdges{ 0 };		// 0 without the internal edge info
	maBox	bounds;						// of the triangles, the nodes are quantized by them
};

CEqCollisionObject::GetSurfaceParamIdFunc CEqCollisionObject::GetSurfaceParamId = nullptr;

CEqCollisionObject::~CEqCollisionObject()
{
	Destroy();
}

void CEqCollisionObject::Destroy()
{
	SAFE_DELETE(m_collObject);
	if (m_shapeOwning & OWNS_SHAPE)
	{
		SAFE_DELETE(m_shape);
		SAFE_DELETE_ARRAY(m_triangleEdges);
	}

	m_shape = nullptr;
	m_triangleEdges = nullptr;

	m_mesh = nullptr;
	m_broadphaseUnit = nullptr;
	m_shapeOwning = 0;
}

void CEqCollisionObject::ClearContacts()
{
	m_collisionList.clear(false);
}

void CEqCollisionObject::InitAABB()
{
	using namespace EqBulletUtils;

	if(!m_shape)
		return;

	// get shape mins/maxs
	btVector3 mins,maxs;
	m_shape->getAabb(btTransform::getIdentity(), mins, maxs);

	ConvertBulletToDKVectors(m_localAABB.minPoint, mins);
	ConvertBulletToDKVectors(m_localAABB.maxPoint, maxs);

	// the shape of a box is centered, the bounds are relative to the object position
	m_localAABB.minPoint += m_center;
	m_localAABB.maxPoint += m_center;

	m_worldAABB = m_localAABB;
}

bool CEqCollisionObject::Initialize(const StudioPhysData& physData, int objIdx)
{
	return Initialize(physData.objects[objIdx]);
}

bool CEqCollisionObject::Initialize(const StudioPhyObjData& physObject)
{
	ASSERT(!m_shape);

	const int numShapes = physObject.desc.numShapes;
	btCollisionShape** shapes = (btCollisionShape**)physObject.shapeCacheRefs;

	ASSERT_MSG(GetSurfaceParamId != nullptr, "Must set up CEqCollisionObject::GetSurfaceParamId callback for your physics engine");
	m_surfParamId = GetSurfaceParamId(physObject.desc.surfaceprops);

	// several shapes are tested as a compound
	if (numShapes > 1)
	{
		btCompoundShape* compound = new btCompoundShape(false, numShapes);
		for (int i = 0; i < numShapes; i++)
			compound->addChildShape(btTransform::getIdentity(), shapes[i]);

		m_shape = compound;
		m_shapeOwning = OWNS_SHAPE;
	}
	else
	{
		m_shape = shapes[0];
	}
	
	ASSERT_MSG(m_shape, "No valid shape!");

	m_shape->setMargin(ph_margin.GetFloat());

	InitAABB();

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);
	m_collObject->setUserPointer(this);

	return true;
}

int CEqCollisionObject::GetTriangleEdges(int subpart, int subpartTriangle) const
{
	return m_triangleEdges ? m_triangleEdges[m_mesh->GetTriangleIndex(subpart, subpartTriangle)] : 0;
}

bool CEqCollisionObject::Initialize(CEqBulletIndexedMesh* mesh, bool internalEdges, bool groupTriangles)
{
	ASSERT(!m_shape);
	ASSERT(mesh);

	if (!mesh)
		return false;

	m_mesh = mesh;

	ASSERT(m_mesh->getNumSubParts() > 0);

	const bool buildBVH = true; // always 'true' because 'false' has not been fucking implemented...

	btBvhTriangleMeshShape* meshShape = new btBvhTriangleMeshShape(m_mesh, buildBVH, buildBVH);
	m_shape = meshShape;
	m_shapeOwning = OWNS_SHAPE;
	m_shape->setMargin(ph_margin.GetFloat());

	if (groupTriangles)
		m_mesh->GroupTriangles(*meshShape->getOptimizedBvh());

	if (internalEdges)
	{
		m_triangleEdges = PPNew ubyte[m_mesh->GetNumTriangles()];
		m_mesh->BuildTriangleEdges(*meshShape->getOptimizedBvh(), ArrayRef<ubyte>(m_triangleEdges, m_mesh->GetNumTriangles()));
	}

	InitAABB();

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);

	m_collObject->setUserPointer(this);


	return true;
}

bool CEqCollisionObject::Initialize(CEqBulletIndexedMesh* mesh, ArrayCRef<ubyte> bakedShape)
{
	using namespace EqBulletUtils;

	ASSERT(!m_shape);
	ASSERT(mesh);

	// the data have any alignment
	BakedMeshShapeHdr hdr;
	if (bakedShape.numElem() < static_cast<int>(sizeof(hdr)))
		return false;
	memcpy(&hdr, bakedShape.ptr(), sizeof(hdr));

	if (hdr.version != BAKED_MESH_SHAPE_VERSION || hdr.numTriangles != mesh->GetNumTriangles())
		return false;

	const int nodesSize = hdr.numNodes * sizeof(btQuantizedBvhNode);
	if (bakedShape.numElem() != static_cast<int>(sizeof(hdr)) + nodesSize + hdr.numTriangleEdges)
		return false;

	const ubyte* nodes = bakedShape.ptr() + sizeof(hdr);

	btVector3 boundsMin, boundsMax;
	ConvertDKToBulletVectors(boundsMin, hdr.bounds.minPoint);
	ConvertDKToBulletVectors(boundsMax, hdr.bounds.maxPoint);
	mesh->setPremadeAabb(boundsMin, boundsMax);

	m_mesh = mesh;

	btBvhTriangleMeshShape* meshShape = new btBvhTriangleMeshShape(m_mesh, true, false);
	meshShape->loadOptimizedBvh(nodes, hdr.numNodes);
	m_shape = meshShape;
	m_shapeOwning = OWNS_SHAPE;
	m_shape->setMargin(ph_margin.GetFloat());

	if (hdr.numTriangleEdges)
	{
		m_triangleEdges = PPNew ubyte[hdr.numTriangleEdges];
		memcpy(m_triangleEdges, nodes + nodesSize, hdr.numTriangleEdges);
	}

	InitAABB();

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);
	m_collObject->setUserPointer(this);

	return true;
}

void CEqCollisionObject::GetBakedShape(Array<ubyte>& bakedShape) const
{
	using namespace EqBulletUtils;

	ASSERT(m_mesh && m_shape);

	btBvhTriangleMeshShape* meshShape = static_cast<btBvhTriangleMeshShape*>(m_shape);
	const QuantizedNodeArray& nodes = meshShape->getOptimizedBvh()->getQuantizedNodeArray();
	const int nodesSize = nodes.size() * sizeof(btQuantizedBvhNode);

	BakedMeshShapeHdr hdr;
	hdr.numTriangles = m_mesh->GetNumTriangles();
	hdr.numNodes = nodes.size();
	hdr.numTriangleEdges = m_triangleEdges ? hdr.numTriangles : 0;
	ConvertBulletToDKVectors(hdr.bounds.minPoint, meshShape->getLocalAabbMin());
	ConvertBulletToDKVectors(hdr.bounds.maxPoint, meshShape->getLocalAabbMax());

	bakedShape.setNum(sizeof(hdr) + nodesSize + hdr.numTriangleEdges);
	ubyte* dest = bakedShape.ptr();
	memcpy(dest, &hdr, sizeof(hdr));
	memcpy(dest + sizeof(hdr), &nodes[0], nodesSize);
	if (m_triangleEdges)
		memcpy(dest + sizeof(hdr) + nodesSize, m_triangleEdges, hdr.numTriangleEdges);
}

bool CEqCollisionObject::Initialize(const CEqCollisionObject& shapeSource)
{
	ASSERT(!m_shape);
	ASSERT_MSG(shapeSource.m_shape, "Shape source is not initialized");

	if (!shapeSource.m_shape)
		return false;

	// the shapes (with the BVH and the internal edge info) stay owned by the source,
	// they are only read during collision tests
	m_mesh = shapeSource.m_mesh;
	m_shape = shapeSource.m_shape;
	m_triangleEdges = shapeSource.m_triangleEdges;
	m_surfParamId = shapeSource.m_surfParamId;
	m_center = shapeSource.m_center;
	m_shapeOwning = 0;

	m_localAABB = shapeSource.m_localAABB;
	m_worldAABB = m_localAABB;

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);
	m_collObject->setUserPointer(this);

	return true;
}

bool CEqCollisionObject::Initialize(const maVec3& boxMins, const maVec3& boxMaxs)
{
	using namespace EqBulletUtils;

	ASSERT(!m_shape);

	btVector3 vecHalfExtents;
	maVec3 ext = (boxMaxs - boxMins) * 0.5f;
	
	ConvertDKToBulletVectors(vecHalfExtents, ext);

	m_center = (boxMins + boxMaxs) * 0.5f;

	btBoxShape* box = new btBoxShape( vecHalfExtents );
	box->initializePolyhedralFeatures();


	m_shape = box;
	m_shapeOwning = OWNS_SHAPE;

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);

	m_shape->setMargin(ph_margin.GetFloat());

	InitAABB();

	m_collObject->setUserPointer(this);


	return true;
}

bool CEqCollisionObject::Initialize(float radius)
{
	ASSERT(!m_shape);



	m_shape = new btSphereShape(radius);
	m_shapeOwning = OWNS_SHAPE;

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);

	m_shape->setMargin(ph_margin.GetFloat());

	InitAABB();

	m_collObject->setUserPointer(this);

	return true;
}

bool CEqCollisionObject::Initialize(float radius, float height)
{
	ASSERT(!m_shape);


	m_shape = new btCylinderShape(btVector3(radius, height, radius));
	m_shapeOwning = OWNS_SHAPE;

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);

	m_shape->setMargin(ph_margin.GetFloat());

	InitAABB();

	m_collObject->setUserPointer(this);

	return true;
}

bool CEqCollisionObject::Initialize(ArrayCRef<maVec3> points, float margin)
{
	ASSERT(!m_shape);


	btConvexHullShape* hullShape = new btConvexHullShape(reinterpret_cast<const float*>(points.ptr()), points.numElem(), sizeof(points[0]));
	hullShape->setMargin(margin == 0.0f ? ph_margin.GetFloat() : margin);

	// faces for contact clipping, the narrow-phase gives the whole manifold instead of one point
	hullShape->initializePolyhedralFeatures();
	m_shape = hullShape;
	m_shapeOwning = OWNS_SHAPE;

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);

	InitAABB();

	m_collObject->setUserPointer(this);

	return true;
}

const maTransform CEqCollisionObject::GetTransform() const
{
	return maTransform(m_position, m_orientation); 
}

//--------------------

void CEqCollisionObject::SetPosition(const maFixVec3& position)
{
	m_position = position;
	m_flags |= COLLOBJ_BOUNDBOX_DIRTY;

	UpdateBoundingBoxTransform();
}

void CEqCollisionObject::SetOrientation(const maQuat& orient)
{
	ASSERT(orient.isValid());

	m_orientation = orient;
	m_flags |= COLLOBJ_BOUNDBOX_DIRTY;

	UpdateBoundingBoxTransform();
}

void CEqCollisionObject::SetTransform(const maTransform& trs)
{
	ASSERT(trs.isValid());
	
	m_position = trs.t;
	m_orientation = trs.r;
	m_flags |= COLLOBJ_BOUNDBOX_DIRTY;
	UpdateBoundingBoxTransform();
}

void CEqCollisionObject::UpdateBoundingBoxTransform()
{
	if ((m_flags & COLLOBJ_BOUNDBOX_DIRTY) == 0)
		return;
	m_flags &= ~COLLOBJ_BOUNDBOX_DIRTY;
	m_flags |= COLLOBJ_BROADPHASE_DIRTY;

	maBox srcBox = m_localAABB;
	maBox finalBox;
	for(int i = 0; i < maBox::VertexCount; i++)
		finalBox.AddVertex(maRotateVector(srcBox.GetVertex(i), m_orientation));

	const maVec3 offset = m_position;
	finalBox.Expand(EQPHYSICS_AABB_EXPAND);
	finalBox.minPoint += offset;
	finalBox.maxPoint += offset;

	m_worldAABB = finalBox;
}

void CEqCollisionObject::SetDebugName(const char* name)
{
#ifdef _DEBUG
	m_debugName = name;
#endif // _DEBUG
}

