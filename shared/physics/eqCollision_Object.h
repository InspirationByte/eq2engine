//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Collision object with shape data
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "eqCollision_Pair.h"

class btCollisionShape;
class btCollisionObject;
struct eqPhysBroadphaseUnit;
class btBroadphaseInterface;

class CEqBulletIndexedMesh;
class IEqPhysCallback;
struct StudioPhysData;
struct StudioPhyObjData;

const int PHYSICS_COLLISION_LIST_MAX = 8;

// Data of GetBakedShape: the header, btQuantizedBvhNode of the BVH, EPhysTriangleEdges of the triangles.
// Change the version when the nodes, the edge flags or the way they are built change
static constexpr const int BAKED_MESH_SHAPE_VERSION = 1;

enum ECollisionObjectFlags
{
	// disables raycasting and convex sweep casting
	// explicitly ignored by EQPHYS_FILTER_FLAG_FORCE_RAYCAST flag
	COLLOBJ_NO_RAYCAST				= (1 << 0),

	// enable collision list
	COLLOBJ_COLLISIONLIST			= (1 << 1),

	// disables collision checks by itself, but lets response to be applied to inflictor
	COLLOBJ_DISABLE_COLLISION_CHECK	= (1 << 2),

	// disables collision checks and response to inflictor
	COLLOBJ_DISABLE_RESPONSE		= ((1 << 3) | COLLOBJ_DISABLE_COLLISION_CHECK),

	// is ghost object
	COLLOBJ_ISGHOST					= (1 << 4),

	// game flag that marks static objects as moveable (by scripts etc)
	// this will also create broadphase grid cells if transform has changed
	COLLOBJ_MIGHT_MOVE				= (1 << 5),

	//---------------
	// special flags

	COLLOBJ_IS_PROCESSING			= (1 << 28),
	COLLOBJ_BOUNDBOX_DIRTY			= (1 << 29),
	COLLOBJ_BROADPHASE_DIRTY		= (1 << 30),
};

class CEqCollisionObject
{
	friend class CEqPhysicsWorld;
	friend class IEqPhysCallback;

public:
	using GetSurfaceParamIdFunc = int(*)(const char*);
	using CollisionPairList = FixedArray<eqCollisionPairData, PHYSICS_COLLISION_LIST_MAX>;
	using CollisionPairListRef = ArrayCRef<eqCollisionPairData>;

	static GetSurfaceParamIdFunc GetSurfaceParamId;

	CEqCollisionObject() = default;
	virtual ~CEqCollisionObject();

	// objects that will be created
	bool					Initialize(const StudioPhysData& physData, int objIdx);				///< Studio data with physics object id
	bool					Initialize(const StudioPhyObjData& physObject);						///< Studio physics object
	bool					Initialize(CEqBulletIndexedMesh* mesh, bool internalEdges, bool groupTriangles = false);	///< Triangle mesh shape, see CEqBulletIndexedMesh::GroupTriangles TODO: different container
	bool					Initialize(CEqBulletIndexedMesh* mesh, ArrayCRef<ubyte> bakedShape);				///< Triangle mesh shape from the data of GetBakedShape, false if they are of another version or mesh
	bool					Initialize(const CEqCollisionObject& shapeSource, bool internalEdges = true);		///< Shares the shapes of an initialized object, which must outlive this one. The internal edge info of the source can be left unused
	bool					Initialize(const maVec3& boxMins, const maVec3& boxMaxs);		///< bounding box
	bool					Initialize(ArrayCRef<maVec3> points, float margin = 0.0f);				///< convex shape
	bool					Initialize(float radius);											///< sphere
	bool					Initialize(float radius, float height);								///< cylinder

	void					Destroy();															///< destroys the collision model

	btCollisionShape*		GetCompoundBulletShape() const { return m_shape; }					///< returns bullet physics shape (compound variant if multiple)
	CEqBulletIndexedMesh*	GetMesh() const { return m_mesh; }									///< returns indexed shape
	int						GetTriangleEdges(int subpart, int subpartTriangle) const;			///< returns EPhysTriangleEdges flags, 0 if the mesh has no internal edge info

	void					GetBakedShape(Array<ubyte>& bakedShape) const;						///< BVH and internal edge info of a triangle mesh shape to keep in files

	const maVec3&			GetShapeCenter() const { return m_center; }

	void					SetUserData(void* ptr) { m_userData = ptr; }						///< sets user data (usually it's a pointer to game object)
	void*					GetUserData() const { return m_userData; }							///< returns user data

	const maFixVec3&		GetPosition() const { return m_position; }							///< returns body position
	const maQuat&		GetOrientation() const { return m_orientation; }					///< returns body Quaternion orientation
	const maTransform		GetTransform() const;

	virtual void			SetPosition(const maFixVec3& position);								///< sets new position
	virtual void			SetOrientation(const maQuat& orient);							///< sets new orientation and updates inertia tensor
	virtual void			SetTransform(const maTransform& trs);

	virtual bool			IsDynamic() const { return false; }									///< is dynamic?

	float					GetFriction() const { return m_friction; }
	float					GetRestitution() const { return m_restitution; }
	float					GetErp() const { return m_erp; }

	void					SetFriction(float value) { m_friction = value; }
	void					SetRestitution(float value) { m_restitution = value; }
	void					SetErp(float value) { m_erp = value; }
	
	int						GetFlags() const { return m_flags; }
	void					SetFlags(int value) { m_flags = value; }
	void					AddFlags(int value) { m_flags |= value; }
	void					RemoveFlags(int value) { m_flags &= ~value; }

	int						GetSurfParamId() const { return m_surfParamId; }

	//--------------------

	void					SetContents(int contents) { m_contents = contents; }				///< sets this object collision contents accessory
	void					SetCollideMask(int maskContents) { m_collMask = maskContents; }		///< sets what collision object contents can collide with this

	int						GetContents() const { return m_contents; }
	int						GetCollideMask() const { return m_collMask; }

	//--------------------

	void					UpdateBoundingBoxTransform();

	const maBox&		GetLocalAABB() const { return m_localAABB; }
	const maBox&		GetWorldAABB() const { return m_worldAABB; }

	CollisionPairListRef	GetCollisionList() const { return m_collisionList; }

	void					SetDebugName(const char* name);

	//--------------------------------------------------------------------------------
protected:
	virtual void			ClearContacts();
	void					InitAABB();

	CollisionPairList		m_collisionList;

#ifdef _DEBUG
	EqString				m_debugName;
#endif // _DEBUG

	maQuat				m_orientation{ qidentity };		// floating point Quaternions are ok
	maVec3				m_center{ vec3_zero };
	maFixVec3				m_position{ 0.0f };				// fixed point positions are ideal

	maBox				m_localAABB;			///< local shape bounding box
	maBox				m_worldAABB;			///< transformed bounding box, does not updated in dynamic objects

	IEqPhysCallback*		m_callbacks{ nullptr };
	void*					m_userData{ nullptr };

	btCollisionObject*		m_collObject{ nullptr };
	eqPhysBroadphaseUnit*	m_broadphaseUnit{ nullptr };

	CEqBulletIndexedMesh*	m_mesh{ nullptr };
	ubyte*					m_triangleEdges{ nullptr };	///< internal edge info, EPhysTriangleEdges of every mesh triangle

	btCollisionShape*		m_shape{ nullptr };
	int						m_surfParamId{ 0 };		///< surface parameters if no CEqBulletIndexedMesh defined

	int						m_flags{ 0 };			///< collision object flags, ECollisionObjectFlags and EBodyFlags
	int						m_staticIdx{ -1 };		///< index in the list of static objects of the world
	uint					m_physIdx{ 0 };			///< stable index in the world, orders pairs and solver work; 0 when not in the world

	int						m_contents{ (int)COM_UINT_MAX };
	int						m_collMask{ (int)COM_UINT_MAX };

	float					m_restitution{ 0.1f };
	float					m_friction{ 0.1f };
	float					m_erp{ 0.0f };

	enum EShapeOwning : uint8
	{
		OWNS_SHAPE = (1 << 0),
	};

	uint8					m_shapeOwning{ 0 };
};
