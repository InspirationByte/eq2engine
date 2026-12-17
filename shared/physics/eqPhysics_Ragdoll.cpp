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
static constexpr const float RAGDOLL_DEFAULT_FRICTION = 0.8f;
static constexpr const float RAGDOLL_DEFAULT_RESTITUTION = 0.0f;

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

	maMat4 bodyMatrix = identity4;
	bodyMatrix.rows[0] = maVec4(maRotateVector(vec3_right, orientation), 0.0f);
	bodyMatrix.rows[1] = maVec4(maRotateVector(vec3_up, orientation), 0.0f);
	bodyMatrix.rows[2] = maVec4(maRotateVector(vec3_forward, orientation), 0.0f);
	bodyMatrix.rows[3] = maVec4(position, 1.0f);
	return bodyMatrix;
}

CEqRagdoll::CEqRagdoll(CEqPhysicsWorld& physWorld, const StudioPhysData& physModel, ArrayCRef<StudioJoint> joints)
	: m_physWorld(physWorld)
	, m_studioBones(joints)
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

		CEqRigidBody* body = PPNew CEqRigidBody();
		body->Initialize(physObj);

		const eqPhysSurfParam* physSurfParam = m_physWorld.FindSurfaceParam(physObj.desc.surfaceprops);
		body->SetFriction(physSurfParam ? physSurfParam->friction : RAGDOLL_DEFAULT_FRICTION);
		body->SetRestitution(physSurfParam ? physSurfParam->restitution : RAGDOLL_DEFAULT_RESTITUTION);
		body->SetMass(physObj.desc.mass);
		body->SetContents(COLLISION_GROUP_DEBRIS);
		body->SetCollideMask(COLLISION_GROUP_WORLD);
		body->SetUserData(reinterpret_cast<void*>(static_cast<intptr_t>(physObj.desc.bodyPartId)));
		body->SetPosition(physObj.desc.offset);

		Part& part = m_parts[i];
		part.body = body;
		part.boneFrame = m_studioBones[boneIdx].absTrans;
		part.boneFrame.rows[3] -= maVec4(physObj.desc.offset, 0.0f);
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

		part.angularConstraint = PPNew CEqAngularLimitConstraint();
		part.angularConstraint->Init(bodyA, jointFrame, bodyB, jointFrame, joint.minLimit, joint.maxLimit, RAGDOLL_JOINT_TIMESCALE, CONSTRAINT_FLAG_SKIP_INTERCOLLISION);
	}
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
		delete part.body;
}

void CEqRagdoll::AddToWorld()
{
	if (m_inWorld)
		return;

	m_inWorld = true;
	for (Part& part : m_parts)
	{
		if (part.body)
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
		if (part.body)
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
			const Part& part = m_parts[partIdx];
			bones[boneIdx] = part.boneFrame * physGetRagdollBodyMatrix(part.body, interpRatio) * offsetTranslate;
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
	for (int i = 0; i < m_parts.numElem(); i++)
	{
		const Part& part = m_parts[i];
		if (!part.body)
			continue;

		const int boneIdx = GetBoneIdx(i);
		const maMat4 bodyMatrix = !part.boneFrame * bones[boneIdx] * translation;

		maQuat orientation(bodyMatrix.getRotationComponent());
		orientation.normalize();

		part.body->SetTransform(maTransform(bodyMatrix.rows[3].xyz(), orientation));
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