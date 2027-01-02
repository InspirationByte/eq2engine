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

const float BODY_MIN_VELOCITY_KINEMATIC	= 1e-6f;

maVec3 QuaternionToRotationVector(const maQuat& q)
{
	const maQuat shortest = (q.w < 0.0f) ? -q : q;
	const maVec3 v = shortest.asVector4D().xyz();

	const float sinHalfAngle = maLength(v);
	if (sinHalfAngle < F_EPS)
		return v * 2.0f;

	const float angle = 2.0f * maAtan2(sinHalfAngle, shortest.w);
	return v * (angle / sinHalfAngle);
}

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

bool CEqRigidBody::SkipsCollisionWith(const CEqRigidBody* body) const
{
	for (const IEqPhysicsConstraint* constraint : m_constraints)
	{
		if (!constraint->m_enabled || !(constraint->m_flags & CONSTRAINT_FLAG_SKIP_INTERCOLLISION))
			continue;

		CEqRigidBody* bodyA = nullptr;
		CEqRigidBody* bodyB = nullptr;
		constraint->GetBodies(bodyA, bodyB);
		if (bodyA == body || bodyB == body)
			return true;
	}
	return arrayFindIndex(m_ignoredBodies, body) != -1;
}

void CEqRigidBody::AddIgnoredBody(const CEqRigidBody* body)
{
	m_ignoredBodies.append(body);
}

void CEqRigidBody::ComputeInertia(float scale)
{
	using namespace EqBulletUtils;

	ASSERT_MSG(m_shape != NULL, "CEqRigidBody(CEqCollisionObject) - did you forgot to call Initialize()?");

	// triangle meshes have no inertia (Bullet asserts on it), their bodies move but are not rotated by impulses
	btVector3 inertia(0.0f, 0.0f, 0.0f);
	if (!m_shape->isConcave())
		m_shape->calculateLocalInertia(m_mass*scale, inertia);

	ConvertBulletToDKVectors(m_inertia, inertia);
	UpdateInvMass();
}

void CEqRigidBody::UpdateInvMass()
{
	if (IsKinematic())
	{
		m_invMass = 0.0f;
		m_invInertia = vec3_zero;
	}
	else
	{
		m_invMass = m_mass > 0.0f ? 1.0f / m_mass : 0.0f;
		m_invInertia = maVec3(m_inertia.x != 0.0f ? 1.0f / m_inertia.x : 0.0f,
								m_inertia.y != 0.0f ? 1.0f / m_inertia.y : 0.0f,
								m_inertia.z != 0.0f ? 1.0f / m_inertia.z : 0.0f);
	}

	UpdateInertiaTensor();
}

void CEqRigidBody::SetKinematic(bool enable)
{
	if (IsKinematic() == enable)
		return;

	if (enable)
		m_flags |= BODY_KINEMATIC;
	else
		m_flags &= ~BODY_KINEMATIC;

	ClearForces();
	UpdateInvMass();
}

void CEqRigidBody::SetMass(float mass, float inertiaScale /*= 1.0f*/)
{
	m_mass = mass;
	ComputeInertia(inertiaScale);
}

void CEqRigidBody::SetInertia(const maVec3& inertia)
{
	ASSERT(maIsValid(inertia));
	m_inertia = inertia;
	UpdateInvMass();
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

bool CEqRigidBody::HasWakeVelocity() const
{
	return maLengthSqr(m_linearVelocity) >= BODY_MIN_VELOCITY_WAKE ||
		maLengthSqr(m_angularVelocity) >= BODY_MIN_VELOCITY_WAKE_ANG;
}

bool CEqRigidBody::HasKinematicVelocity() const
{
	return IsKinematic() && !IsFrozen() &&
		(maLengthSqr(m_linearVelocity) > BODY_MIN_VELOCITY_KINEMATIC || maLengthSqr(m_angularVelocity) > BODY_MIN_VELOCITY_KINEMATIC);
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

	const float r_time = 1.0f / time;

	// re-calculate velocity
	m_linearVelocity = (m_position - m_prevPosition) * r_time;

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
	if (!(m_flags & BODY_NO_AUTO_FREEZE))
	{
		if (UpdateSleepTime(time))
			m_flags |= BODY_FROZEN;
	}

	IntegrateVelocity(time);
	IntegratePosition(time);
	ClearForces();
}

bool CEqRigidBody::UpdateSleepTime(float time)
{
	// slow motion of a kinematic body is wanted by its owner
	const float minVelocity = IsKinematic() ? BODY_MIN_VELOCITY_KINEMATIC : BODY_MIN_VELOCITY;
	const float minAngularVelocity = IsKinematic() ? BODY_MIN_VELOCITY_KINEMATIC : BODY_MIN_VELOCITY_ANG;

	if (maLengthSqr(m_linearVelocity) < minVelocity &&
		maLengthSqr(m_angularVelocity) < minAngularVelocity)
	{
		m_freezeTime -= time;
	}
	else
	{
		m_freezeTime = BODY_FREEZE_TIME;
	}

	return m_freezeTime < 0.0f;
}

void CEqRigidBody::IntegrateVelocity(float time)
{
	if (IsKinematic())
		return;

	maVec3 linearVelocity = m_linearVelocity;
	maVec3 angularVelocity = m_angularVelocity;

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

	if(!(m_flags & BODY_DISABLE_DAMPING))
	{
		// apply damping to angular velocity
		const float scale = 1.0f - (BODY_ANGULAR_VELOCITY_DAMPING * time * BODY_DAMPING_TIMESCALE);

		if(scale > 0)
			angularVelocity *= scale;
		else
			angularVelocity = vec3_zero;
	}

	ASSERT(maIsValid(angularVelocity));

	m_linearVelocity = linearVelocity;
	m_angularVelocity = angularVelocity;
}

void CEqRigidBody::IntegratePosition(float time)
{
	maQuat orientation = m_orientation;

	// convert angular velocity to spinning
	// and accumulate
	const maQuat angVelSpinning = AngularVelocityToSpin(orientation, m_angularVelocity * m_angularFactor);
	ASSERT(angVelSpinning.isValid());

	// exact normalization, contact anchors are transformed with the orientation every substep
	orientation += (angVelSpinning * time);
	orientation.normalize();
	m_orientation = orientation;

	// move by computed linear velocity
	m_position += m_linearVelocity * m_linearFactor * time;

	m_flags |= COLLOBJ_BOUNDBOX_DIRTY;

	UpdateInertiaTensor();
}

// The solver substeps move the body from the step start pose. With the velocities unchanged by the
// constraints the pose at the step end is the one of IntegratePosition over the whole step: the motion
// of the game objects (wheel forces, replays) does not depend on the substep count
void CEqRigidBody::IntegrateStepPosition(float time)
{
	m_stepTranslation += m_linearVelocity * m_linearFactor * time;
	m_stepRotation += m_angularVelocity * m_angularFactor * time;

	maQuat orientation = m_prevOrientation + AngularVelocityToSpin(m_prevOrientation, m_stepRotation);
	orientation.normalize();
	m_orientation = orientation;

	m_position = m_prevPosition + m_stepTranslation;

	m_flags |= COLLOBJ_BOUNDBOX_DIRTY;

	UpdateInertiaTensor();
}

void CEqRigidBody::ClearForces()
{
	m_totalTorque = vec3_zero;
	m_totalForce = vec3_zero;
}

void CEqRigidBody::UpdateInertiaTensor()
{
	const maVec3 inertia = m_invInertia;

	//rotateVector(m_centerOfMass, m_orientation);

	maMat3 orientMat(m_orientation);
	m_centerOfMassTrans = maRotateVector(m_centerOfMass, m_orientation);// orientMat*Vector3D(m_centerOfMass);

	// the locked world axes take no angular impulse (solver, torque, game impulses), as the integration
	// does not turn the body around them: friction under a locked body spun it instead of stopping it
	const maMat3 angularFactor = maScale3(m_angularFactor.x, m_angularFactor.y, m_angularFactor.z);
	m_invInertiaTensor = angularFactor * orientMat*maScale3(inertia.x, inertia.y, inertia.z)*maTranspose(orientMat) * angularFactor;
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
	UpdateInertiaTensor();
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

