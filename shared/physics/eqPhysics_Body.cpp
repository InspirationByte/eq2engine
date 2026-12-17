//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Rigid body
//////////////////////////////////////////////////////////////////////////////////

#include <btBulletCollisionCommon.h>

#include "core/core_common.h"
#include "core/ConVar.h"
#include "eqPhysics_Body.h"
#include "eqPhysics_Contstraint.h"

#include "render/IDebugOverlay.h"

#include "physics/BulletConvert.h"


//-----------------------------------------------------------------------------------------

DECLARE_CVAR(ph_showCollisionResponses, "0", nullptr, CV_CHEAT);
DECLARE_CVAR(ph_debugRigidBody, "0", nullptr, CV_CHEAT);

const float BODY_DAMPING_TIMESCALE = 1.0f;
const float BODY_MIN_ANGULAR_VELOCITY = 0.000001f;	// squared value

const float BODY_DEFAULT_GRAVITY = 9.81f;
const float BODY_ANGULAR_VELOCITY_DAMPING = 0.01f;//0.0125f;

const float BODY_FREEZE_TIME		= 0.5f;

const float BODY_MIN_VELOCITY		= 0.5f;
const float BODY_MIN_VELOCITY_ANG	= 0.5f;

const float BODY_MIN_VELOCITY_WAKE		= 0.02f;
const float BODY_MIN_VELOCITY_WAKE_ANG	= 0.05f;

CEqRigidBody::CEqRigidBody() : CEqCollisionObject()
{
	m_freezeTime = BODY_FREEZE_TIME;
	m_gravity = BODY_DEFAULT_GRAVITY;
}

CEqRigidBody::~CEqRigidBody()
{
	RemoveAllConstraints();
}

void CEqRigidBody::ClearContacts()
{
	CEqCollisionObject::ClearContacts();
	m_contactPairs.clear(false);
}

// constraints
void CEqRigidBody::AddConstraint( IEqPhysicsConstraint* constraint )
{
	m_constraints.append(constraint);
}

void CEqRigidBody::RemoveConstraint( IEqPhysicsConstraint* constraint )
{
	m_constraints.fastRemove(constraint);
}

void CEqRigidBody::RemoveAllConstraints()
{
	for(int i = 0; i < m_constraints.numElem(); i++)
		m_constraints[i]->SetEnabled(false);

	m_constraints.clear();
}

void CEqRigidBody::SetConstraintsUnsatisfied()
{
	for(int i = 0; i < m_constraints.numElem(); i++)
		m_constraints[i]->m_satisfied = false;
}

void CEqRigidBody::ComputeInertia(float scale)
{
	using namespace EqBulletUtils;

	ASSERT_MSG(m_shape != NULL, "CEqRigidBody(CEqCollisionObject) - did you forgot to call Initialize()?");

	btVector3 inertia;
	m_shape->calculateLocalInertia(m_mass*scale, inertia);

	ConvertBulletToDKVectors(m_inertia, inertia);

	m_invInertia = maVec3(m_inertia.x != 0.0f ? 1.0f / m_inertia.x: 0.0f,
							m_inertia.y != 0.0f ? 1.0f / m_inertia.y: 0.0f,
							m_inertia.z != 0.0f ? 1.0f / m_inertia.z: 0.0f);

	UpdateInertiaTensor();
}

void CEqRigidBody::SetMass(float mass, float inertiaScale /*= 1.0f*/)
{
	m_mass = mass;

	if(m_mass > 0)
		m_invMass = 1.0f / m_mass;
	else
		m_invMass = 0.0f;

	ComputeInertia(inertiaScale);
}

void CEqRigidBody::SetInertia(const maVec3& inertia)
{
	ASSERT(maIsValid(inertia));
	m_inertia = inertia;
	m_invInertia = maVec3(inertia.x != 0.0f ? 1.0f / inertia.x : 0.0f,
							inertia.y != 0.0f ? 1.0f / inertia.y : 0.0f,
							inertia.z != 0.0f ? 1.0f / inertia.z : 0.0f);

	UpdateInertiaTensor();
}

float CEqRigidBody::GetMass() const
{
	return m_mass;
}

float CEqRigidBody::GetInvMass() const
{
	return m_invMass;
}

bool CEqRigidBody::TryWake( bool velocityCheck )
{
	if(m_flags & BODY_FORCE_FREEZE)
		return false;

	if (velocityCheck &&
		maLengthSqr(m_linearVelocity) < BODY_MIN_VELOCITY_WAKE &&
		maLengthSqr(m_angularVelocity) < BODY_MIN_VELOCITY_WAKE_ANG)
	{
		return false;
	}

	m_flags &= ~BODY_FROZEN;
	m_freezeTime = BODY_FREEZE_TIME;
	return true;
}

void CEqRigidBody::Wake()
{
	m_flags &= ~(BODY_FROZEN | BODY_FORCE_FREEZE | BODY_FREEZE_PRESERVE_FORCES);
	m_freezeTime = BODY_FREEZE_TIME;
}

void CEqRigidBody::Freeze(bool allowForcePreservation)
{
	m_flags |= (BODY_FROZEN | BODY_FORCE_FREEZE | (allowForcePreservation ? BODY_FREEZE_PRESERVE_FORCES : 0));
}

bool CEqRigidBody::IsFrozen() const
{
	return m_flags & (BODY_FROZEN | BODY_FORCE_FREEZE);
}

bool CEqRigidBody::IsCanIntegrate(bool checkIgnore) const
{
	if(m_frameTimeAccumulator == 0.0f || (checkIgnore == m_minFrameTimeIgnoreMotion))
		return true;

	return false;
}

void CEqRigidBody::SetMinFrameTime( float time, bool ignoreMotion )
{
	if (m_minFrameTime != time || m_minFrameTimeIgnoreMotion != ignoreMotion)
		m_frameTimeAccumulator = 0.0f;

	m_minFrameTime = time;
	m_minFrameTimeIgnoreMotion = ignoreMotion;
}

float CEqRigidBody::GetMinFrametime() const
{
	return m_minFrameTime;
}

float CEqRigidBody::GetLastFrameTime() const
{
	return m_lastFrameTime;
}

float CEqRigidBody::GetAccumDeltaTime() const
{
	return m_frameTimeAccumulator;
}

void CEqRigidBody::Integrate(float delta)
{
	if( IsFrozen() )
	{
		if(!(m_flags & BODY_FREEZE_PRESERVE_FORCES))
		{
			// zero some forces
			m_totalTorque = vec3_zero;
			m_totalForce = vec3_zero;
			m_linearVelocity = vec3_zero;
			m_angularVelocity = vec3_zero;
		}

		return;
	}

	if(m_mass <= 0.0f)
		return;

	float frameTimeAccumulator = m_frameTimeAccumulator;
	bool ignoreMotion = m_minFrameTimeIgnoreMotion;

	if( frameTimeAccumulator < m_minFrameTime )
	{
		frameTimeAccumulator += delta;

		if(!ignoreMotion)
			return;
	}
	else if(ignoreMotion)
	{
		frameTimeAccumulator = 0.0f;
	}

	if(ignoreMotion)
	{
		m_lastFrameTime = delta;
	}
	else
	{
		m_lastFrameTime = frameTimeAccumulator + delta;
		frameTimeAccumulator = 0.0f;
	}

	// store
	m_frameTimeAccumulator = frameTimeAccumulator;

	// store previous position
	m_prevPosition = m_position;
	m_prevOrientation = m_orientation;
	
	// accumulate with custom delta time
	AccumulateForces( m_lastFrameTime );

#ifdef ENABLE_DEBUG_DRAWING
	if(ph_debugRigidBody.GetBool())
	{
		DbgText3D()
			.Position(m_position)
			.Distance(50.0f)
			.Color(ColorRGBA(1, 1, 1, 1))
			.Text(
				"Position: [%.2f %.2f %.2f]\n"
				"Lin. vel: [%.2f %.2f %.2f] (%.2f)\n"
				"Ang. vel: [%.2f %.2f %.2f]\n"
				"mass: %g\n",
				(float)m_position.x,(float)m_position.y,(float)m_position.z,
				(float)m_linearVelocity.x,(float)m_linearVelocity.y,(float)m_linearVelocity.z, (float)maLength(m_linearVelocity),
				(float)m_angularVelocity.x,(float)m_angularVelocity.y,(float)m_angularVelocity.z,
				(float)m_mass);
	}
#endif // ENABLE_DEBUG_DRAWING
}

void CEqRigidBody::Update(float time)
{
	maVec3 angularVelocity;

	// re-calculate velocity
	m_linearVelocity = (m_position - m_prevPosition) / time;

	const float r_time = 1.0f / time;
	const maQuat dq  = m_orientation * !m_prevOrientation;

	angularVelocity = maVec3(dq.x * 2.0 * r_time, dq.y * 2.0 * r_time, dq.z * 2.0 * r_time);

	if (dq.w < 0.0f)
		m_angularVelocity = -m_angularVelocity;

	m_angularVelocity = angularVelocity;

	// set for collision detection
	UpdateBoundingBoxTransform();
}

void CEqRigidBody::AccumulateForces(float time)
{
	maVec3 linearVelocity = m_linearVelocity;
	maVec3 angularVelocity = m_angularVelocity;
	maQuat orientation = m_orientation;

	const int flags = m_flags;

	if (!(flags & BODY_NO_AUTO_FREEZE))
	{
		if (maLengthSqr(linearVelocity) < BODY_MIN_VELOCITY &&
			maLengthSqr(angularVelocity) < BODY_MIN_VELOCITY_ANG)
		{
			m_freezeTime -= time;

			if (m_freezeTime < 0.0f)
				m_flags |= BODY_FROZEN;
		}
		else
			m_freezeTime = BODY_FREEZE_TIME;
	}

	// gravity to momentum
	linearVelocity += maVec3(0, -m_gravity, 0) * time;

	// apply force to momentum
	linearVelocity += m_totalForce * m_invMass * time;

	// clamp velocities
	{
		linearVelocity = maClamp(linearVelocity, (-16384.0f), (16384.0f));
		angularVelocity = maClamp(angularVelocity, (-16384.0f), (16384.0f));
	}

	ASSERT(maIsValid(m_totalTorque));

	// apply torque
	angularVelocity += (m_invInertiaTensor * m_totalTorque) * time;

	if( maLengthSqr(angularVelocity) < BODY_MIN_ANGULAR_VELOCITY )
		angularVelocity = vec3_zero;

	if(!(flags & BODY_DISABLE_DAMPING))
	{
		// apply damping to angular velocity
		const float scale = 1.0f - (BODY_ANGULAR_VELOCITY_DAMPING * time * BODY_DAMPING_TIMESCALE);

		if(scale > 0)
			angularVelocity *= scale;
		else
			angularVelocity = vec3_zero;
	}

	ASSERT(maIsValid(angularVelocity));

	// convert angular velocity to spinning
	// and accumulate
	const maQuat angVelSpinning = AngularVelocityToSpin(orientation, angularVelocity * m_angularFactor);
	ASSERT(angVelSpinning.isValid());

	orientation += (angVelSpinning * time);
	orientation.normalize();
	m_orientation = orientation;

	// move by computed linear velocity
	m_position += linearVelocity * m_linearFactor * time;

	// store applied velocities and orientation
	m_linearVelocity = linearVelocity;
	m_angularVelocity = angularVelocity;

	// clear them
	m_totalTorque = vec3_zero;
	m_totalForce = vec3_zero;

	m_flags |= COLLOBJ_BOUNDBOX_DIRTY;

	UpdateInertiaTensor();
}

void CEqRigidBody::UpdateInertiaTensor()
{
	const maVec3 inertia = m_invInertia;

	//rotateVector(m_centerOfMass, m_orientation);

	maMat3 orientMat(m_orientation);
	m_centerOfMassTrans = maRotateVector(m_centerOfMass, m_orientation);// orientMat*Vector3D(m_centerOfMass);
	m_invInertiaTensor = orientMat*maScale3(inertia.x, inertia.y, inertia.z)*maTranspose(orientMat);
}

void CEqRigidBody::SetCenterOfMass(const maFixVec3& center)
{
	m_centerOfMass = center;
	UpdateInertiaTensor();
}

const maFixVec3& CEqRigidBody::GetCenterOfMass() const
{
	return m_centerOfMass;
}

//--------------------

// applies local impulse
void CEqRigidBody::ApplyImpulse(const maFixVec3& rel_pos, const maVec3& impulse)
{
	m_linearVelocity += impulse * m_invMass;
	m_angularVelocity += m_invInertiaTensor * maCross(maVec3(rel_pos + m_centerOfMassTrans), impulse);

	ASSERT(maIsValid(m_linearVelocity));
	ASSERT(maIsValid(m_angularVelocity));
}


// applies world impulse
void CEqRigidBody::ApplyWorldImpulse(const maFixVec3& position, const maVec3& impulse)
{
	m_linearVelocity += impulse * m_invMass;
	m_angularVelocity += m_invInertiaTensor * maCross(maVec3((m_position - position) + m_centerOfMassTrans), impulse);

	ASSERT(maIsValid(m_linearVelocity));
	ASSERT(maIsValid(m_angularVelocity));
}

// applies local force
void CEqRigidBody::ApplyForce(const maFixVec3& rel_pos, const maVec3& force)
{
	m_totalForce += force;
	maVec3 torqueAdd = maCross(maVec3(rel_pos + m_centerOfMassTrans), force);
	m_totalTorque += torqueAdd;

	ASSERT(maIsValid(m_totalForce));
	ASSERT(maIsValid(m_totalTorque));
}

// applies world impulse
void CEqRigidBody::ApplyWorldForce(const maFixVec3& position, const maVec3& force)
{
	m_totalForce += force;
	maVec3 torqueAdd = maCross(maVec3((m_position - position) + m_centerOfMassTrans), force);
	m_totalTorque += torqueAdd;

	ASSERT(maIsValid(m_totalForce));
	ASSERT(maIsValid(m_totalTorque));
}

void CEqRigidBody::ApplyAngularImpulse(const maVec3& impulse)
{
	m_angularVelocity += m_invInertiaTensor*impulse;

	ASSERT(maIsValid(m_angularVelocity));
}

void CEqRigidBody::ApplyAngularImpulseAt(const maFixVec3& rel_pos, const maVec3& impulse)
{
	m_angularVelocity += m_invInertiaTensor * maCross(maVec3(rel_pos), impulse);

	ASSERT(maIsValid(m_angularVelocity));
}

void CEqRigidBody::ApplyLinearImpulse(const maVec3& impulse)
{
	m_linearVelocity += impulse * m_invMass;

	ASSERT(maIsValid(m_linearVelocity));
}

void CEqRigidBody::ApplyAngularForce(const maVec3& force)
{
	m_totalTorque += force;

	ASSERT(maIsValid(m_totalTorque));
}

void CEqRigidBody::ApplyAngularForceAt(const maFixVec3& rel_pos, const maVec3& force)
{
	m_totalTorque += maCross(maVec3(rel_pos), force);

	ASSERT(maIsValid(m_totalTorque));
}

void CEqRigidBody::ApplyLinearForce(const maVec3& force)
{
	m_totalForce += force;

	ASSERT(maIsValid(m_totalForce));
}

//--------------------

void CEqRigidBody::SetPosition(const maFixVec3& position)
{
	m_prevPosition = position;
	CEqCollisionObject::SetPosition(position);
}

void CEqRigidBody::SetOrientation(const maQuat& orient)
{
	m_prevOrientation = orient; 
	CEqCollisionObject::SetOrientation(orient);
}

void CEqRigidBody::SetTransform(const maTransform& trs)
{
	m_prevPosition = trs.t;
	m_prevOrientation = trs.r;
	CEqCollisionObject::SetTransform(trs);
}

const maFixVec3& CEqRigidBody::GetPrevPosition() const
{
	return m_prevPosition;
}

const maQuat& CEqRigidBody::GetPrevOrientation() const
{
	return m_prevOrientation;
}

//--------------------

const maVec3& CEqRigidBody::GetLinearVelocity() const
{
	return m_linearVelocity;
}

const maVec3& CEqRigidBody::GetAngularVelocity() const
{
	return m_angularVelocity;
}

//--------------------

maVec3 CEqRigidBody::GetVelocityAtLocalPoint(const maFixVec3& point) const
{
	// THIS IS WRONG
	return m_linearVelocity + maCross(m_angularVelocity, maVec3(point));
}

maVec3 CEqRigidBody::GetVelocityAtWorldPoint(const maFixVec3& point) const
{
	// THIS IS WRONG
	return m_linearVelocity + maCross(m_angularVelocity, maVec3(m_position-point));
}

float CEqRigidBody::ComputeImpulseDenominator(const maFixVec3& pos, const maVec3& normal) const
{
	maVec3 r0 = pos + m_centerOfMassTrans;
	maVec3 c0 = maCross(r0, normal);

	maVec3 vec = maCross(m_invInertiaTensor*c0, r0);

	return m_invMass + maDot(normal, vec);
}

//--------------------

void CEqRigidBody::SetLinearVelocity(const maVec3& velocity)
{
	ASSERT(maIsValid(velocity));

	// set linear momentum, BUT multiplied by it's mass
	m_linearVelocity = velocity;
}

void CEqRigidBody::SetAngularVelocity(const maVec3& velocity)
{
	ASSERT(maIsValid(velocity));
	m_angularVelocity = velocity;
}

void CEqRigidBody::SetLinearFactor(const maVec3& fac)
{
	ASSERT(maIsValid(fac));
	m_linearFactor = fac;
}

void CEqRigidBody::SetAngularFactor(const maVec3& fac)
{
	ASSERT(maIsValid(fac));
	m_angularFactor = fac;
}


//------------------------------

float CEqRigidBody::GetGravity() const
{
	return m_gravity;
}

void CEqRigidBody::SetGravity(float value)
{
	m_gravity = value;
}

const maMat3& CEqRigidBody::GetWorldInvInertiaTensor() const
{
	return m_invInertiaTensor;
}

//--------------------------------------------------------------------------------------------------------------------

//
// STATIC
//
maVec3 CEqRigidBody::ComputeFrictionVelocity(	const maVec3& collNormal,
												const maVec3& collPointVelocity,
												float normalImpulse, float denominator,
												float staticFriction, float dynamicFriction)
{
	const maVec3 tangent_vel = collPointVelocity - maDot(collPointVelocity, collNormal)  * collNormal;

	const float tangent_speed = maLength(tangent_vel);

	if (tangent_speed > 0.0f)
	{
		const maVec3 tangentVec = -tangent_vel / tangent_speed;

		if(denominator > 0.0f)
		{
			const float impulseToReverse = tangent_speed / denominator;
			const float impulseFromNormal = staticFriction * normalImpulse;

			const float frictionImpulse = (impulseToReverse < impulseFromNormal) ? impulseToReverse : dynamicFriction * normalImpulse;
			return tangentVec * frictionImpulse;
		}
	}

	return vec3_zero;
}

void CEqRigidBody::CopyValues(CEqRigidBody* dest, const CEqRigidBody* src)
{
	// TODO: state structure

	dest->m_orientation = src->m_orientation;
	dest->m_center = src->m_center;
	dest->m_position = src->m_position;
	dest->m_flags = src->m_flags;
	dest->m_erp = src->m_erp;

	dest->m_invInertiaTensor = src->m_invInertiaTensor;
	dest->m_linearVelocity = src->m_linearVelocity;
	dest->m_angularVelocity = src->m_angularVelocity;
	dest->m_linearFactor = src->m_linearFactor;
	dest->m_angularFactor = src->m_angularFactor;
	dest->m_totalTorque = src->m_totalTorque;
	dest->m_totalForce = src->m_totalForce;
	dest->m_inertia = src->m_inertia;
	dest->m_invInertia = src->m_invInertia;
	dest->m_centerOfMass = src->m_centerOfMass;
	dest->m_freezeTime = src->m_freezeTime;
	dest->m_minFrameTime = src->m_minFrameTime;
	dest->m_frameTimeAccumulator = src->m_frameTimeAccumulator;
	dest->m_lastFrameTime = src->m_lastFrameTime;
	dest->m_minFrameTimeIgnoreMotion = src->m_minFrameTimeIgnoreMotion;
	dest->m_centerOfMassTrans = src->m_centerOfMassTrans;
	dest->m_prevOrientation = src->m_prevOrientation;
	dest->m_prevPosition = src->m_prevPosition;
	dest->m_gravity = src->m_gravity;
	dest->m_mass = src->m_mass;
	dest->m_invMass = src->m_invMass;
}


float CEqRigidBody::ApplyImpulseResponseTo(eqContactPair& pair, float errorCorrectionFactor)
{
	maFixVec3 contactPoint = pair.position;
	maVec3 contactNormal = pair.normal;

	CEqCollisionObject* bodyA = pair.bodyA;
	CEqRigidBody* bodyB = (CEqRigidBody*)pair.bodyB;

	maFixVec3 contactRelativePosA(0);
	maFixVec3 contactRelativePosB;
	maVec3 contactVelocity;
	
	const bool bodyADynamic = bodyA->IsDynamic();
	
	// body B
	maVec3 relVelB;
	{
		contactRelativePosB = bodyB->GetPosition() - contactPoint;
		contactVelocity = relVelB = bodyB->GetVelocityAtLocalPoint(contactRelativePosB);
	}

	// body A
	if (bodyADynamic)
	{
		contactRelativePosA = bodyA->GetPosition() - contactPoint;
		contactVelocity -= static_cast<CEqRigidBody*>(bodyA)->GetVelocityAtLocalPoint(contactRelativePosA);;
	}

	const bool forceFrozenA = (bodyA->GetFlags() & BODY_FORCE_FREEZE);
	const bool forceFrozenB = (bodyB->GetFlags() & BODY_FORCE_FREEZE);

	float denominator = 0.0f;

	// check velocity from opposite object to add denominator
	// if object is frozen
	if(bodyADynamic && (!forceFrozenA /* || forceFrozenA && lengthSqr(relVelB) > 3.0f*/)) // TODO: unfreeze activation variable
		denominator += static_cast<CEqRigidBody*>(bodyA)->ComputeImpulseDenominator(contactRelativePosA, contactNormal);

	if(!forceFrozenB /* || forceFrozenB && lengthSqr(relVelA) > 3.0f*/) // TODO: unfreeze activation variable
		denominator += bodyB->ComputeImpulseDenominator(contactRelativePosB, contactNormal);

	if (denominator < 0.0000001f)
		return 0.0f;

	const float combinedRest = 1.0f + (pair.restitutionA + pair.restitutionB);
	const float combinedFriction = (pair.frictionA + pair.frictionB) * 0.5f;

	const float impulse = maDot(contactVelocity, contactNormal);
	const float jacDiagABInv = 1.0f  / denominator;

	const float penetrationImpulse = errorCorrectionFactor * jacDiagABInv;
	const float velocityImpulse = impulse * jacDiagABInv;

	const float velocityImpulseRest = impulse * combinedRest * jacDiagABInv;

	const float normalImpulse = maMax(0.0f, penetrationImpulse + velocityImpulse);
	const float normalImpulseRest = maMax(0.0f, penetrationImpulse + velocityImpulseRest);

	// apply impact based on point velocity
	const maVec3 impulseVector = contactNormal*normalImpulseRest;

#ifdef ENABLE_DEBUG_DRAWING
	if(ph_showCollisionResponses.GetBool())
	{
		const float vectorScale = 0.005f;

		DbgLine()
			.Start(contactPoint).End(contactPoint + impulseVector * vectorScale)
			.ColorStart(ColorRGBA(1, 0, 0, 1)).ColorEnd(ColorRGBA(1, 1, 0, 1))
			.Time(3.0f);

		DbgLine()
			.Start(contactPoint).End(contactPoint - impulseVector * vectorScale)
			.ColorStart(ColorRGBA(1, 0, 0, 1)).ColorEnd(ColorRGBA(1, 1, 0, 1))
			.Time(3.0f);

		DbgBox()
			.CenterSize(contactPoint, 0.1f)
			.Color(ColorRGBA(1, 1, 0, 1))
			.Time(3.0f);
	}
#endif

	const maVec3 frictionImpulse = ComputeFrictionVelocity(contactNormal, contactVelocity, normalImpulse, 
		denominator, combinedFriction, combinedFriction);

	const int pairFlag = pair.flags;

	const int bodyAFlags = bodyA->GetFlags();
	const int bodyBFlags = bodyB->GetFlags();

	// apply now
	if( bodyADynamic && 
		!(pairFlag & COLLPAIRFLAG_OBJECTA_NO_RESPONSE) && 
		!((bodyAFlags & BODY_INFINITEMASS) && (bodyBFlags & BODY_MOVEABLE)) &&
		!(bodyBFlags & COLLOBJ_DISABLE_RESPONSE) &&
		!(bodyAFlags & BODY_FORCE_FREEZE))
	{
		static_cast<CEqRigidBody*>(bodyA)->ApplyImpulse(contactRelativePosA, impulseVector - frictionImpulse);
		static_cast<CEqRigidBody*>(bodyA)->TryWake();
	}

	if( !(pairFlag & COLLPAIRFLAG_OBJECTB_NO_RESPONSE) && 
		!((bodyBFlags & BODY_INFINITEMASS) && (bodyAFlags & BODY_MOVEABLE)) &&
		!(bodyAFlags & COLLOBJ_DISABLE_RESPONSE) &&
		!(bodyBFlags & BODY_FORCE_FREEZE))
	{
		bodyB->ApplyImpulse(contactRelativePosB, -impulseVector + frictionImpulse);
		bodyB->TryWake();
	}

	return normalImpulse;
}
