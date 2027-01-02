//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium fixed point 3D physics engine
//
//	FEATURES:
//				Fixed point object positions
//				Best works with fixed timestep
//				Simple dynamics build from ground up
//				Raycasting along with sweep collision test
//				Using Bullet Collision Library for fast collision detection
//
//////////////////////////////////////////////////////////////////////////////////

/*
DONE:
		- Rigid body dynamics
		- Collision detecion
		- Collision shapes
		- Static object optimization
		- Dynamic objects optimization
		- Line test for dynamic objects
		- Swept test
		- Constraints (car doors, hoods, other)
TODO:
		- Multithreaded integration, collision detection and collision response
		- Multithreaded line test (test bunch of lines)
*/

#pragma once
#include "eqPhysics_Defs.h"
#include "eqPhysics_Solver.h"
#include "core/IEqParallelJobs.h"
#include "ds/event.h"

struct btDispatcherInfo;
class btCollisionWorld;
class btCollisionConfiguration;
class btCollisionDispatcher;
class btCollisionShape;
class btBroadphaseInterface;

struct eqCollisionInfo;
struct eqContactPair;
struct PhysMeshContacts;
struct KVSection;
class CEqCollisionObject;
class CEqRigidBody;
class CEqPhysicsBroadphase;
class IEqPhysicsConstraint;
class IEqPhysController;

using PhysIntegrateEvent = Event<void(float delta, int iterNum)>;

//--------------------------------------------------------------------------------------------------------------

class CEqPhysicsWorld
{
	friend class CEqCollisionObject;
	friend class CEqRigidBody;

	struct SweptTestParams
	{
		maQuat rotation;
		const btCollisionShape*	shape;
	};

	struct ClosestHitQuery;
	struct LineGroupQuery;
	struct BodyCollisionQuery;

public:
	CEqPhysicsWorld(CEqJobManager& jobMng);
	~CEqPhysicsWorld();

	void							InitWorld();										///< initializes world
	void							InitGrid(const maBox& worldBBox);				///< initializes broadphase grid

	void							DestroyWorld();										///< destroys world
	void							DestroyGrid();										///< destroys broadphase grid

	void							AddSurfaceParamFromKV(const char* name, const KVSection& kvSection);
	const int						FindSurfaceParamID(const char* name) const;
	const eqPhysSurfParam*			FindSurfaceParam(const char* name) const;
	const eqPhysSurfParam*			GetSurfaceParamByID(int id) const;

	PhysIntegrateEvent&				GetPreIntegrateEvent() { return m_preIntegrateEvt; }
	PhysIntegrateEvent&				GetPostIntegrateEvent() { return m_postIntegrateEvt; }

	void							AddToMoveableList( CEqRigidBody* body );			///< adds object to moveable list
	void							RemoveFromMoveableList( CEqRigidBody* body );

	void							SetupCollisionObjectBroadphase(CEqCollisionObject* body);

	void							AddBody( CEqRigidBody* body, bool moveable = true );	///< adds to processing
	bool							RemoveBody( CEqRigidBody* body );				///< removes body from world, not deleting

	void							AddGhostObject( CEqCollisionObject* object );		///< adds ghost object
	bool							RemoveGhostObject( CEqCollisionObject* object );	///< removes ghost object

	void							AddStaticObject( CEqCollisionObject* object );		///< adds collision object as static body
	bool							RemoveStaticObject( CEqCollisionObject* object );	///< removes static object
	void							RemoveStaticObjects( ArrayCRef<CEqCollisionObject*> objects );	///< removes many static objects at once, faster than one by one

    bool                            IsValidStaticObject( CEqCollisionObject* obj ) const;
	bool                            IsValidBody( CEqCollisionObject* body ) const;

	void							AddConstraint( IEqPhysicsConstraint* constraint );		///< adds constraint to the world
	bool							RemoveConstraint( IEqPhysicsConstraint* constraint );	///< removes constraint from the world

	void							AddController( IEqPhysController* controller );		///< adds controller to the world
	bool							RemoveController( IEqPhysController* controller );	///< removes controller from the world

	//< Performs a line test in the world
	bool							TestLineCollision(	const maFixVec3& start,
														const maFixVec3& end,
														eqCollisionInfo& coll,
														int rayMask = COLLISION_MASK_ALL, 
														const eqPhysCollisionFilter* filterParams = nullptr);

	//< Performs line tests of many lines, each result is the same as of TestLineCollision.
	//< Lines that are near each other are faster to test together: the objects are searched once per group of lines
	void							TestLinesCollision(	ArrayCRef<eqPhysLine> lines,
														ArrayRef<eqCollisionInfo> results,
														int rayMask = COLLISION_MASK_ALL,
														const eqPhysCollisionFilter* filterParams = nullptr);

	///< Pushes convex in the world for closest collision
	bool							TestConvexSweepCollision(const btCollisionShape* shape,
																const maQuat& rotation,
																const maFixVec3& start,
																const maFixVec3& end,
																eqCollisionInfo& coll,
																int rayMask = COLLISION_MASK_ALL, 
																const eqPhysCollisionFilter* filterParams = nullptr);
	///< Performs a line test for a single object.
	///< start, end are world coordinates
	bool							TestLineSingleObject(CEqCollisionObject* object,
															const maFixVec3& start,
															const maFixVec3& end,
															const maBox& raybox,
															eqCollisionInfo& coll,
															float closestHit,
															int rayMask,
															const eqPhysCollisionFilter* filterParams,
															void* args = nullptr);

	// Pushes a convex sweep for closest collision for a single object.
	///< start, end are world coordinates
	bool							TestConvexSweepSingleObject( CEqCollisionObject* object,
																const maFixVec3& start,
																const maFixVec3& end,
																const maBox& raybox,
																eqCollisionInfo& coll,
																float closestHit,
																int rayMask,
																const eqPhysCollisionFilter* filterParams,
																void* args = nullptr);

	///< draws physics bounding boxes
	void							DebugDrawBodies(int mode);

	///< Simulates physics
	void							SimulateStep( float deltaTime, int iteration);	///< simulates physics

	const eqPhysStepStats&			GetStepStats() const { return m_stepStats; }	///< statistics of the last step


	// checks collision (made especially for rays, but could be used in other situations)
	bool							CheckAllowContactTest(const eqPhysCollisionFilter* filterParams, const CEqCollisionObject* object);

	// checks that line and sweep tests can hit the object
	bool							CheckAllowCastTest(const eqPhysCollisionFilter* filterParams, const CEqCollisionObject* object, int rayMask);

	void							SetDebugRaycast(bool enable) {m_debugRaycast = enable;}

protected:

	///< assigns stable index to the object
	void							AssignPhysIndex(CEqCollisionObject* object);

	///< removes cached contacts of the objects removed from the broadphase
	void							RemoveCachedContacts();

	///< returns AABB of the body extended by motion in this step
	maBox						GetBodySweptAABB(const CEqRigidBody* body) const;

	///< detects body collisions
	void							DetectCollisionsSingle(CEqRigidBody* body);

	void							DetectBodyCollisions(CEqRigidBody* bodyA, CEqRigidBody* bodyB, float fDt);
	void							DetectStaticVsBodyCollision(CEqCollisionObject* staticObj, CEqRigidBody* bodyB, const maBox& bodyBox, PhysMeshContacts& meshContacts, float fDt);
	void							FinishStaticMeshContacts(CEqRigidBody* bodyB, PhysMeshContacts& meshContacts);
	void							AddStaticContactPair(CEqCollisionObject* staticObj, CEqRigidBody* bodyB, const eqCollisionInfo& coll, float iterDelta);

	// step stages
	void							SetupSolverContext(float deltaTime);
	void							RunCollisionDetection();
	void							WakeBody(CEqRigidBody* body);
	void							WakeJointPartners();
	void							WakeTouchedBodies(int firstDetected);
	void							GetStepEndVelocity(const CEqRigidBody* body, maVec3& linearVelocity, maVec3& angularVelocity) const;
	void							BuildContactRecords();
	void							BuildContactConstraints();
	void							AddPersistentContacts(int groupStart, const eqPhysContactCacheEntry* cacheEntry, uint usedMask);
	void							SolveConstraints();
	void							SolveContacts(bool useBias);
	void							StoreContactCache();
	void							UpdateIslandsAndSleep();
	void							SolveContinuous();
	void							ReportContacts();

	const eqPhysContactCacheEntry*	FindCachedContacts(uint64 key) const;

protected:

	class PreSimulateJob;
	class CollisionDetectionJob;

	PhysIntegrateEvent				m_preIntegrateEvt{ PP_SL };
	PhysIntegrateEvent				m_postIntegrateEvt{ PP_SL };

	CEqJobManager&					m_jobMng;
	PreSimulateJob*					m_preSimJob{ nullptr };
	CollisionDetectionJob*			m_collDetJob{ nullptr };
	Array<eqPhysSurfParam>			m_physSurfaceParams{ PP_SL };

	Array<CEqRigidBody*>			m_moveable{ PP_SL };
	Array<CEqRigidBody*>			m_dynObjects{ PP_SL };
	Array<CEqCollisionObject*>		m_staticObjects{ PP_SL };
	Array<CEqCollisionObject*>		m_ghostObjects{ PP_SL };

	Array<IEqPhysicsConstraint*>	m_constraints{ PP_SL };
	Array<IEqPhysController*>		m_controllers{ PP_SL };

	Array<CEqRigidBody*>			m_simMovingMoveables{ PP_SL };	// awake moveable bodies of the step
	Array<CEqRigidBody*>			m_simDetectBodies{ PP_SL };		// bodies that ran collision detection in this step
	Array<CEqRigidBody*>			m_simDetectPass{ PP_SL };		// bodies of the current collision detection pass
	Array<CEqRigidBody*>			m_simRecycleBodies{ PP_SL };	// bodies that skip collision detection (min frame time)
	Array<CEqRigidBody*>			m_solverBodies{ PP_SL };		// bodies simulated by the solver

	Array<eqPhysContactRecord>		m_contactRecords{ PP_SL };
	Array<eqPhysContactConstraint>	m_contactConstraints{ PP_SL };
	Array<IEqPhysicsConstraint*>	m_activeConstraints{ PP_SL };

	// persistent contacts sorted by pair key, double buffered
	Array<eqPhysContactCacheEntry>	m_contactCache{ PP_SL };
	Array<eqPhysCachedContactPoint>	m_contactCachePoints{ PP_SL };
	Array<eqPhysContactCacheEntry>	m_newContactCache{ PP_SL };
	Array<eqPhysCachedContactPoint>	m_newContactCachePoints{ PP_SL };

	Array<int>						m_islandParent{ PP_SL };
	Array<int>						m_islandAwake{ PP_SL };

	eqPhysSolverContext				m_solverCtx;
	eqPhysStepStats					m_stepStats;
	
	CEqPhysicsBroadphase*			m_broadphase{ nullptr };

	btDispatcherInfo*				m_dispatchInfo{ nullptr };
	btCollisionWorld*				m_collisionWorld{ nullptr };
	btCollisionConfiguration*		m_collConfig{ nullptr };
	btCollisionDispatcher*			m_collDispatcher{ nullptr };

	int								m_numRayQueries{ 0 };
	int								m_detectPassIdx{ 0 };
	uint							m_nextPhysIdx{ 1 };
	float							m_fDt{ 0.0f };
	bool							m_debugRaycast{ false };
};
