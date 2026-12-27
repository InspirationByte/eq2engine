//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Physics point constraint
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "eqPhysics_Contstraint.h"

class CEqRigidBody;

class CEqPointConstraint : public IEqPhysicsConstraint
{
public:
	CEqPointConstraint();
	~CEqPointConstraint();

	// @allowedDistance indicated how much the points are allowed to deviate.
	// @timescale indicates the timescale over which deviation is eliminated
	// (limits the joint stiffness, 0 uses the world joint stiffness)
	void			Init(	CEqRigidBody* body0, const maFixVec3& body0Pos,
							CEqRigidBody* body1, const maFixVec3& body1Pos,
							float allowedDistance,
							float timescale = 1.0f,
							int flags = 0);

	void			SetPoints(const maFixVec3& body0Pos, const maFixVec3& body1Pos);

	void			GetBodies(CEqRigidBody*& bodyA, CEqRigidBody*& bodyB) const override;
	void			PrepareSolver(const eqPhysSolverContext& ctx) override;
	void			WarmStart(const eqPhysSolverContext& ctx) override;
	void			Solve(const eqPhysSolverContext& ctx, bool useBias) override;
	void			Destroy() override;

protected:
	void			GetArms(maVec3& rA, maVec3& rB, maFixVec3& pA, maFixVec3& pB) const;

	maFixVec3		m_body0Pos;
	CEqRigidBody*	m_body0;
	maFixVec3		m_body1Pos;
	CEqRigidBody*	m_body1;
	float			m_allowedDistance;
	float			m_timescale;

	eqPhysSoftness	m_softness;
	maVec3		m_linearImpulse{ vec3_zero };	///< accumulated impulse applied to body1
};
