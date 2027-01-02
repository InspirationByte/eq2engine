//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Physics constraint
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "eqPhysics_Solver.h"

class CEqRigidBody;

enum EConstraintFlags
{
    CONSTRAINT_FLAG_BODYA_NOIMPULSE = (1 << 0),
    CONSTRAINT_FLAG_BODYB_NOIMPULSE = (1 << 1),
    CONSTRAINT_FLAG_SKIP_INTERCOLLISION = (1 << 2),
};

// Constraint solved by the world soft step solver together with contacts.
// Each step the world calls PrepareSolver once, then WarmStart and Solve
// (with and without bias) for every substep.
class IEqPhysicsConstraint
{
	friend class CEqRigidBody;
	friend class CEqPhysicsWorld;

public:
					IEqPhysicsConstraint() = default;
	virtual			~IEqPhysicsConstraint() = default;

	void			SetEnabled(bool enable) { m_enabled = enable; }
	bool			IsEnabled()	const		{ return m_enabled; }

	// returns bodies linked by the constraint
	virtual void	GetBodies(CEqRigidBody*& bodyA, CEqRigidBody*& bodyB) const = 0;

	// computes everything that stays constant during the step
	virtual void	PrepareSolver(const eqPhysSolverContext& ctx) = 0;

	// applies impulses accumulated in the previous step
	virtual void	WarmStart(const eqPhysSolverContext& ctx) = 0;

	// solves velocities, @useBias enables position error correction
	virtual void	Solve(const eqPhysSolverContext& ctx, bool useBias) = 0;

	// implementation should remove all references to bodies etc - they've
	// been destroyed.
	virtual void	Destroy() = 0;

protected:
	// sets up solver bodies with CONSTRAINT_FLAG_BODYA_NOIMPULSE / BODYB_NOIMPULSE,
	// returns false if neither body moves in this step
	bool			SetupSolverBodies(CEqRigidBody* bodyA, CEqRigidBody* bodyB);

	// joint softness that respects the constraint timescale
	eqPhysSoftness	GetJointSoftness(const eqPhysSolverContext& ctx, float timescale) const;

	eqPhysSolverBody	m_solverBodyA;
	eqPhysSolverBody	m_solverBodyB;

    bool			m_enabled{ false };
    bool			m_satisfied{ true };
	bool			m_solverActive{ false };	// at least one body moves in this step
    int				m_flags{ 0 };
};