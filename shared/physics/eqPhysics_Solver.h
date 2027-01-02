//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: Soft step solver data shared by contacts and constraints
//
//	The solver follows the soft step design of Box2D v3 (Erin Catto, MIT):
//	substepping, soft constraints with warm starting and relax iterations.
//
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "eqCollision_Pair.h"

class CEqRigidBody;
class CEqCollisionObject;

// collision tolerance, contacts are allowed to overlap this much without push out
static constexpr const float PHYS_LINEAR_SLOP = 0.005f;

// contacts closer than this are kept for speculative solving
static constexpr const float PHYS_SPECULATIVE_DISTANCE = 4.0f * PHYS_LINEAR_SLOP;

// upper limit of velocity based speculative distance
static constexpr const float PHYS_MAX_SPECULATIVE_DISTANCE = 1.0f;

// max contact points of one object pair used by the solver
static constexpr const int PHYS_MAX_PAIR_CONTACT_POINTS = 8;

// Soft constraint coefficients made from stiffness and damping ratio
struct eqPhysSoftness
{
	float	biasRate{ 0.0f };
	float	massScale{ 1.0f };
	float	impulseScale{ 0.0f };
};

eqPhysSoftness PhysMakeSoftness(float hertz, float dampingRatio, float h);

// Per step solver settings and values
struct eqPhysSolverContext
{
	float			dt{ 0.0f };				// step time
	float			inv_dt{ 0.0f };
	float			h{ 0.0f };				// substep time
	float			inv_h{ 0.0f };
	int				subStepCount{ 1 };

	eqPhysSoftness	contactSoftness;		// dynamic vs dynamic
	eqPhysSoftness	staticSoftness;			// dynamic vs static or non-moving
	eqPhysSoftness	jointSoftness;

	float			jointHertz{ 60.0f };
	float			jointDampingRatio{ 2.0f };
	float			contactPushMaxVelocity{ 3.0f };
	float			restitutionThreshold{ 1.0f };
	bool			enableWarmStarting{ true };
};

// One side of a constraint in the solver.
// Bodies that are not simulated in this step, static objects and sides without response
// have zero inverse mass; their velocity is read but never changed.
//
// Arms are passed in the angular velocity convention of CEqRigidBody:
// r = centre of mass - point, point velocity = v + w x r, impulse changes w by I^-1 * (r x P)
struct eqPhysSolverBody
{
	void			Setup(CEqRigidBody* body, bool allowResponse);

	bool			IsMovable() const { return movable; }
	bool			HasVelocity() const;

	maVec3		GetLinearVelocity() const;
	maVec3		GetAngularVelocity() const;
	maVec3		GetPointVelocity(const maVec3& r) const;

	maFixVec3		GetPosition() const;
	maQuat		GetOrientation() const;
	maVec3		GetCenterOfMassOffset() const;		// world space offset of centre of mass from position

	void			ApplyImpulse(const maVec3& r, const maVec3& impulse);
	void			ApplyAngularImpulse(const maVec3& impulse);

	// inverse effective mass of this side along direction n applied at arm r
	float			GetInvEffectiveMass(const maVec3& r, const maVec3& n) const;

	maMat3		invInertia{ 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	CEqRigidBody*	body{ nullptr };
	float			invMass{ 0.0f };
	bool			movable{ false };
};

// Persistent contact point of the object pair, kept between steps for warm starting
struct eqPhysCachedContactPoint
{
	maVec3		localAnchorA{ vec3_zero };			// relative to object A position in A local space
	maVec3		localAnchorB{ vec3_zero };
	maVec3		normal{ vec3_zero };					// world, from A to B
	maVec3		frictionImpulse{ vec3_zero };		// world
	float			normalImpulse{ 0.0f };
	float			friction{ 0.0f };
	float			restitution{ 0.0f };
	int				pairFlags{ 0 };			// ECollPairFlag in A / B order of the cache entry
};

// Contact cache of the object pair, A has smaller physics index than B
struct eqPhysContactCacheEntry
{
	uint64				key{ 0 };
	CEqCollisionObject*	objA{ nullptr };
	CEqCollisionObject*	objB{ nullptr };
	int					firstPoint{ 0 };
	int					numPoints{ 0 };
	int					touching{ 0 };		// had touching points in the last solved step
};

// Contact constraint point used during the step
struct eqPhysContactConstraint
{
	eqPhysSolverBody	bodyA;
	eqPhysSolverBody	bodyB;

	maVec3			normal{ vec3_zero };				// from A to B
	maVec3			tangent1{ vec3_zero };
	maVec3			tangent2{ vec3_zero };
	maVec3			rA{ vec3_zero };					// centre of mass - point
	maVec3			rB{ vec3_zero };
	maVec3			localAnchorA{ vec3_zero };		// relative to body A position in A local space
	maVec3			localAnchorB{ vec3_zero };
	maFixVec3			anchorA{ 0.0f };			// world anchors at the step start
	maFixVec3			anchorB{ 0.0f };
	maVec3			frictionImpulse{ vec3_zero };	// world friction impulse for warm starting

	float				baseSeparation{ 0.0f };
	float				normalMass{ 0.0f };
	float				tangentMass1{ 0.0f };
	float				tangentMass2{ 0.0f };
	float				normalImpulse{ 0.0f };
	float				tangentImpulse1{ 0.0f };
	float				tangentImpulse2{ 0.0f };
	float				totalNormalImpulse{ 0.0f };
	float				frictionScale{ 1.0f };		// of a contact with a static object, see PhysPrepareContact
	float				maxNormalImpulse{ 0.0f };
	float				relativeVelocity{ 0.0f };
	float				friction{ 0.0f };
	float				restitution{ 0.0f };

	CEqCollisionObject*	objA{ nullptr };
	CEqCollisionObject*	objB{ nullptr };
	int					pairFlags{ 0 };
	int					recordIdx{ -1 };	// contact record that reports this point, -1 for recycled contacts
	bool				staticPair{ false };
};

// Contact point found by the narrow-phase in this step, reported to the game callbacks
struct eqPhysContactRecord
{
	eqContactPair		pair;				// as passed to OnPreCollide
	maFixVec3			pointA{ 0.0f };				// point on pair.bodyA
	maFixVec3			pointB{ 0.0f };				// point on pair.bodyB
	maVec3			normalAB{ vec3_zero };			// normal from pair.bodyA to pair.bodyB before callbacks
	float				impactVelocity{ 0.0f };
	int					constraintIdx{ -1 };
	bool				reported{ false };	// OnPreCollide and OnCollide are called for this point
	bool				ghost{ false };
};

// Solver step statistics, see ph_stats
struct eqPhysStepStats
{
	int		detectBodies{ 0 };
	int		recycleBodies{ 0 };
	int		solverBodies{ 0 };
	int		contactRecords{ 0 };
	int		contactConstraints{ 0 };
	int		persistentPoints{ 0 };
	int		recycledConstraints{ 0 };
	int		warmStartedPoints{ 0 };
	int		jointConstraints{ 0 };
	int		islands{ 0 };
	int		sleptIslands{ 0 };
	int		wakePasses{ 0 };
	int		continuousBodies{ 0 };
	int		continuousHits{ 0 };
	int		cachedPairs{ 0 };
};

// Solver functions for contact constraints
void	PhysPrepareContact(eqPhysContactConstraint& cc, const eqPhysSolverContext& ctx);
void	PhysWarmStartContact(eqPhysContactConstraint& cc);
void	PhysSolveContactNormal(eqPhysContactConstraint& cc, const eqPhysSolverContext& ctx, bool useBias);
void	PhysSolveContactFriction(eqPhysContactConstraint& cc);	// after the normals of all points of the pair
void	PhysApplyRestitution(eqPhysContactConstraint& cc, const eqPhysSolverContext& ctx);

// Helpers
void	PhysComputeTangentBasis(const maVec3& n, maVec3& t1, maVec3& t2);
maMat3 PhysSkewMatrix(const maVec3& r);
