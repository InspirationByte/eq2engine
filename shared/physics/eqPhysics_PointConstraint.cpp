//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Physics point constraint
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "eqPhysics_PointConstraint.h"
#include "eqPhysics_Body.h"

CEqPointConstraint::CEqPointConstraint() : m_body0(nullptr), m_body1(nullptr)
{
}

CEqPointConstraint::~CEqPointConstraint()
{
	if (m_body0)
		m_body0->RemoveConstraint(this);

	if (m_body1)
		m_body1->RemoveConstraint(this);

	Destroy();
}

void CEqPointConstraint::Init(CEqRigidBody* body0, const maFixVec3& body0Pos,
									CEqRigidBody* body1, const maFixVec3& body1Pos,
									float allowedDistance,
									float timescale, int flags)
{
	m_body0Pos = body0Pos;
	m_body1Pos = body1Pos;
	m_body0 = body0;
	m_body1 = body1;
	m_allowedDistance = allowedDistance;
	m_timescale = timescale;
	m_flags = flags;

	if (m_body0)
		m_body0->AddConstraint(this);

	if (m_body1)
		m_body1->AddConstraint(this);
}

void CEqPointConstraint::SetPoints(const maFixVec3& body0Pos, const maFixVec3& body1Pos)
{
	m_body0Pos = body0Pos;
	m_body1Pos = body1Pos;
}

void CEqPointConstraint::GetBodies(CEqRigidBody*& bodyA, CEqRigidBody*& bodyB) const
{
	bodyA = m_body0;
	bodyB = m_body1;
}

void CEqPointConstraint::GetArms(maVec3& rA, maVec3& rB, maFixVec3& pA, maFixVec3& pB) const
{
	const maVec3 anchorA = maRotateVector(maVec3(m_body0Pos), m_body0->GetOrientation());
	const maVec3 anchorB = maRotateVector(maVec3(m_body1Pos), m_body1->GetOrientation());

	pA = m_body0->GetPosition() + anchorA;
	pB = m_body1->GetPosition() + anchorB;

	// arms in body angular velocity convention: centre of mass - point
	rA = m_solverBodyA.GetCenterOfMassOffset() - anchorA;
	rB = m_solverBodyB.GetCenterOfMassOffset() - anchorB;
}

void CEqPointConstraint::PrepareSolver(const eqPhysSolverContext& ctx)
{
	m_satisfied = false;

	if (!SetupSolverBodies(m_body0, m_body1))
		return;

	m_softness = GetJointSoftness(ctx, m_timescale);

	if (!ctx.enableWarmStarting)
		m_linearImpulse = vec3_zero;
}

void CEqPointConstraint::WarmStart(const eqPhysSolverContext& ctx)
{
	maVec3 rA, rB;
	maFixVec3 pA, pB;
	GetArms(rA, rB, pA, pB);

	m_solverBodyA.ApplyImpulse(rA, -m_linearImpulse);
	m_solverBodyB.ApplyImpulse(rB, m_linearImpulse);
}

void CEqPointConstraint::Solve(const eqPhysSolverContext& ctx, bool useBias)
{
	maVec3 rA, rB;
	maFixVec3 pA, pB;
	GetArms(rA, rB, pA, pB);

	const maVec3 cdot = m_solverBodyB.GetPointVelocity(rB) - m_solverBodyA.GetPointVelocity(rA);

	maVec3 bias = vec3_zero;
	float massScale = 1.0f;
	float impulseScale = 0.0f;

	if (useBias)
	{
		maVec3 separation(pB - pA);

		// allowed deviation acts as a slop
		const float deviation = maLength(separation);
		if (deviation <= m_allowedDistance)
			separation = vec3_zero;
		else
			separation *= (deviation - m_allowedDistance) / deviation;

		bias = m_softness.biasRate * separation;
		massScale = m_softness.massScale;
		impulseScale = m_softness.impulseScale;
	}

	// K = (mA + mB) * I - [rA] * IA * [rA] - [rB] * IB * [rB]
	const maMat3 skewA = PhysSkewMatrix(rA);
	const maMat3 skewB = PhysSkewMatrix(rB);
	const float invMassSum = m_solverBodyA.invMass + m_solverBodyB.invMass;

	const maMat3 K = maScale3(invMassSum, invMassSum, invMassSum)
		- skewA * m_solverBodyA.invInertia * skewA
		- skewB * m_solverBodyB.invInertia * skewB;

	const float detK = maDet(K);
	if (maAbs(detK) < F_EPS * F_EPS)
		return;

	const maVec3 b = (!K) * (cdot + bias);
	const maVec3 impulse = -massScale * b - impulseScale * m_linearImpulse;
	m_linearImpulse += impulse;

	m_solverBodyA.ApplyImpulse(rA, -impulse);
	m_solverBodyB.ApplyImpulse(rB, impulse);
}

void CEqPointConstraint::Destroy()
{
	m_body0 = m_body1 = nullptr;
	SetEnabled(false);
}
