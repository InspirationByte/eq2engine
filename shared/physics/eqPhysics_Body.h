//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Rigid body
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "eqCollision_Object.h"

class IEqPhysicsConstraint;

#define BODY_DISABLE_RESPONSE	COLLOBJ_DISABLE_RESPONSE
#define BODY_COLLISIONLIST		COLLOBJ_COLLISIONLIST

enum EBodyFlags
{
	// body is temporary frozen and can woke up
	BODY_FROZEN					= (1 << 8),

	// body is constantly frozen and can't woke up unless this flag active
	BODY_FORCE_FREEZE			= (1 << 9),

	// when object is frozen, it will preserve the forces
	BODY_FREEZE_PRESERVE_FORCES	= (1 << 10),

	// disables angular damping of body
	BODY_DISABLE_DAMPING		= (1 << 11),

	// disables body freezing
	BODY_NO_AUTO_FREEZE			= (1 << 12),

	// don't take response from all bodies (good for trains)
	BODY_INFINITEMASS			= (1 << 13),

	// cars have some specials like "Car vs Car" is a "Box vs Box" collision detection and faster game object detection
	BODY_ISCAR					= (1 << 14),

	// appears in moveable list
	BODY_MOVEABLE				= (1 << 15),

	// see CEqRigidBody::SetKinematic
	BODY_KINEMATIC				= (1 << 16),
};

///
/// Converts angular velocity to spinning
///
inline maQuat AngularVelocityToSpin( const maQuat& orientation, const maVec3& angularVelocity )
{
	maQuat vel( 0, angularVelocity.x*0.5f, angularVelocity.y*0.5f, angularVelocity.z*0.5f );
    return vel * orientation;
}

///
/// Converts rotation to rotation vector, uses the same convention as angular velocity
///
maVec3 QuaternionToRotationVector(const maQuat& q);

//-----------------------------------------------------------------------------------------------------------------------------

///
/// Eq Rigid body
///
class CEqRigidBody : public CEqCollisionObject
{
	friend class CEqPhysicsWorld;
	friend struct eqPhysSolverBody;
public:

	static void			CopyValues(CEqRigidBody* dest, const CEqRigidBody* src);

	//---------------------------------------------------------------

	CEqRigidBody();
	~CEqRigidBody();

	bool				IsDynamic() const {return true;}

	void				SetMass(float mass, float inertiaScale = 1.0f);
	float				GetMass() const;
	float				GetInvMass() const;

	const maVec3&		GetInertia() const { return m_inertia; }										///< local principal moments of inertia
	void				SetInertia(const maVec3& inertia);										///< replaces the moments computed by SetMass from the shape

	void				SetKinematic(bool enable);												///< the body moves by the velocities set by its owner: no impulses, forces, gravity and damping. It pushes other bodies, carries the ones jointed to it and doesn't collide with static objects
	bool				IsKinematic() const { return m_flags & BODY_KINEMATIC; }

	void				ApplyImpulse(const maFixVec3& rel_pos, const maVec3& impulse);			///< apply impulse at relative position
	void				ApplyForce(const maFixVec3& rel_pos, const maVec3& force);				///< apply force at relative position

	void				ApplyAngularImpulse( const maVec3& impulse );
	void				ApplyAngularImpulseAt(const maFixVec3& rel_pos, const maVec3& impulse);

	void				ApplyAngularForce(const maVec3& force);
	void				ApplyAngularForceAt(const maFixVec3& rel_pos, const maVec3& force);

	void				ApplyLinearImpulse(const maVec3& impulse);
	void				ApplyLinearForce(const maVec3& force);

	void				ApplyWorldImpulse(const maFixVec3& position, const maVec3& impulse);		///< apply impulse at world position
	void				ApplyWorldForce(const maFixVec3& position, const maVec3& force);			///< apply impulse at world position

	void				SetPosition(const maFixVec3& position) override;							///< sets new position
	void				SetOrientation(const maQuat& orient) override;							///< sets new orientation and updates inertia tensor
	void				SetTransform(const maTransform& trs) override;

	const maFixVec3&	GetPrevPosition() const;													///< returns last frame body position
	const maQuat&	GetPrevOrientation() const;													///< returns last frame body Quaternion orientation

	void				SetCenterOfMass(const maFixVec3& center);									///< sets new center of mass
	const maFixVec3&	GetCenterOfMass() const;													///< returns body center of mass

	maVec3			GetVelocityAtLocalPoint(const maFixVec3& point) const;						///< returns velocity at specified local point
	maVec3			GetVelocityAtWorldPoint(const maFixVec3& point) const;						///< returns velocity at specified world point

	const maVec3&		GetLinearVelocity() const;													///< returns linear velocity
	const maVec3&		GetAngularVelocity() const;													///< returns angular velocity

	void				SetLinearVelocity(const maVec3& velocity);								///< sets new linear velocity (momentum / invMass)
	void				SetAngularVelocity(const maVec3& velocity);								///< sets new angular velocity

	void				SetLinearFactor(const maVec3& fac);										///< sets new linear factor
	void				SetAngularFactor(const maVec3& fac);										///< sets new angular factor

	float				GetGravity() const;
	void				SetGravity(float value);													///< sets new gravity force

	const maMat3&	GetWorldInvInertiaTensor() const;											///< returns world transformed inverse inertia tensor

	bool				TryWake( bool velocityCheck = true );										///< tries to wake the body up
	bool				HasWakeVelocity() const;													///< returns true if body moves fast enough to wake others
	bool				HasKinematicVelocity() const;												///< returns true if it is a kinematic body in motion, it keeps the bodies it carries awake
	void				Wake();																		///< unfreezes the body even if it was forced to freeze
	void				Freeze( bool allowForcePreservation = false );										///< force freezes body and external powers will not wake it up
	bool				IsFrozen() const;															///< indicates that body has been frozen (forced or timed out)

	void				SetMinFrameTime( float time, bool ignoreMotion = true );					///< sets minimal frame time for collision detections
	float				GetMinFrametime() const;
	float				GetLastFrameTime() const;													///< returns last frame time (used if min frame time set)
	float				GetAccumDeltaTime() const;
	bool				IsCanIntegrate( bool checkIgnore = false) const;

	void				Integrate( float time );													///< integrates velocities on body and stores position
	void				Update( float time );														///< updates body position

	void				IntegrateVelocity( float time );											///< applies gravity, forces and damping to velocities
	void				IntegratePosition( float time );											///< moves the body with its velocities
	void				IntegrateStepPosition( float time );										///< moves the body from the step start pose by the motion of the step so far
	void				ClearForces();																///< clears accumulated force and torque
	
	// constraints
	void				AddConstraint( IEqPhysicsConstraint* constraint );
	void				RemoveConstraint( IEqPhysicsConstraint* constraint );
	void				RemoveAllConstraints();

	void				SetConstraintsUnsatisfied();
	bool				SkipsCollisionWith(const CEqRigidBody* body) const;						///< linked to the body by an enabled constraint with CONSTRAINT_FLAG_SKIP_INTERCOLLISION or ignores it
	void				AddIgnoredBody(const CEqRigidBody* body);									///< makes the bodies not collide, call it for both; they must be deleted together

	float				ComputeImpulseDenominator(const maFixVec3& pos, const maVec3& normal) const;

protected:
	void				ClearContacts() override;
	void				ComputeInertia(float scale);
	void				UpdateInvMass();			///< updates inverse mass and inertia, zero for kinematic body
	void				UpdateInertiaTensor();		///< updates inertia tensor
	void				AccumulateForces(float time);	///< accumulates forces
	bool				UpdateSleepTime(float time);	///< returns true when body was slow enough for the freeze time

	Array<eqContactPair>			m_contactPairs{ PP_SL }; // contact pair list in single frame
	Array<IEqPhysicsConstraint*>	m_constraints{ PP_SL };
	Array<const CEqRigidBody*>		m_ignoredBodies{ PP_SL };

	maMat3			m_invInertiaTensor{ identity3 };

	maQuat			m_prevOrientation{ qidentity };
	maFixVec3			m_prevPosition{ 0.0f };

	maVec3			m_stepTranslation{ vec3_zero };	// motion since the step start pose (m_prevPosition, m_prevOrientation)
	maVec3			m_stepRotation{ vec3_zero };		// rotation vector

	maFixVec3			m_centerOfMassTrans{ 0.0f };

	maVec3			m_linearVelocity{ vec3_zero };	// linear velocity - IS READ ONLY! To set: linearMomentum * mass
	maVec3			m_angularVelocity{ vec3_zero };

	maVec3			m_linearFactor{ 1.0f };
	maVec3			m_angularFactor{ 1.0f };

	maVec3			m_totalTorque{ vec3_zero };
	maVec3			m_totalForce{ vec3_zero };

	// constant params
	maVec3			m_inertia{ 1.0f };
	maVec3			m_invInertia{ 1.0f };

	maFixVec3			m_centerOfMass{ 0.0f };

	float				m_gravity{ 0.0f };
	float				m_mass{ 1.0f };
	float				m_invMass{ 1.0f };

	float				m_freezeTime{ 0.0f };

	float				m_minFrameTime{ 0.0f };
	float				m_frameTimeAccumulator{ 0.0f };
	float				m_lastFrameTime{ 0.0f };
	bool				m_minFrameTimeIgnoreMotion{ false };

	int					m_solverIdx{ -1 };		///< index in the world solver during the step, -1 when not simulated
	int					m_islandIdx{ -1 };		///< union-find parent during the step
	int					m_detectPass{ -1 };		///< collision detection pass of the step, -1 when not detected
};
