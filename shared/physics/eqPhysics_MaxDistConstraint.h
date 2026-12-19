//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Physics hinge joint
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "eqPhysics_Contstraint.h"

class CEqRigidBody;

class CEqMaxDistConstraint : public IEqPhysicsConstraint
{
public:
	CEqMaxDistConstraint();
	~CEqMaxDistConstraint();

	// keeps the distance between the points not greater than @maxDistance
	void			Init(	CEqRigidBody* body0, const maFixVec3& body0Pos,
							CEqRigidBody* body1, const maFixVec3& body1Pos,
							float maxDistance,
							int flags = 0);

	void			GetBodies(CEqRigidBody*& bodyA, CEqRigidBody*& bodyB) const override;
	void			PrepareSolver(const eqPhysSolverContext& ctx) override;
	void			WarmStart(const eqPhysSolverContext& ctx) override;
	void			Solve(const eqPhysSolverContext& ctx, bool useBias) override;
	void			Destroy() override;

protected:
	// configuration
	CEqRigidBody*	m_body0;
	CEqRigidBody*	m_body1;
	maFixVec3		m_body0Pos;
	maFixVec3		m_body1Pos;
	float			m_maxDistance;

	void			GetAxis(maVec3& rA, maVec3& rB, maVec3& axis, float& distance) const;

	eqPhysSoftness	m_softness;
	float			m_impulse{ 0.0f };		///< accumulated impulse along the axis applied to body1 (<= 0)
};
