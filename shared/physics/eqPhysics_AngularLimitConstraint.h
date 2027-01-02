//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Physics angular limit constraint
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "eqPhysics_Contstraint.h"

class CEqRigidBody;

// Limits rotation of body0 joint frame relative to body1 joint frame.
// Rotation is measured as a rotation vector in body1 joint frame axes
// and each component is kept within [minLimit, maxLimit]; equal limits lock the axis.
// Use together with CEqPointConstraint to make a ragdoll joint.
class CEqAngularLimitConstraint : public IEqPhysicsConstraint
{
public:
	CEqAngularLimitConstraint() = default;
	~CEqAngularLimitConstraint();

	// @body0Frame and @body1Frame are joint frame orientations relative to the bodies.
	// @minLimit and @maxLimit are angles in radians, swapped values are allowed.
	// @timescale indicates the timescale over which limit violation is eliminated
	void			Init(	CEqRigidBody* body0, const maQuat& body0Frame,
							CEqRigidBody* body1, const maQuat& body1Frame,
							const maVec3& minLimit, const maVec3& maxLimit,
							float timescale = 1.0f,
							int flags = 0);

	void			GetBodies(CEqRigidBody*& bodyA, CEqRigidBody*& bodyB) const override;
	void			PrepareSolver(const eqPhysSolverContext& ctx) override;
	void			WarmStart(const eqPhysSolverContext& ctx) override;
	void			Solve(const eqPhysSolverContext& ctx, bool useBias) override;
	void			Destroy() override;

	void			SetLimits(const maVec3& minLimit, const maVec3& maxLimit);

	// makes the limits hold the angles
	void			ExtendLimits(const maVec3& angles);

	// spring that turns the joint to the angles (muscles), @hertz is its stiffness: the frequency of the swing
	// that the bodies would have on it. 0 turns it off.
	void			SetMotor(const maVec3& targetAngles, float hertz);

	// torque that resists the rotation of the joint while the motor is off
	void			SetFriction(float torque);

	// the angles that are limited, for the current orientations of the bodies
	maVec3		GetAngles() const;

	// the angles for the given body orientations
	maVec3		GetJointAngles(const maQuat& orientation0, const maQuat& orientation1) const;

	// returns rotation of body0 joint frame relative to body1 joint frame
	maQuat		GetJointRotation() const;

protected:
	maQuat		m_body0Frame{ qidentity };
	CEqRigidBody*	m_body0{ nullptr };
	maQuat		m_body1Frame{ qidentity };
	CEqRigidBody*	m_body1{ nullptr };
	maVec3		m_minLimit{ vec3_zero };
	maVec3		m_maxLimit{ vec3_zero };
	float			m_timescale{ 1.0f };

	maVec3		m_motorAngles{ vec3_zero };
	float			m_motorHertz{ 0.0f };
	float			m_friction{ 0.0f };

	eqPhysSoftness	m_softness;
	eqPhysSoftness	m_motorSoftness;

	// angle rates by angular velocities of the bodies, computed at the step start:
	// d(angle[i]) / dt = dot(m_jacobian0[i], w0) + dot(m_jacobian1[i], w1)
	maVec3		m_jacobian0[3];
	maVec3		m_jacobian1[3];
	float			m_axialMass[3]{ 0.0f, 0.0f, 0.0f };

	// accumulated impulses of motor (friction), lower and upper limits
	float			m_motorImpulse[3]{ 0.0f, 0.0f, 0.0f };
	float			m_lowerImpulse[3]{ 0.0f, 0.0f, 0.0f };
	float			m_upperImpulse[3]{ 0.0f, 0.0f, 0.0f };
};
