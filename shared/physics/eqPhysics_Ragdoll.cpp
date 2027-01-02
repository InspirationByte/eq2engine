//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Physics ragdoll: a body per bone of the physics model, joints from point and
//              angular limit constraints
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "egf/model.h"
#include "eqPhysics_Ragdoll.h"
#include "eqPhysics_World.h"
#include "eqPhysics_Body.h"
#include "eqPhysics_PointConstraint.h"
#include "eqPhysics_AngularLimitConstraint.h"
#include "physics/PhysicsCollisionGroup.h"

static constexpr const float RAGDOLL_DEFAULT_LINEAR_LIMIT = 0.0025f;
static constexpr const float RAGDOLL_JOINT_TIMESCALE = 1.0f / 20.0f;
static constexpr const float RAGDOLL_MUSCLE_HERTZ = 12.0f;				// joint stiffness of the full muscle strength
static constexpr const float RAGDOLL_DEFAULT_FRICTION = 0.8f;
static constexpr const float RAGDOLL_DEFAULT_RESTITUTION = 0.0f;
static constexpr const float RAGDOLL_RETURN_DISTANCE = 0.05f;		// parts returned to the animation are placed if they are farther
static constexpr const float RAGDOLL_TELEPORT_DISTANCE = 4.0f;		// so are the parts when the character is moved

static maMat4 physMakeBoneMatrix(const maQuat& orientation, const maVec3& position)
{
	maMat4 matrix = identity4;
	matrix.rows[0] = maVec4(maRotateVector(vec3_right, orientation), 0.0f);
	matrix.rows[1] = maVec4(maRotateVector(vec3_up, orientation), 0.0f);
	matrix.rows[2] = maVec4(maRotateVector(vec3_forward, orientation), 0.0f);
	matrix.rows[3] = maVec4(position, 1.0f);
	return matrix;
}

// body transform in the same convention as bone matrices, between the start (interpRatio 0) and the
// end (1) of the last step; a sleeping body is taken as is
static maMat4 physGetRagdollBodyMatrix(const CEqRigidBody* body, float interpRatio)
{
	maQuat orientation = body->GetOrientation();
	maVec3 position = body->GetPosition();
	if (interpRatio < 1.0f && !body->IsFrozen())
	{
		orientation = maSlerp(body->GetPrevOrientation(), orientation, interpRatio);
		orientation.normalize();
		position = maLerp(maVec3(body->GetPrevPosition()), position, interpRatio);
	}

	return physMakeBoneMatrix(orientation, position);
}

CEqRagdoll::CEqRagdoll(CEqPhysicsWorld& physWorld, const StudioPhysData& physModel, ArrayCRef<StudioJoint> joints, CEqRigidBody* mainBody)
	: m_physWorld(physWorld)
	, m_studioBones(joints)
	, m_mainBody(mainBody)
{
	if (physModel.usageType != PHYSMODEL_USAGE_RAGDOLL)
	{
		ASSERT_FAIL("Invalid physics model usage (excepted PHYSMODEL_USAGE_RAGDOLL)");
		return;
	}

	const int numBones = m_studioBones.numElem();

	// physics model has one joint per object
	const int numParts = physModel.objects.numElem();
	ASSERT(physModel.joints.numElem() == numParts);

	// build joint remap table
	for (int partIdx = 0; partIdx < numParts; partIdx++)
	{
		for (int boneIdx = 0; boneIdx < numBones; boneIdx++)
		{
			if (!CString::CompareCaseIns(m_studioBones[boneIdx].bone->name, physModel.joints[partIdx].name))
			{
				m_partToBoneIds.insert(partIdx, boneIdx);
				m_boneToPartIds.insert(boneIdx, partIdx);
				break;
			}
		}
	}

	// build far parental table
	for (int boneIdx = 0; boneIdx < numBones; boneIdx++)
	{
		const int parentIdx = CalcFarParent(boneIdx);
		if (parentIdx != -1)
			m_farParents.insert(boneIdx, parentIdx);
	}

	// create bodies of ragdoll in bind pose
	m_parts.setNum(numParts);
	for (int i = 0; i < numParts; i++)
	{
		const StudioPhyObjData& physObj = physModel.objects[i];
		const int boneIdx = GetBoneIdx(i);
		if (boneIdx == -1)
			continue;

		Part& part = m_parts[i];
		part.body = i == 0 ? m_mainBody : nullptr;
		if (!part.body)
		{
			CEqRigidBody* body = PPNew CEqRigidBody();
			body->Initialize(physObj);

			const eqPhysSurfParam* physSurfParam = m_physWorld.FindSurfaceParam(physObj.desc.surfaceprops);
			body->SetFriction(physSurfParam ? physSurfParam->friction : RAGDOLL_DEFAULT_FRICTION);
			body->SetRestitution(physSurfParam ? physSurfParam->restitution : RAGDOLL_DEFAULT_RESTITUTION);
			body->SetMass(physObj.desc.mass);
			body->SetContents(COLLISION_GROUP_DEBRIS);
			body->SetCollideMask(COLLISION_GROUP_WORLD | COLLISION_GROUP_DEBRIS);	// the parts without a common joint collide
			body->SetUserData(reinterpret_cast<void*>(static_cast<intptr_t>(physObj.desc.bodyPartId)));
			body->SetPosition(physObj.desc.offset);
			part.body = body;
		}

		part.boneFrame = m_studioBones[boneIdx].absTrans;
		part.boneFrame.rows[3] -= maVec4(physObj.desc.offset, 0.0f);
	}

	// the mask of the model has both objects of a pair
	for (auto [i, part] : arrayEnumerate(m_parts))
	{
		for (auto [j, otherPart] : arrayEnumerate(m_parts))
		{
			if (part.body && otherPart.body && physModel.objects[i].desc.IsObjectIgnored(j))
				part.body->AddIgnoredBody(otherPart.body);
		}
	}

	// create joints, part bodies have identity orientation in bind pose
	for (int i = 0; i < numParts; i++)
	{
		const physjoint_t& joint = physModel.joints[i];

		const int boneIdx = GetBoneIdx(i);
		if (boneIdx == -1 || joint.objA == joint.objB)
			continue;

		CEqRigidBody* bodyA = m_parts[joint.objA].body;
		CEqRigidBody* bodyB = m_parts[joint.objB].body;
		if (!bodyA || !bodyB)
			continue;

		const maMat4& boneAbsTrs = m_studioBones[boneIdx].absTrans;
		const maQuat jointFrame(boneAbsTrs.getRotationComponent());

		const maVec3 linkPosA = boneAbsTrs.rows[3].xyz() - physModel.objects[joint.objA].desc.offset;
		const maVec3 linkPosB = boneAbsTrs.rows[3].xyz() - physModel.objects[joint.objB].desc.offset;

		// the parts of a joint don't collide, they overlap at the joint
		Part& part = m_parts[i];
		part.pointConstraint = PPNew CEqPointConstraint();
		part.pointConstraint->Init(bodyA, linkPosA, bodyB, linkPosB, RAGDOLL_DEFAULT_LINEAR_LIMIT, RAGDOLL_JOINT_TIMESCALE, CONSTRAINT_FLAG_SKIP_INTERCOLLISION);

		part.minLimit = joint.minLimit;
		part.maxLimit = joint.maxLimit;
		part.jointParts[0] = joint.objA;
		part.jointParts[1] = joint.objB;

		part.angularConstraint = PPNew CEqAngularLimitConstraint();
		part.angularConstraint->Init(bodyA, jointFrame, bodyB, jointFrame, joint.minLimit, joint.maxLimit, RAGDOLL_JOINT_TIMESCALE, CONSTRAINT_FLAG_SKIP_INTERCOLLISION);

		part.friction = joint.friction;
	}
	SetExtraJointFriction(0.0f);
}

CEqRagdoll::~CEqRagdoll()
{
	RemoveFromWorld();

	// constraints are removed from bodies first
	for (Part& part : m_parts)
	{
		delete part.pointConstraint;
		delete part.angularConstraint;
	}

	for (Part& part : m_parts)
	{
		if (part.body != m_mainBody)
			delete part.body;
	}
}

void CEqRagdoll::AddToWorld()
{
	if (m_inWorld)
		return;

	m_inWorld = true;
	for (Part& part : m_parts)
	{
		if (part.body && part.body != m_mainBody)
			m_physWorld.AddBody(part.body);
	}

	for (Part& part : m_parts)
	{
		if (part.pointConstraint)
		{
			part.pointConstraint->SetEnabled(true);
			m_physWorld.AddConstraint(part.pointConstraint);
		}

		if (part.angularConstraint)
		{
			part.angularConstraint->SetEnabled(true);
			m_physWorld.AddConstraint(part.angularConstraint);
		}
	}
}

void CEqRagdoll::RemoveFromWorld()
{
	if (!m_inWorld)
		return;

	m_inWorld = false;
	for (Part& part : m_parts)
	{
		if (part.pointConstraint)
		{
			part.pointConstraint->SetEnabled(false);
			m_physWorld.RemoveConstraint(part.pointConstraint);
		}

		if (part.angularConstraint)
		{
			part.angularConstraint->SetEnabled(false);
			m_physWorld.RemoveConstraint(part.angularConstraint);
		}
	}

	for (Part& part : m_parts)
	{
		if (part.body && part.body != m_mainBody)
			m_physWorld.RemoveBody(part.body);
	}
}

// finds far parent bone in ragdoll
int CEqRagdoll::CalcFarParent(int bone)
{
	const int parentBone = m_studioBones[bone].parent;
	if (parentBone == -1)
		return -1;

	if (GetPartIdx(parentBone) == -1)
	{
		// continue hierarchy
		return CalcFarParent(parentBone);
	}

	// this is a needed parent with a ragdoll part.
	return parentBone;
}

maBox CEqRagdoll::GetBoundingBox() const
{
	maBox bbox;
	for (const Part& part : m_parts)
	{
		if (!part.body)
			continue;

		const maBox& partBox = part.body->GetWorldAABB();
		bbox.AddVertex(partBox.minPoint);
		bbox.AddVertex(partBox.maxPoint);
	}
	return bbox;
}

maVec3 CEqRagdoll::GetPosition() const
{
	return GetBoundingBox().GetCenter();
}

void CEqRagdoll::GetVisualBonesTransforms(maMat4* bones, float interpRatio) const
{
	maMat4 offsetTranslate = identity4;
	offsetTranslate.setTranslation(-GetPosition());

	for (int boneIdx = 0; boneIdx < m_studioBones.numElem(); boneIdx++)
	{
		const int partIdx = GetPartIdx(boneIdx);
		if (partIdx != -1 && m_parts[partIdx].body)
		{
			bones[boneIdx] = GetPartBoneTransform(partIdx, interpRatio) * offsetTranslate;
		}
		else
		{
			const auto it = m_farParents.find(boneIdx);
			if (!it.atEnd())
				bones[boneIdx] = (m_studioBones[boneIdx].absTrans * m_studioBones[*it].invAbsTrans) * bones[*it];
		}
	}
}

// sets bone tranformations (useful for animated death, etc)
// you can setup from here a global transform
void CEqRagdoll::SetBoneTransform(const maMat4* bones, const maMat4& translation)
{
	for (auto [i, part] : arrayEnumerate(m_parts))
	{
		if (part.body)
			part.body->SetTransform(GetPartAnimTransform(i, bones, translation));
	}
}

maMat4 CEqRagdoll::GetPartBoneTransform(int partIdx, float interpRatio) const
{
	const Part& part = m_parts[partIdx];
	return part.boneFrame * physGetRagdollBodyMatrix(part.body, interpRatio);
}

maTransform CEqRagdoll::GetPartAnimTransform(int partIdx, const maMat4* bones, const maMat4& translation) const
{
	const maMat4 bodyMatrix = !m_parts[partIdx].boneFrame * bones[GetBoneIdx(partIdx)] * translation;

	maQuat orientation(bodyMatrix.getRotationComponent());
	orientation.normalize();
	return maTransform(bodyMatrix.rows[3].xyz(), orientation);
}

// velocities of the body that moves between the transforms
static void physSetRagdollBodyMotion(CEqRigidBody* body, const maTransform& from, const maTransform& to, float invTime)
{
	body->SetLinearVelocity(maVec3(to.t - from.t) * invTime);
	body->SetAngularVelocity(QuaternionToRotationVector(to.r * !from.r) * invTime);
}

void CEqRagdoll::SetPose(const maMat4* bones, const maMat4& translation)
{
	SetBoneTransform(bones, translation);
	ResetVelocities();
	UpdateJointPoints(bones);

	for (Part& part : m_parts)
		FitJointLimits(part);
	Wake();
}

void CEqRagdoll::SetMotion(const maMat4* fromBones, const maMat4* toBones, float time, const maMat4& translation, const maVec3& velocity)
{
	const float invTime = 1.0f / time;
	for (auto [i, part] : arrayEnumerate(m_parts))
	{
		if (!part.body)
			continue;

		physSetRagdollBodyMotion(part.body, GetPartAnimTransform(i, fromBones, translation), GetPartAnimTransform(i, toBones, translation), invTime);
		part.body->SetLinearVelocity(part.body->GetLinearVelocity() + velocity);
	}
	Wake();
}

void CEqRagdoll::UpdateJointPoints(const maMat4* bones)
{
	for (auto [i, part] : arrayEnumerate(m_parts))
	{
		if (!part.pointConstraint)
			continue;

		maVec3 points[2];
		for (int j = 0; j < 2; ++j)
		{
			const int partIdx = part.jointParts[j];
			const maMat4 bodyTransform = !m_parts[partIdx].boneFrame * bones[GetBoneIdx(partIdx)];
			points[j] = (bones[GetBoneIdx(i)] * !bodyTransform).rows[3].xyz();
		}
		part.pointConstraint->SetPoints(points[0], points[1]);
	}
}

void CEqRagdoll::FitJointLimits(Part& part)
{
	if (!part.angularConstraint)
		return;

	part.angularConstraint->SetLimits(part.minLimit, part.maxLimit);
	part.angularConstraint->ExtendLimits(part.angularConstraint->GetAngles());
}

void CEqRagdoll::SetExtraJointFriction(float friction)
{
	for (Part& part : m_parts)
	{
		if (part.angularConstraint)
			part.angularConstraint->SetFriction((part.friction + friction) * part.body->GetMass() * part.body->GetGravity());
	}
}

void CEqRagdoll::SetMuscleStrength(float strength)
{
	if (m_muscleStrength == strength)
		return;

	m_muscleStrength = strength;
	if (strength <= 0.0f)
	{
		for (Part& part : m_parts)
		{
			if (part.angularConstraint)
				part.angularConstraint->SetMotor(vec3_zero, 0.0f);
		}
	}
	Wake();
}

void CEqRagdoll::UpdateMuscles(const maMat4* bones)
{
	if (m_muscleStrength <= 0.0f)
		return;

	for (Part& part : m_parts)
	{
		if (!part.angularConstraint)
			continue;

		const Part& partA = m_parts[part.jointParts[0]];
		const Part& partB = m_parts[part.jointParts[1]];
		if (partA.body->IsKinematic() && partB.body->IsKinematic())
			continue;

		const maVec3 angles = part.angularConstraint->GetJointAngles(
			GetPartAnimTransform(part.jointParts[0], bones, identity4).r,
			GetPartAnimTransform(part.jointParts[1], bones, identity4).r);

		// the animation may go out of the limits, they would fight with the muscle
		part.angularConstraint->ExtendLimits(angles);
		part.angularConstraint->SetMotor(angles, m_muscleStrength * RAGDOLL_MUSCLE_HERTZ);

		if (maDistanceSqr(angles, part.muscleAngles) > F_EPS)
		{
			part.muscleAngles = angles;
			partA.body->TryWake(false);
			partB.body->TryWake(false);
		}
	}
}

bool CEqRagdoll::IsBoneBelow(int boneIdx, int parentBoneIdx) const
{
	while (boneIdx != -1 && boneIdx != parentBoneIdx)
		boneIdx = m_studioBones[boneIdx].parent;
	return boneIdx == parentBoneIdx;
}

void CEqRagdoll::SetSimulationWeight(int boneIdx, float weight, float fadeTime)
{
	for (auto [i, part] : arrayEnumerate(m_parts))
	{
		if (!part.body || !IsBoneBelow(GetBoneIdx(i), boneIdx))
			continue;

		part.targetWeight = maClamp(weight, 0.0f, 1.0f);
		if (fadeTime > 0.0f)
			part.fadeSpeed = maAbs(part.targetWeight - part.weight) / fadeTime;
		else
			part.weight = part.targetWeight;
	}
	UpdateSimulatedParts();
}

float CEqRagdoll::GetSimulationWeight(int boneIdx) const
{
	const int partIdx = GetPartIdx(boneIdx);
	return partIdx != -1 ? m_parts[partIdx].weight : 0.0f;
}

bool CEqRagdoll::IsSimulated() const
{
	return arrayFindIndexF(m_parts, [](const Part& part) { return part.body && !part.body->IsKinematic(); }) != -1;
}

bool CEqRagdoll::IsAnimationNeeded() const
{
	return m_muscleStrength > 0.0f || arrayFindIndexF(m_parts, [](const Part& part) {
		return part.body && (part.weight < 1.0f || part.targetWeight < 1.0f);
	}) != -1;
}

void CEqRagdoll::UpdateSimulatedParts()
{
	// parents go before their children
	for (int boneIdx = 0; boneIdx < m_studioBones.numElem(); boneIdx++)
	{
		const int partIdx = GetPartIdx(boneIdx);
		if (partIdx == -1 || !m_parts[partIdx].body)
			continue;

		Part& part = m_parts[partIdx];
		bool simulated = part.weight > 0.0f || part.targetWeight > 0.0f;

		const auto parentIt = m_farParents.find(boneIdx);
		if (!simulated && !parentIt.atEnd())
		{
			const CEqRigidBody* parentBody = m_parts[GetPartIdx(*parentIt)].body;
			simulated = parentBody && !parentBody->IsKinematic();
		}

		if (simulated != part.body->IsKinematic())
			continue;

		// the body keeps the velocities it had when it followed the animation
		part.body->SetKinematic(!simulated);
		part.body->Wake();
		part.returned = !simulated;
		if (simulated)
			FitJointLimits(part);
	}
}

void CEqRagdoll::UpdateAnimation(const maMat4* bones, const maMat4& translation, float time)
{
	if (time <= 0.0f)
		return;

	for (Part& part : m_parts)
	{
		const float step = part.fadeSpeed * time;
		if (part.weight != part.targetWeight)
			part.weight = maApproachValue(part.weight, part.targetWeight, part.weight < part.targetWeight ? step : -step);
	}
	UpdateSimulatedParts();
	UpdateJointPoints(bones);
	UpdateMuscles(bones);

	const float invTime = 1.0f / time;
	for (auto [i, part] : arrayEnumerate(m_parts))
	{
		if (!part.body || !part.body->IsKinematic())
			continue;

		const maTransform target = GetPartAnimTransform(i, bones, translation);
		const float maxDistance = part.returned ? RAGDOLL_RETURN_DISTANCE : RAGDOLL_TELEPORT_DISTANCE;
		part.returned = false;

		if (maDistanceSqr(maVec3(part.body->GetPosition()), maVec3(target.t)) > maxDistance * maxDistance)
			part.body->SetTransform(target);

		physSetRagdollBodyMotion(part.body, part.body->GetTransform(), target, invTime);
		part.body->TryWake(false);
	}
}

void CEqRagdoll::BlendBoneTransforms(maMat4* bones, const maMat4& translation, float interpRatio) const
{
	const int numBones = m_studioBones.numElem();

	// to the parent space
	for (int boneIdx = numBones - 1; boneIdx >= 0; boneIdx--)
	{
		const int parentIdx = m_studioBones[boneIdx].parent;
		if (parentIdx != -1)
			bones[boneIdx] = bones[boneIdx] * !bones[parentIdx];
	}

	const maMat4 worldToModel = !translation;
	for (int boneIdx = 0; boneIdx < numBones; boneIdx++)
	{
		const int parentIdx = m_studioBones[boneIdx].parent;
		if (parentIdx != -1)
			bones[boneIdx] = bones[boneIdx] * bones[parentIdx];

		const int partIdx = GetPartIdx(boneIdx);
		if (partIdx == -1 || !m_parts[partIdx].body || m_parts[partIdx].weight <= 0.0f)
			continue;

		const float weight = m_parts[partIdx].weight;
		maMat4 simulated = GetPartBoneTransform(partIdx, interpRatio);
		maVec3 position = bones[boneIdx].rows[3].xyz();

		const auto parentIt = m_farParents.find(boneIdx);
		if (!parentIt.atEnd() && m_parts[GetPartIdx(*parentIt)].body)
		{
			simulated = simulated * !GetPartBoneTransform(GetPartIdx(*parentIt), interpRatio) * bones[*parentIt];
		}
		else
		{
			simulated = simulated * worldToModel;
			position = maLerp(position, simulated.rows[3].xyz(), weight);
		}

		if (weight < 1.0f)
		{
			maQuat animRotation(bones[boneIdx].getRotationComponent());
			maQuat simRotation(simulated.getRotationComponent());
			animRotation.normalize();
			simRotation.normalize();
			simulated = physMakeBoneMatrix(maSlerp(animRotation, simRotation, weight), position);
		}
		else
			simulated.rows[3] = maVec4(position, 1.0f);

		bones[boneIdx] = simulated;
	}
}

void CEqRagdoll::Translate(const maVec3& move)
{
	ForEachBodyPart([&](CEqRigidBody* body) {
		body->SetPosition(body->GetPosition() + move);
	});
}

void CEqRagdoll::Wake()
{
	ForEachBodyPart([](CEqRigidBody* body) {
		body->Wake();
	});
}

void CEqRagdoll::Freeze()
{
	ForEachBodyPart([](CEqRigidBody* body) {
		body->Freeze();
	});
}

void CEqRagdoll::ResetVelocities()
{
	ForEachBodyPart([](CEqRigidBody* body) {
		body->SetLinearVelocity(vec3_zero);
		body->SetAngularVelocity(vec3_zero);
	});
}

const maMat4& CEqRagdoll::GetPartBoneFrame(int partIdx) const
{
	return m_parts[partIdx].boneFrame;
}

int CEqRagdoll::GetBoneIdx(int partIdx) const
{
	const auto it = m_partToBoneIds.find(partIdx);
	return it.atEnd() ? -1 : *it;
}

int CEqRagdoll::GetPartIdx(int boneIdx) const
{
	const auto it = m_boneToPartIds.find(boneIdx);
	return it.atEnd() ? -1 : *it;
}

CEqRigidBody* CEqRagdoll::GetPartBody(int partIdx) const
{
	return m_parts[partIdx].body;
}