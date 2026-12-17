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
};

///
/// Converts angular velocity to spinning
///
inline maQuat AngularVelocityToSpin( const maQuat& orientation, const maVec3& angularVelocity )
{
	maQuat vel( 0, angularVelocity.x*0.5f, angularVelocity.y*0.5f, angularVelocity.z*0.5f );
    return vel * orientation;
}

//-----------------------------------------------------------------------------------------------------------------------------

///
/// Eq Rigid body
///
class CEqRigidBody : public CEqCollisionObject
{
	friend class CEqPhysicsWorld;
public:

	/// Computes friction velocity to apply
	static maVec3		ComputeFrictionVelocity( const maVec3& collNormal, const maVec3& collVelocity, float normalImpulse, float denominator, float staticFriction, float dynamicFriction);

	/// Simply applies impulse response to single body
	static float		ApplyImpulseResponseTo(eqContactPair& pair, float error_correction_factor);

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
	
	// constraints
	void				AddConstraint( IEqPhysicsConstraint* constraint );
	void				RemoveConstraint( IEqPhysicsConstraint* constraint );
	void				RemoveAllConstraints();

	void				SetConstraintsUnsatisfied();

	float				ComputeImpulseDenominator(const maFixVec3& pos, const maVec3& normal) const;

protected:
	void				ClearContacts() override;
	void				ComputeInertia(float scale);
	void				UpdateInertiaTensor();		///< updates inertia tensor
	void				AccumulateForces(float time);	///< accumulates forces

	FixedArray<eqContactPair, 32>	m_contactPairs; // contact pair list in single frame
	Array<IEqPhysicsConstraint*>	m_constraints{ PP_SL };

	maMat3			m_invInertiaTensor{ identity3 };

	maQuat			m_prevOrientation{ qidentity };
	maFixVec3			m_prevPosition{ 0.0f };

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
};
