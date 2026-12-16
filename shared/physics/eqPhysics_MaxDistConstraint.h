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

	// @allowedDistance indicated how much the points are allowed to deviate.
	// @timescale indicates the timescale over which deviation is eliminated
	// (suggest a few times dt - be careful if there's a variable timestep!)
	// if @timescale < 0 then the value indicates the number of dts
	void			Init(	CEqRigidBody* body0, const maFixVec3& body0Pos,
							CEqRigidBody* body1, const maFixVec3& body1Pos,
							float maxDistance,
							int flags = 0);

	void			PreApply(float dt);
	bool			Apply(float dt);
	void			Destroy();

protected:
	// configuration
	CEqRigidBody*	m_body0;
	CEqRigidBody*	m_body1;
	maFixVec3		m_body0Pos;
	maFixVec3		m_body1Pos;
	float			m_maxDistance;
	// stuff that gets updated
	maVec3		m_R0;
	maVec3		m_R1;
	maFixVec3		m_worldPos;
	maVec3		m_currentRelPos0;
};
