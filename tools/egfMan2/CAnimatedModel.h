//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Animated model for EGFMan - supports physics
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "animating/Animating.h"

struct AnimSequence;
struct AnimPoseController;
class CEqRagdoll;
class CEqRigidBody;
class IGPURenderPassRecorder;

enum ViewerRenderFlags
{
	RFLAG_PHYSICS		= (1 << 0),
	RFLAG_BONES			= (1 << 1),
	RFLAG_ATTACHMENTS	= (1 << 2),
};

// basic animating class
// for ragdoll use baseragdollanimating
class CAnimatedModel : public CAnimatingEGF
{
public:
	CAnimatedModel();

	// renders model
	virtual void				Render(int nViewRenderFlags, float fDist, int startLod, bool overrideLod, float dt, IGPURenderPassRecorder* rendPassRecorder);
	virtual void				RenderPhysModel(IGPURenderPassRecorder* rendPassRecorder);

	// the transform of the model: the physics body while physics runs; ragdoll bones are in world space
	maMat4					GetWorldMatrix() const;
	int							GetDrawnLod() const { return m_drawnLod; }

	ArrayCRef<AnimPoseController>	GetPoseControllers() const { return m_poseControllers; }
	ArrayCRef<AnimDataProvider>		GetAnimData() const { return m_animData; }
	ArrayCRef<AnimIkChain>			GetIkChains() const { return m_ikChains; }

	// the transforms (attachments) are edited on a copy of the EGF ones, as a preview;
	// a model space transform is the local one times the bone matrix of the current pose
	const studioTransform_t&	GetTransform(int transformIdx) const { return m_transforms[transformIdx]; }
	maMat4					GetTransformParentMatrix(int transformIdx) const;
	void						SetModelSpaceTransform(int transformIdx, const maMat4& transform);
	bool						IsTransformEdited(int transformIdx) const;
	void						ResetTransform(int transformIdx);

	// @physicsTime is the time of the physics steps made after the update
	virtual void				Update(float dt, float physicsTime);

	// sets model for this entity
	void						SetModel(CEqStudioGeom* pModel);

	void						TogglePhysicsState();
	bool						IsPhysicsEnabled() const { return m_physicsEnable; }

	// starts physics from the current frame of the animation
	void						ResetPhysics();

	// simulates the parts at the bone and below (-1: all of them), the others follow the animation
	void						SetRagdollSimulation(int boneIdx, float weight);
	int							GetRagdollBone() const { return m_ragdollBone; }
	float						GetRagdollWeight() const { return m_ragdollWeight; }
	bool						IsRagdoll() const { return m_ragdoll != nullptr; }

	// false when the ragdoll is limp and the animation stands still under it
	bool						IsAnimationUpdated() const;

	int							GetCurrentAnimationFrame(int slot = 0) const;
	int							GetCurrentAnimationDurationInFrames(int slot = 0) const;

protected:

	void						VisualizeBones(bool all);
	void						VisualizeAttachments(bool all);

	void						UpdateAnimPose(float dt);
	float						GetRagdollLowestPoint() const;
	void						DestroyPhysics();

	virtual void				HandleAnimatingEvent(AnimationEvent nEvent, const char* options);

	void						AttachIKChain(int chain, int attach_type);

public:

	CEqStudioGeomPtr			m_model;
	CEqRigidBody*				m_physObj;
	CEqRagdoll*				m_ragdoll;
	bool						m_physicsEnable;

	Array<AnimSequence*>		m_sequencesList{ PP_SL };

	int							m_bodyGroupFlags;
	int							m_skinIdx{ 0 };
	int							m_selectedPhysObject{ -1 };	// drawn brighter than the others
	int							m_selectedBone{ -1 };		// highlighted, drawn also without RFLAG_BONES
	int							m_selectedAttachment{ -1 };	// highlighted, drawn also without RFLAG_ATTACHMENTS

	maVec3						m_ragdollVelocity{ vec3_zero };	// of the character when the ragdoll starts
	float						m_ragdollFadeTime{ 0.2f };
	float						m_ragdollMuscles{ 0.0f };	// strength of the muscles, 0..1
	float						m_ragdollExtraFriction{ 0.0f };

protected:
	int							m_ragdollBone{ -1 };
	float						m_ragdollWeight{ 1.0f };

	Array<maMat4>				m_animPose{ PP_SL };	// bones of the last update without the ragdoll

	Array<studioTransform_t>	m_editedTransforms{ PP_SL };
	int							m_drawnLod{ 0 };
};