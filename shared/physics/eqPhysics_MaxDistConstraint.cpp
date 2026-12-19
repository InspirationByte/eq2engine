//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Physics point constraint
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "eqPhysics_MaxDistConstraint.h"
#include "eqPhysics_Body.h"

CEqMaxDistConstraint::CEqMaxDistConstraint() : m_body0(nullptr), m_body1(nullptr)
{
}

CEqMaxDistConstraint::~CEqMaxDistConstraint()
{
	if (m_body0)
		m_body0->RemoveConstraint(this);

	if (m_body1)
		m_body1->RemoveConstraint(this);

	Destroy();
}

void CEqMaxDistConstraint::Init(CEqRigidBody* body0, const maFixVec3& body0Pos,
										CEqRigidBody* body1, const maFixVec3& body1Pos,
										float maxDistance, int flags)
{
	m_body0Pos = body0Pos;
	m_body1Pos = body1Pos;
	m_body0 = body0;
	m_body1 = body1;
	m_maxDistance = maxDistance;
	m_flags = flags;

	if (m_body0)
		m_body0->AddConstraint(this);

	if (m_body1)
		m_body1->AddConstraint(this);
}

void CEqMaxDistConstraint::GetBodies(CEqRigidBody*& bodyA, CEqRigidBody*& bodyB) const
{
	bodyA = m_body0;
	bodyB = m_body1;
}

void CEqMaxDistConstraint::GetAxis(maVec3& rA, maVec3& rB, maVec3& axis, float& distance) const
{
	const maVec3 anchorA = maRotateVector(maVec3(m_body0Pos), m_body0->GetOrientation());
	const maVec3 anchorB = maRotateVector(maVec3(m_body1Pos), m_body1->GetOrientation());

	const maVec3 delta((m_body1->GetPosition() + anchorB) - (m_body0->GetPosition() + anchorA));
	distance = maLength(delta);
	axis = distance > F_EPS ? delta / distance : vec3_zero;

	// arms in body angular velocity convention: centre of mass - point
	rA = m_solverBodyA.GetCenterOfMassOffset() - anchorA;
	rB = m_solverBodyB.GetCenterOfMassOffset() - anchorB;
}

void CEqMaxDistConstraint::PrepareSolver(const eqPhysSolverContext& ctx)
{
	m_satisfied = false;

	if (!SetupSolverBodies(m_body0, m_body1))
		return;

	m_softness = GetJointSoftness(ctx, 0.0f);

	if (!ctx.enableWarmStarting)
		m_impulse = 0.0f;
}

void CEqMaxDistConstraint::WarmStart(const eqPhysSolverContext& ctx)
{
	maVec3 rA, rB, axis;
	float distance;
	GetAxis(rA, rB, axis, distance);

	const maVec3 P = m_impulse * axis;
	m_solverBodyA.ApplyImpulse(rA, -P);
	m_solverBodyB.ApplyImpulse(rB, P);
}

void CEqMaxDistConstraint::Solve(const eqPhysSolverContext& ctx, bool useBias)
{
	maVec3 rA, rB, axis;
	float distance;
	GetAxis(rA, rB, axis, distance);

	if (distance <= F_EPS)
		return;

	const float C = distance - m_maxDistance;

	float bias = 0.0f;
	float massScale = 1.0f;
	float impulseScale = 0.0f;

	if (C < 0.0f)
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

	const float k = m_solverBodyA.GetInvEffectiveMass(rA, axis) + m_solverBodyB.GetInvEffectiveMass(rB, axis);
	if (k <= 0.0f)
		return;

	const float vr = maDot(axis, m_solverBodyB.GetPointVelocity(rB) - m_solverBodyA.GetPointVelocity(rA));

	float impulse = -massScale * (vr + bias) / k - impulseScale * m_impulse;

	// pull only
	const float newImpulse = maMin(0.0f, m_impulse + impulse);
	impulse = newImpulse - m_impulse;
	m_impulse = newImpulse;

	const maVec3 P = impulse * axis;
	m_solverBodyA.ApplyImpulse(rA, -P);
	m_solverBodyB.ApplyImpulse(rB, P);
}

void CEqMaxDistConstraint::Destroy()
{
	m_body0 = m_body1 = nullptr;
	SetEnabled(false);
}
