//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Physics angular limit constraint
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "eqPhysics_AngularLimitConstraint.h"
#include "eqPhysics_Body.h"

// rotation vector uses the same convention as CEqRigidBody angular velocity
static maVec3 physQuaternionToRotationVector(const maQuat& q)
{
	const maQuat shortest = (q.w < 0.0f) ? -q : q;
	const maVec3 v = shortest.asVector4D().xyz();

	const float sinHalfAngle = maLength(v);
	if (sinHalfAngle < F_EPS)
		return v * 2.0f;

	const float angle = 2.0f * maAtan2(sinHalfAngle, shortest.w);
	return v * (angle / sinHalfAngle);
}

CEqAngularLimitConstraint::~CEqAngularLimitConstraint()
{
	if (m_body0)
		m_body0->RemoveConstraint(this);

	if (m_body1)
		m_body1->RemoveConstraint(this);

	Destroy();
}

void CEqAngularLimitConstraint::Init(CEqRigidBody* body0, const maQuat& body0Frame,
									CEqRigidBody* body1, const maQuat& body1Frame,
									const maVec3& minLimit, const maVec3& maxLimit,
									float timescale, int flags)
{
	m_body0 = body0;
	m_body0Frame = body0Frame;
	m_body1 = body1;
	m_body1Frame = body1Frame;
	m_timescale = timescale;
	m_flags = flags;

	for (int i = 0; i < 3; ++i)
	{
		m_minLimit[i] = maMin(minLimit[i], maxLimit[i]);
		m_maxLimit[i] = maMax(minLimit[i], maxLimit[i]);
	}

	if (m_body0)
		m_body0->AddConstraint(this);

	if (m_body1)
		m_body1->AddConstraint(this);
}

maQuat CEqAngularLimitConstraint::GetJointRotation() const
{
	const maQuat frame0 = m_body0->GetOrientation() * m_body0Frame;
	const maQuat frame1 = m_body1->GetOrientation() * m_body1Frame;
	return !frame1 * frame0;
}


void CEqAngularLimitConstraint::GetBodies(CEqRigidBody*& bodyA, CEqRigidBody*& bodyB) const
{
	bodyA = m_body0;
	bodyB = m_body1;
}

maVec3 CEqAngularLimitConstraint::GetJointAngles(const maQuat& orientation0, const maQuat& orientation1) const
{
	const maQuat frame0 = orientation0 * m_body0Frame;
	const maQuat frame1 = orientation1 * m_body1Frame;

	// rotateVector() rotates by the conjugate, so angles around the axes have the opposite sign
	return -physQuaternionToRotationVector(!frame1 * frame0);
}

// rotates orientation the same way as CEqRigidBody::IntegratePosition does with angular velocity
static maQuat physPerturbOrientation(const maQuat& orientation, const maVec3& angle)
{
	maQuat result = orientation + AngularVelocityToSpin(orientation, angle);
	result.normalize();
	return result;
}

void CEqAngularLimitConstraint::PrepareSolver(const eqPhysSolverContext& ctx)
{
	m_satisfied = false;

	if (!SetupSolverBodies(m_body0, m_body1))
		return;

	m_softness = GetJointSoftness(ctx, m_timescale);

	const maQuat orientation0 = m_body0->GetOrientation();
	const maQuat orientation1 = m_body1->GetOrientation();
	const maVec3 angles = GetJointAngles(orientation0, orientation1);

	// numeric derivatives of joint angles by angular velocity of each body
	// keep the solver independent of quaternion and rotation vector conventions
	const float eps = 1e-3f;
	const float invEps = 1.0f / eps;
	maVec3 derivative0[3];
	maVec3 derivative1[3];
	for (int k = 0; k < 3; ++k)
	{
		maVec3 step = vec3_zero;
		step[k] = eps;

		derivative0[k] = (GetJointAngles(physPerturbOrientation(orientation0, step), orientation1) - angles) * invEps;
		derivative1[k] = (GetJointAngles(orientation0, physPerturbOrientation(orientation1, step)) - angles) * invEps;
	}

	for (int i = 0; i < 3; ++i)
	{
		m_jacobian0[i] = maVec3(derivative0[0][i], derivative0[1][i], derivative0[2][i]);
		m_jacobian1[i] = maVec3(derivative1[0][i], derivative1[1][i], derivative1[2][i]);

		float k = 0.0f;
		if (m_solverBodyA.IsMovable())
			k += maDot(m_jacobian0[i], m_solverBodyA.invInertia * m_jacobian0[i]);

		if (m_solverBodyB.IsMovable())
			k += maDot(m_jacobian1[i], m_solverBodyB.invInertia * m_jacobian1[i]);

		m_axialMass[i] = k > 0.0f ? 1.0f / k : 0.0f;

		if (!ctx.enableWarmStarting)
		{
			m_lowerImpulse[i] = 0.0f;
			m_upperImpulse[i] = 0.0f;
		}
	}
}

void CEqAngularLimitConstraint::WarmStart(const eqPhysSolverContext& ctx)
{
	for (int i = 0; i < 3; ++i)
	{
		const float impulse = m_lowerImpulse[i] - m_upperImpulse[i];
		m_solverBodyA.ApplyAngularImpulse(m_jacobian0[i] * impulse);
		m_solverBodyB.ApplyAngularImpulse(m_jacobian1[i] * impulse);
	}
}

void CEqAngularLimitConstraint::Solve(const eqPhysSolverContext& ctx, bool useBias)
{
	const maVec3 angles = GetJointAngles(m_body0->GetOrientation(), m_body1->GetOrientation());

	for (int i = 0; i < 3; ++i)
	{
		if (m_axialMass[i] <= 0.0f)
			continue;

		// lower limit
		{
			const float C = angles[i] - m_minLimit[i];

			float bias = 0.0f;
			float massScale = 1.0f;
			float impulseScale = 0.0f;

			if (C > 0.0f)
			{
				// speculative
				bias = C * ctx.inv_h;
			}
			else if (useBias)
			{
				bias = m_softness.biasRate * C;
				massScale = m_softness.massScale;
				impulseScale = m_softness.impulseScale;
			}

			const float cdot = maDot(m_jacobian0[i], m_solverBodyA.GetAngularVelocity()) + maDot(m_jacobian1[i], m_solverBodyB.GetAngularVelocity());

			float impulse = -m_axialMass[i] * massScale * (cdot + bias) - impulseScale * m_lowerImpulse[i];
			const float newImpulse = maMax(m_lowerImpulse[i] + impulse, 0.0f);
			impulse = newImpulse - m_lowerImpulse[i];
			m_lowerImpulse[i] = newImpulse;

			m_solverBodyA.ApplyAngularImpulse(m_jacobian0[i] * impulse);
			m_solverBodyB.ApplyAngularImpulse(m_jacobian1[i] * impulse);
		}

		// upper limit
		{
			const float C = m_maxLimit[i] - angles[i];

			float bias = 0.0f;
			float massScale = 1.0f;
			float impulseScale = 0.0f;

			if (C > 0.0f)
			{
				// speculative
				bias = C * ctx.inv_h;
			}
			else if (useBias)
			{
				bias = m_softness.biasRate * C;
				massScale = m_softness.massScale;
				impulseScale = m_softness.impulseScale;
			}

			const float cdot = -(maDot(m_jacobian0[i], m_solverBodyA.GetAngularVelocity()) + maDot(m_jacobian1[i], m_solverBodyB.GetAngularVelocity()));

			float impulse = -m_axialMass[i] * massScale * (cdot + bias) - impulseScale * m_upperImpulse[i];
			const float newImpulse = maMax(m_upperImpulse[i] + impulse, 0.0f);
			impulse = newImpulse - m_upperImpulse[i];
			m_upperImpulse[i] = newImpulse;

			m_solverBodyA.ApplyAngularImpulse(m_jacobian0[i] * -impulse);
			m_solverBodyB.ApplyAngularImpulse(m_jacobian1[i] * -impulse);
		}
	}
}

void CEqAngularLimitConstraint::Destroy()
{
	m_body0 = m_body1 = nullptr;
	SetEnabled(false);
}
