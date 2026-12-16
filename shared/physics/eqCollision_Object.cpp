//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Collision object with shape data
//////////////////////////////////////////////////////////////////////////////////

#include <btBulletCollisionCommon.h>
#include <BulletCollision/CollisionDispatch/btInternalEdgeUtility.h>

#include "core/core_common.h"
#include "core/ConVar.h"
#include "egf/model.h"
#include "eqCollision_Object.h"
#include "physics/BulletConvert.h"
#include "eqBulletIndexedMesh.h"

DECLARE_CVAR(ph_margin, "0.0001", nullptr, CV_CHEAT | CV_UNREGISTERED);

static constexpr const float EQPHYSICS_AABB_EXPAND = 0.15f;

CEqCollisionObject::GetSurfaceParamIdFunc CEqCollisionObject::GetSurfaceParamId = nullptr;

CEqCollisionObject::~CEqCollisionObject()
{
	Destroy();
}

void CEqCollisionObject::Destroy()
{
	SAFE_DELETE(m_trimap);
	SAFE_DELETE(m_collObject);
	if (m_shapeOwning & OWNS_SHAPE)
	{
		SAFE_DELETE(m_shape);
	}
		
	if (m_shapeOwning & OWNS_SHAPE_LIST)
	{
		if (m_shapeList)
		{
			for (int i = 0; i < m_numShapes; ++i)
				delete m_shapeList[i];
		}
		SAFE_DELETE_ARRAY(m_shapeList);
	}

	m_shape = nullptr;
	m_numShapes = 0;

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

	m_worldAABB = m_localAABB;
}

bool CEqCollisionObject::Initialize(const StudioPhysData& physData, int objIdx)
{
	return Initialize(physData.objects[objIdx]);
}

bool CEqCollisionObject::Initialize(const StudioPhyObjData& physObject)
{
	ASSERT(!m_shape);

	// as this an actual array of shapes, handle it as array of shapes xD
	m_numShapes = physObject.desc.numShapes;
	m_shapeList = (btCollisionShape**)physObject.shapeCacheRefs;

	ASSERT_MSG(GetSurfaceParamId != nullptr, "Must set up CEqCollisionObject::GetSurfaceParamId callback for your physics engine");
	m_surfParamId = GetSurfaceParamId(physObject.desc.surfaceprops);

	// setup default shape
	if (m_numShapes > 1)
	{
		btCollisionShape** shapes = (btCollisionShape**)physObject.shapeCacheRefs;

		btCompoundShape* compound = new btCompoundShape(false, m_numShapes);
		for (int i = 0; i < m_numShapes; i++)
			compound->addChildShape(btTransform::getIdentity(), shapes[i]);

		m_shape = compound;
		m_shapeOwning = OWNS_SHAPE;
	}
	else
	{
		m_shape = m_shapeList[0];
	}
	
	ASSERT_MSG(m_shape, "No valid shape!");

	m_shape->setMargin(ph_margin.GetFloat());

	InitAABB();

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);
	m_collObject->setUserPointer(this);

	return true;
}

bool CEqCollisionObject::Initialize( CEqBulletIndexedMesh* mesh, bool internalEdges )
{
	ASSERT(!m_shape);
	ASSERT(mesh);

	if (!mesh)
		return false;

	m_mesh = mesh;

	m_numShapes = m_mesh->getNumSubParts();
	m_shapeList = nullptr;

	ASSERT(m_numShapes > 0);

	const bool buildBVH = true; // always 'true' because 'false' has not been fucking implemented...

	btBvhTriangleMeshShape* meshShape = new btBvhTriangleMeshShape(m_mesh, buildBVH, buildBVH);
	m_shape = meshShape;
	m_shapeOwning = OWNS_SHAPE;
	m_shape->setMargin(ph_margin.GetFloat());

	if (internalEdges)
	{
		// WARNING: this is slow!
		m_trimap = PPNew btTriangleInfoMap();
		btGenerateInternalEdgeInfo(meshShape, m_trimap);
	}
	
	if (m_numShapes > 1)
	{
		const int numShapes = m_numShapes;
		m_shapeList = PPNew btCollisionShape*[numShapes];

		// create shape for every subpart
		for (int i = 0; i < m_mesh->getNumSubParts(); ++i)
		{
			btBvhTriangleMeshShape* subMeshShape = new btBvhTriangleMeshShape(m_mesh->GetSubpart(i), false, false);
			subMeshShape->setTriangleInfoMap(m_trimap);
			subMeshShape->setOptimizedBvh(meshShape->getOptimizedBvh());
			m_shapeList[i] = subMeshShape;
		}

		m_shapeOwning = OWNS_SHAPE | OWNS_SHAPE_LIST;
	}
	
	InitAABB();

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);

	m_collObject->setUserPointer(this);


	return true;
}

bool CEqCollisionObject::Initialize(const Vector3D& boxMins, const Vector3D& boxMaxs)
{
	using namespace EqBulletUtils;

	ASSERT(!m_shape);

	btVector3 vecHalfExtents;
	Vector3D ext = (boxMaxs - boxMins) * 0.5f;
	
	ConvertDKToBulletVectors(vecHalfExtents, ext);

	m_center = (boxMins + boxMaxs) * 0.5f;

	btBoxShape* box = new btBoxShape( vecHalfExtents );
	box->initializePolyhedralFeatures();

	m_numShapes = 1;
	m_shapeList = nullptr;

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

	m_numShapes = 1;
	m_shapeList = nullptr;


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

	m_numShapes = 1;
	m_shapeList = nullptr;

	m_shape = new btCylinderShape(btVector3(radius, height, radius));
	m_shapeOwning = OWNS_SHAPE;

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);

	m_shape->setMargin(ph_margin.GetFloat());

	InitAABB();

	m_collObject->setUserPointer(this);

	return true;
}

bool CEqCollisionObject::Initialize(ArrayCRef<Vector3D> points, float margin)
{
	ASSERT(!m_shape);

	m_numShapes = 1;
	m_shapeList = nullptr;

	m_shape = new btConvexHullShape(reinterpret_cast<const float*>(points.ptr()), points.numElem(), sizeof(points[0]));
	m_shape->setMargin(margin == 0.0f ? ph_margin.GetFloat() : margin);
	m_shapeOwning = OWNS_SHAPE;

	m_collObject = new btCollisionObject();
	m_collObject->setCollisionShape(m_shape);

	InitAABB();

	m_collObject->setUserPointer(this);

	return true;
}

ArrayCRef<btCollisionShape*> CEqCollisionObject::GetBulletCollisionShapes() const
{
	return ArrayCRef<btCollisionShape*>(m_numShapes > 1 ? m_shapeList : &m_shape, m_numShapes);
}

const Transform3D CEqCollisionObject::GetTransform() const
{
	return Transform3D(m_position, m_orientation); 
}

//--------------------

void CEqCollisionObject::SetPosition(const FVector3D& position)
{
	m_position = position;
	m_flags |= COLLOBJ_BOUNDBOX_DIRTY;

	UpdateBoundingBoxTransform();
}

void CEqCollisionObject::SetOrientation(const Quaternion& orient)
{
	ASSERT(orient.isValid());

	m_orientation = orient;
	m_flags |= COLLOBJ_BOUNDBOX_DIRTY;

	UpdateBoundingBoxTransform();
}

void CEqCollisionObject::SetTransform(const Transform3D& trs)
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

	BoundingBox srcBox = m_localAABB;
	BoundingBox finalBox;
	for(int i = 0; i < BoundingBox::VertexCount; i++)
		finalBox.AddVertex(maRotateVector(srcBox.GetVertex(i), m_orientation));

	const Vector3D offset = m_position;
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

