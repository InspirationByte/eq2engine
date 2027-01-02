//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: Soft step solver - solver bodies and contact constraints
//
//	Contact solver follows Box2D v3 contact_solver.c (Erin Catto, MIT)
//
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "eqPhysics_Body.h"
#include "eqPhysics_Contstraint.h"

static constexpr const float PHYS_FRICTION_FADE_DEPTH_START = 2.0f * PHYS_LINEAR_SLOP;	// overlap with a static object, full friction
static constexpr const float PHYS_FRICTION_FADE_DEPTH_END = 6.0f * PHYS_LINEAR_SLOP;	// no friction

eqPhysSoftness PhysMakeSoftness(float hertz, float dampingRatio, float h)
{
	if (hertz <= 0.0f)
		return eqPhysSoftness{ 0.0f, 1.0f, 0.0f };

	const float omega = 2.0f * M_PI_F * hertz;
	const float a1 = 2.0f * dampingRatio + h * omega;
	const float a2 = h * omega * a1;
	const float a3 = 1.0f / (1.0f + a2);

	eqPhysSoftness soft;
	soft.biasRate = omega / a1;
	soft.massScale = a2 * a3;
	soft.impulseScale = a3;
	return soft;
}

void PhysComputeTangentBasis(const maVec3& n, maVec3& t1, maVec3& t2)
{
	// Erin Catto, "Computing a basis" (box2d.org)
	if (maAbs(n.x) >= 0.57735027f)
		t1 = maNormalize(maVec3(n.y, -n.x, 0.0f));
	else
		t1 = maNormalize(maVec3(0.0f, n.z, -n.y));

	t2 = maCross(n, t1);
}

maMat3 PhysSkewMatrix(const maVec3& r)
{
	// PhysSkewMatrix(r) * v == cross(r, v)
	return maMat3(
		0.0f, -r.z, r.y,
		r.z, 0.0f, -r.x,
		-r.y, r.x, 0.0f);
}

//-------------------------------------------------------------------------------------------------

void eqPhysSolverBody::Setup(CEqRigidBody* rigidBody, bool allowResponse)
{
	body = rigidBody;
	movable = rigidBody && allowResponse && rigidBody->m_solverIdx >= 0 && rigidBody->m_invMass > 0.0f;

	if (movable)
	{
		invMass = rigidBody->m_invMass;
		invInertia = rigidBody->m_invInertiaTensor;
	}
	else
	{
		invMass = 0.0f;
		invInertia = maMat3(0, 0, 0, 0, 0, 0, 0, 0, 0);
	}
}

bool eqPhysSolverBody::HasVelocity() const
{
	// bodies that are not simulated in this step don't move
	return body && (body->m_solverIdx >= 0 || !body->IsFrozen());
}

maVec3 eqPhysSolverBody::GetLinearVelocity() const
{
	return HasVelocity() ? body->m_linearVelocity : vec3_zero;
}

maVec3 eqPhysSolverBody::GetAngularVelocity() const
{
	return HasVelocity() ? body->m_angularVelocity : vec3_zero;
}

maVec3 eqPhysSolverBody::GetPointVelocity(const maVec3& r) const
{
	if (!HasVelocity())
		return vec3_zero;

	return body->m_linearVelocity + maCross(body->m_angularVelocity, r);
}

maFixVec3 eqPhysSolverBody::GetPosition() const
{
	return body ? body->m_position : maFixVec3(0.0f);
}

maQuat eqPhysSolverBody::GetOrientation() const
{
	return body ? body->m_orientation : qidentity;
}

maVec3 eqPhysSolverBody::GetCenterOfMassOffset() const
{
	return body ? maVec3(body->m_centerOfMassTrans) : vec3_zero;
}

void eqPhysSolverBody::ApplyImpulse(const maVec3& r, const maVec3& impulse)
{
	if (!movable)
		return;

	body->m_linearVelocity += impulse * invMass;
	body->m_angularVelocity += invInertia * maCross(r, impulse);
}

void eqPhysSolverBody::ApplyAngularImpulse(const maVec3& impulse)
{
	if (!movable)
		return;

	body->m_angularVelocity += invInertia * impulse;
}

float eqPhysSolverBody::GetInvEffectiveMass(const maVec3& r, const maVec3& n) const
{
	if (!movable)
		return 0.0f;

	const maVec3 rn = maCross(r, n);
	return invMass + maDot(rn, invInertia * rn);
}

//-------------------------------------------------------------------------------------------------

static maFixVec3 physGetCurrentAnchor(const eqPhysSolverBody& solverBody, const maVec3& localAnchor, const maFixVec3& stepAnchor)
{
	// anchors of bodies that don't move in this step stay at the step start position
	if (!solverBody.IsMovable() && !(solverBody.body && solverBody.body->IsKinematic()))
		return stepAnchor;

	return solverBody.GetPosition() + maRotateVector(localAnchor, solverBody.GetOrientation());
}

void PhysPrepareContact(eqPhysContactConstraint& cc, const eqPhysSolverContext& ctx)
{
	eqPhysSolverBody& bodyA = cc.bodyA;
	eqPhysSolverBody& bodyB = cc.bodyB;

	const maFixVec3 posA = bodyA.GetPosition();
	const maFixVec3 posB = bodyB.GetPosition();

	cc.rA = bodyA.body ? maVec3(posA + bodyA.GetCenterOfMassOffset() - cc.anchorA) : vec3_zero;
	cc.rB = bodyB.body ? maVec3(posB + bodyB.GetCenterOfMassOffset() - cc.anchorB) : vec3_zero;

	if (bodyA.body)
		cc.localAnchorA = maRotateVector(maVec3(cc.anchorA - posA), !bodyA.GetOrientation());

	if (bodyB.body)
		cc.localAnchorB = maRotateVector(maVec3(cc.anchorB - posB), !bodyB.GetOrientation());

	PhysComputeTangentBasis(cc.normal, cc.tangent1, cc.tangent2);

	const float kNormal = bodyA.GetInvEffectiveMass(cc.rA, cc.normal) + bodyB.GetInvEffectiveMass(cc.rB, cc.normal);
	const float kTangent1 = bodyA.GetInvEffectiveMass(cc.rA, cc.tangent1) + bodyB.GetInvEffectiveMass(cc.rB, cc.tangent1);
	const float kTangent2 = bodyA.GetInvEffectiveMass(cc.rA, cc.tangent2) + bodyB.GetInvEffectiveMass(cc.rB, cc.tangent2);

	cc.normalMass = kNormal > 0.0f ? 1.0f / kNormal : 0.0f;
	cc.tangentMass1 = kTangent1 > 0.0f ? 1.0f / kTangent1 : 0.0f;
	cc.tangentMass2 = kTangent2 > 0.0f ? 1.0f / kTangent2 : 0.0f;

	const maVec3 dv = bodyB.GetPointVelocity(cc.rB) - bodyA.GetPointVelocity(cc.rA);
	cc.relativeVelocity = maDot(cc.normal, dv);

	cc.maxNormalImpulse = 0.0f;
	cc.totalNormalImpulse = 0.0f;

	// The impulse that pushes a body out of a static object is not a load. With its friction the contacts of
	// a body stuck on a corner held each other: the more they pushed, the stronger was the friction
	cc.frictionScale = cc.staticPair ? maRemapValClamp(-cc.baseSeparation, PHYS_FRICTION_FADE_DEPTH_START, PHYS_FRICTION_FADE_DEPTH_END, 1.0f, 0.0f) : 1.0f;

	if (ctx.enableWarmStarting)
	{
		// friction impulse of the previous step projected to the new tangents
		cc.tangentImpulse1 = maDot(cc.frictionImpulse, cc.tangent1);
		cc.tangentImpulse2 = maDot(cc.frictionImpulse, cc.tangent2);
	}
	else
	{
		cc.normalImpulse = 0.0f;
		cc.tangentImpulse1 = 0.0f;
		cc.tangentImpulse2 = 0.0f;
	}
}

void PhysWarmStartContact(eqPhysContactConstraint& cc)
{
	const maVec3 impulse = cc.normalImpulse * cc.normal + cc.tangentImpulse1 * cc.tangent1 + cc.tangentImpulse2 * cc.tangent2;

	cc.bodyA.ApplyImpulse(cc.rA, -impulse);
	cc.bodyB.ApplyImpulse(cc.rB, impulse);
}

void PhysSolveContactNormal(eqPhysContactConstraint& cc, const eqPhysSolverContext& ctx, bool useBias)
{
	eqPhysSolverBody& bodyA = cc.bodyA;
	eqPhysSolverBody& bodyB = cc.bodyB;

	// current separation from the anchors moved with the bodies
	const maFixVec3 pA = physGetCurrentAnchor(bodyA, cc.localAnchorA, cc.anchorA);
	const maFixVec3 pB = physGetCurrentAnchor(bodyB, cc.localAnchorB, cc.anchorB);
	const float separation = cc.baseSeparation + maDot(maVec3((pB - cc.anchorB) - (pA - cc.anchorA)), cc.normal);

	const eqPhysSoftness& softness = (bodyA.IsMovable() && bodyB.IsMovable()) ? ctx.contactSoftness : ctx.staticSoftness;

	float bias = 0.0f;
	float massScale = 1.0f;
	float impulseScale = 0.0f;

	if (separation > 0.0f)
	{
		// speculative
		bias = separation * ctx.inv_h;
	}
	else if (useBias)
	{
		bias = maMax(softness.biasRate * separation, -ctx.contactPushMaxVelocity);
		massScale = softness.massScale;
		impulseScale = softness.impulseScale;
	}

	// non-penetration
	{
		const maVec3 dv = bodyB.GetPointVelocity(cc.rB) - bodyA.GetPointVelocity(cc.rA);
		const float vn = maDot(dv, cc.normal);

		float impulse = -cc.normalMass * massScale * (vn + bias) - impulseScale * cc.normalImpulse;

		const float newImpulse = maMax(cc.normalImpulse + impulse, 0.0f);
		impulse = newImpulse - cc.normalImpulse;
		cc.normalImpulse = newImpulse;
		cc.maxNormalImpulse = maMax(cc.maxNormalImpulse, impulse);

		const maVec3 P = impulse * cc.normal;
		bodyA.ApplyImpulse(cc.rA, -P);
		bodyB.ApplyImpulse(cc.rB, P);
	}
}

void PhysSolveContactFriction(eqPhysContactConstraint& cc)
{
	eqPhysSolverBody& bodyA = cc.bodyA;
	eqPhysSolverBody& bodyB = cc.bodyB;

	{
		const maVec3 dv = bodyB.GetPointVelocity(cc.rB) - bodyA.GetPointVelocity(cc.rA);

		const float vt1 = maDot(dv, cc.tangent1);
		const float vt2 = maDot(dv, cc.tangent2);

		float newImpulse1 = cc.tangentImpulse1 - cc.tangentMass1 * vt1;
		float newImpulse2 = cc.tangentImpulse2 - cc.tangentMass2 * vt2;

		// friction cone
		const float maxFriction = cc.friction * cc.frictionScale * cc.normalImpulse;
		const float impulseLenSqr = newImpulse1 * newImpulse1 + newImpulse2 * newImpulse2;
		if (impulseLenSqr > maxFriction * maxFriction)
		{
			const float scale = impulseLenSqr > 0.0f ? maxFriction / maSqrt(impulseLenSqr) : 0.0f;
			newImpulse1 *= scale;
			newImpulse2 *= scale;
		}

		const float impulse1 = newImpulse1 - cc.tangentImpulse1;
		const float impulse2 = newImpulse2 - cc.tangentImpulse2;
		cc.tangentImpulse1 = newImpulse1;
		cc.tangentImpulse2 = newImpulse2;

		const maVec3 P = impulse1 * cc.tangent1 + impulse2 * cc.tangent2;
		bodyA.ApplyImpulse(cc.rA, -P);
		bodyB.ApplyImpulse(cc.rB, P);
	}
}

void PhysApplyRestitution(eqPhysContactConstraint& cc, const eqPhysSolverContext& ctx)
{
	if (cc.restitution <= 0.0f)
		return;

	if (cc.relativeVelocity > -ctx.restitutionThreshold || cc.maxNormalImpulse <= 0.0f)
		return;

	const maVec3 dv = cc.bodyB.GetPointVelocity(cc.rB) - cc.bodyA.GetPointVelocity(cc.rA);
	const float vn = maDot(dv, cc.normal);

	float impulse = -cc.normalMass * (vn + cc.restitution * cc.relativeVelocity);

	const float newImpulse = maMax(cc.normalImpulse + impulse, 0.0f);
	impulse = newImpulse - cc.normalImpulse;
	cc.normalImpulse = newImpulse;
	cc.maxNormalImpulse = maMax(cc.maxNormalImpulse, impulse);
	cc.totalNormalImpulse += impulse;

	const maVec3 P = impulse * cc.normal;
	cc.bodyA.ApplyImpulse(cc.rA, -P);
	cc.bodyB.ApplyImpulse(cc.rB, P);
}

//-------------------------------------------------------------------------------------------------

bool IEqPhysicsConstraint::SetupSolverBodies(CEqRigidBody* bodyA, CEqRigidBody* bodyB)
{
	m_solverBodyA.Setup(bodyA, !(m_flags & CONSTRAINT_FLAG_BODYA_NOIMPULSE));
	m_solverBodyB.Setup(bodyB, !(m_flags & CONSTRAINT_FLAG_BODYB_NOIMPULSE));

	m_solverActive = m_solverBodyA.IsMovable() || m_solverBodyB.IsMovable();
	return m_solverActive;
}

eqPhysSoftness IEqPhysicsConstraint::GetJointSoftness(const eqPhysSolverContext& ctx, float timescale) const
{
	float hertz = ctx.jointHertz;

	// timescale is the time over which the joint error is eliminated
	if (timescale > 0.0f)
		hertz = maMin(hertz, 1.0f / timescale);

	// keep the joint stable at the substep rate
	hertz = maMin(hertz, 0.25f * ctx.inv_h);

	return PhysMakeSoftness(hertz, ctx.jointDampingRatio, ctx.h);
}
