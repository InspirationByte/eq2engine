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
	// Bodies are created in the bind pose of the joints, the physics model must be a ragdoll.
	// @mainBody is the body of the first part when it is a separate object that has the other parts hung on it: made
	// from the same physics object, set up, added to the world and deleted by its owner, after the ragdoll
	CEqRagdoll(CEqPhysicsWorld& physWorld, const StudioPhysData& physModel, ArrayCRef<StudioJoint> joints, CEqRigidBody* mainBody = nullptr);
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

	// Places the bodies in the animation pose without velocities. Joints are fitted to the pose, so the ragdoll
	// doesn't jump when the pose is out of the joint limits. Bones are in model space, like in SetBoneTransform.
	void				SetPose(const maMat4* bones, const maMat4& translation);

	// Gives the bodies the velocities of the animation, from two of its poses made @time seconds apart
	// (CAnimatingEGF::GetBoneMotion), and @velocity of the character
	void				SetMotion(const maMat4* fromBones, const maMat4* toBones, float time, const maMat4& translation, const maVec3& velocity);

	// Weight of physics in the pose of the parts at the bone and below it (-1: all parts), reached in @fadeTime seconds.
	// Parts with zero weight are kinematic and follow the animation, unless they hang on a simulated part.
	// All parts have full weight by default.
	void				SetSimulationWeight(int boneIdx, float weight, float fadeTime = 0.0f);
	float				GetSimulationWeight(int boneIdx) const;

	// returns true if any part is simulated, false when all of them follow the animation
	bool				IsSimulated() const;

	// Muscles turn the joints of the simulated parts to the animation pose: 0 is a limp body, 1 repeats the animation
	// closely. They don't hold the body in the world, it falls and hangs as before.
	void				SetMuscleStrength(float strength);
	float				GetMuscleStrength() const { return m_muscleStrength; }

	// Added to the joint friction of the physics model, the torque by the weight of the part (the arm of it, m). It
	// works in the joints without muscles. Without the friction free limbs swing for longer, a big one makes the
	// body stiff.
	void				SetExtraJointFriction(float friction);

	// returns false for a limp body with full weight of all parts: the owner should stop its animation, it would only
	// move the bones without a part (shoulder, fingers) and the joints at them
	bool				IsAnimationNeeded() const;

	// Fades the weights and moves kinematic parts to the animation pose, they reach it in @time seconds.
	// Called before the physics simulation, @time is the simulated time.
	void				UpdateAnimation(const maMat4* bones, const maMat4& translation, float time);

	// Mixes the simulated parts into the animation pose by their weights. The rotations relative to the parent part are
	// mixed, so the bones stay connected; the bones without a part keep the animation.
	// @bones are in model space, @translation places the model into the world
	void				BlendBoneTransforms(maMat4* bones, const maMat4& translation, float interpRatio = 1.0f) const;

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

		maVec3					minLimit{ vec3_zero };		// angles of the physics model
		maVec3					maxLimit{ vec3_zero };
		float						friction{ 0.0f };			// of the physics model
		maVec3					muscleAngles{ vec3_zero };	// joint angles of the animation pose
		int							jointParts[2]{ -1, -1 };	// parts linked by the constraints

		float						weight{ 1.0f };
		float						targetWeight{ 1.0f };
		float						fadeSpeed{ 0.0f };			// weight change per second
		bool						returned{ false };			// became kinematic, may be far from the animation
	};

	// finds far parent bone in ragdoll
	int					CalcFarParent(int bone);

	bool				IsBoneBelow(int boneIdx, int parentBoneIdx) const;
	maMat4			GetPartBoneTransform(int partIdx, float interpRatio) const;
	maTransform		GetPartAnimTransform(int partIdx, const maMat4* bones, const maMat4& translation) const;

	// makes the parts kinematic or simulated according to the weights
	void				UpdateSimulatedParts();

	// joints are placed at the bones of the animation pose, they move with the bones between the parts (shoulder, ribs)
	void				UpdateJointPoints(const maMat4* bones);

	// extends the limits of the joint to have the current pose in them
	void				FitJointLimits(Part& part);

	void				UpdateMuscles(const maMat4* bones);

	CEqPhysicsWorld&		m_physWorld;
	ArrayCRef<StudioJoint>	m_studioBones{ nullptr };
	Array<Part>				m_parts{ PP_SL };

	Map<int16, int16>		m_partToBoneIds{ PP_SL };
	Map<int16, int16>		m_boneToPartIds{ PP_SL };
	Map<int16, int16>		m_farParents{ PP_SL };

	CEqRigidBody*			m_mainBody{ nullptr };		// not owned
	float					m_muscleStrength{ 0.0f };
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
