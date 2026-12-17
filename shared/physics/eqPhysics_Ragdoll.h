//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Physics ragdoll: a body per bone of the physics model, joints from point and
//              angular limit constraints
//////////////////////////////////////////////////////////////////////////////////

#pragma once

class CEqPhysicsWorld;
class CEqRigidBody;
class CEqPointConstraint;
class CEqAngularLimitConstraint;
struct StudioJoint;
struct StudioPhysData;

class CEqRagdoll
{
public:
	// bodies are created in the bind pose of the joints, the physics model must be a ragdoll
	CEqRagdoll(CEqPhysicsWorld& physWorld, const StudioPhysData& physModel, ArrayCRef<StudioJoint> joints);
	~CEqRagdoll();

	// adds bodies and joints to the world (starts simulation)
	void				AddToWorld();
	void				RemoveFromWorld();
	bool				IsInWorld() const { return m_inWorld; }

	// get bones transformation for rendering, relative to GetPosition() (NOTE: before this operation, reset input bone transform to identity);
	// interpRatio places the bodies between the start (0) and the end (1) of the last step
	void				GetVisualBonesTransforms(maMat4* bones, float interpRatio = 1.0f) const;

	maBox			GetBoundingBox() const;
	maVec3			GetPosition() const;

	// sets bone tranformations (useful for animated death, etc)
	// you can setup from here a global transform by multipling all matrices on model transform
	void				SetBoneTransform(const maMat4* bones, const maMat4& translation);

	void				Wake();
	void				Freeze();

	template<typename F>
	void				ForEachBodyPart(F func);

	void				Translate(const maVec3& move);
	void				ResetVelocities();

	// bone transformation in body part space
	const maMat4&	GetPartBoneFrame(int partIdx) const;
	int					GetBoneIdx(int partIdx) const;
	int					GetPartIdx(int boneIdx) const;

	CEqRigidBody*		GetPartBody(int partIdx) const;

protected:
	struct Part
	{
		CEqRigidBody*				body{ nullptr };
		CEqPointConstraint*			pointConstraint{ nullptr };
		CEqAngularLimitConstraint*	angularConstraint{ nullptr };
		maMat4					boneFrame{ identity4 };
	};

	// finds far parent bone in ragdoll
	int					CalcFarParent(int bone);

	CEqPhysicsWorld&		m_physWorld;
	ArrayCRef<StudioJoint>	m_studioBones{ nullptr };
	Array<Part>				m_parts{ PP_SL };

	Map<int16, int16>		m_partToBoneIds{ PP_SL };
	Map<int16, int16>		m_boneToPartIds{ PP_SL };
	Map<int16, int16>		m_farParents{ PP_SL };

	bool					m_inWorld{ false };
};

template<typename F>
void CEqRagdoll::ForEachBodyPart(F func)
{
	for (Part& part : m_parts)
	{
		if (part.body)
			func(part.body);
	}
}
