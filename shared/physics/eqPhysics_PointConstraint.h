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
	// (suggest a few times dt - be careful if there's a variable timestep!)
	// if @timescale < 0 then the value indicates the number of dts
	void			Init(	CEqRigidBody* body0, const maFixVec3& body0Pos,
							CEqRigidBody* body1, const maFixVec3& body1Pos,
							float allowedDistance,
							float timescale = 1.0f,
							int flags = 0);

	void			PreApply(float dt);
	bool			Apply(float dt);
	void			Destroy();

protected:
	maFixVec3		m_body0Pos;
	CEqRigidBody*	m_body0;
	maFixVec3		m_body1Pos;
	CEqRigidBody*	m_body1;
	float			m_allowedDistance;
	float			m_timescale;

	// some values that we calculate once in PreApply
	maFixVec3	m_worldPos;	///< mid point of the two joint positions
	maVec3	m_R0;		///< position relative to body 0 (in world space)
	maVec3	m_R1;
	maVec3	m_VrExtra;	///< extra vel for restoring deviation
};
