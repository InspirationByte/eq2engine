#pragma once
#include <BulletCollision/BroadphaseCollision/btDbvt.h>

struct btBroadphaseRayCallback;
struct btBroadphaseAabbCallback;
class CEqCollisionObject;

struct eqPhysBroadphaseUnit
{
	eqPhysBroadphaseUnit*	links[2]{ nullptr };
	btDbvtNode*				leaf{ nullptr };
	CEqCollisionObject*		object{ nullptr };
	maBox				bbox;

	int						setIdx{ 0 };
};

class CEqPhysicsBroadphase
{
public:
	using Unit = eqPhysBroadphaseUnit;

	// processes an object found by the tests; they run thousands of times per frame and must not allocate memory
	using ObjectQuery = EqFunctionObject<void(CEqCollisionObject* collObj)>;
	struct ObjectTester;

	Unit*	CreateUnit(const maBox& bbox, CEqCollisionObject* collObj);
	void	DestroyUnit(Unit* unit);

	void	SetAabb(Unit* unit, const maBox& bbox);

	void	RayTest(const maVec3& rayFrom, const maVec3& rayTo, const ObjectQuery& query, int physFilterFlags, const maBox& shapeBox = maBox(0, 0));
	void	BoxTest(const maBox& bbox, const ObjectQuery& query, int physFilterFlags);

	static btDbvtNode*	AllocNode();
	static void			FreeNode(btDbvtNode* node);

private:
	enum
	{
		DYNAMIC_SET	= 0,	// Dynamic set index
		FIXED_SET	= 1,	// Fixed set index
		STAGE_COUNT = 2		// Number of stages
	};

	static MemoryPool<btDbvtNode>		s_nodeAlloc;
	MemoryPool<Unit>	m_unitAlloc{ PP_SL };
	btDbvt				m_sets[2];
	float				m_prediction{ 0.1f };
};