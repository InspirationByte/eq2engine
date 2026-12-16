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

static maQuat physRotationVectorToQuaternion(const maVec3& rotVec)
{
	const float angle = maLength(rotVec);
	if (angle < F_EPS)
		return qidentity;

	return maQuat(angle, rotVec / angle);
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

void CEqAngularLimitConstraint::PreApply(float dt)
{
	m_satisfied = false;
	m_targetVel = 0.0f;

	// rotateVector() rotates by the conjugate, so angles around the axes have the opposite sign
	const maVec3 jointAngles = -physQuaternionToRotationVector(GetJointRotation());

	maVec3 limitedAngles;
	for (int i = 0; i < 3; ++i)
		limitedAngles[i] = maClamp(jointAngles[i], m_minLimit[i], m_maxLimit[i]);

	if (maLengthSqr(limitedAngles - jointAngles) < maSqr(F_EPS))
		return;

	const maVec3 limitedRotVec = -limitedAngles;

	// orientation of body0 that keeps the joint at the limit
	const maQuat frame1 = m_body1->GetOrientation() * m_body1Frame;
	const maQuat targetOrientation0 = frame1 * physRotationVectorToQuaternion(limitedRotVec) * !m_body0Frame;

	const maVec3 error = physQuaternionToRotationVector(targetOrientation0 * !m_body0->GetOrientation());
	const float errorAmount = maLengthSqr(error);
	if (errorAmount < maSqr(F_EPS))
		return;

	m_axis = error / errorAmount;
	m_targetVel = errorAmount / maMax(m_timescale, dt);
}

bool CEqAngularLimitConstraint::Apply(float dt)
{
	m_satisfied = true;

	if (m_targetVel <= 0.0f)
		return false;

	const float relativeVel = maDot(m_body0->GetAngularVelocity() - m_body1->GetAngularVelocity(), m_axis);
	if (relativeVel >= m_targetVel)
		return false;

	float denominator = 0.0f;
	if (!(m_flags & CONSTRAINT_FLAG_BODYA_NOIMPULSE))
		denominator += maDot(m_axis, m_body0->GetWorldInvInertiaTensor() * m_axis);

	if (!(m_flags & CONSTRAINT_FLAG_BODYB_NOIMPULSE))
		denominator += maDot(m_axis, m_body1->GetWorldInvInertiaTensor() * m_axis);

	if (denominator < F_EPS)
		return false;

	const maVec3 impulse = ((m_targetVel - relativeVel) / denominator) * m_axis;

	if (!(m_flags & CONSTRAINT_FLAG_BODYA_NOIMPULSE))
		m_body0->ApplyAngularImpulse(impulse);

	if (!(m_flags & CONSTRAINT_FLAG_BODYB_NOIMPULSE))
		m_body1->ApplyAngularImpulse(-impulse);

	m_body0->TryWake();
	m_body1->TryWake();

	m_body0->SetConstraintsUnsatisfied();
	m_body1->SetConstraintsUnsatisfied();

	return true;
}

void CEqAngularLimitConstraint::Destroy()
{
	m_body0 = m_body1 = nullptr;
	SetEnabled(false);
}
