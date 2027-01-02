//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium physics object generator
//
//				TODO: refactoring of code here
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "utils/KeyValues.h"
#include "utils/AdjacentTriangles.h"
#include "EGFPhysicsGenerator.h"
#include "EGFScriptErrors.h"
#include "dsm_loader.h"

using namespace AdjacentTriangles;
using namespace SharedModel;

// physics
#include <btBulletDynamicsCommon.h>
#include <BulletCollision/CollisionDispatch/btInternalEdgeUtility.h>
#include <BulletCollision/CollisionShapes/btShapeHull.h>

struct RagdollJoint
{
	maMat4 localTrans;
	maMat4 absTrans;
};

//---------------------------------------------------------------------------------------------------
// physics section description

// x_axis limit <first> <second> limitOffset <offset>
static void physParseJointAxis(const KVSection& axisKey, PhysJointAxisDesc& axis)
{
	for (int i = 0; i < axisKey.ValueCount(); ++i)
	{
		if (!CString::CompareCaseIns(KV_GetValueString(&axisKey, i), "limit"))
			axis.limit = maVec2(KV_GetValueFloat(&axisKey, i + 1), KV_GetValueFloat(&axisKey, i + 2));
		else if (!CString::CompareCaseIns(KV_GetValueString(&axisKey, i), "limitOffset"))
			axis.limitOffset = KV_GetValueFloat(&axisKey, i + 1);
	}
}

static const char* s_physAxisKeys[] = { "x_axis", "y_axis", "z_axis" };

// bone sections are named by the bones
static bool physParseBones(const KVSection& key, PhysBonesDesc& out)
{
	out.set = true;
	out.bones.clear();
	for (const KVSection& boneSec : key.Keys())
	{
		PhysBoneDesc& bone = out.bones.append();
		bone.name = boneSec.GetName();
		if (boneSec.Get("mass").GetValues(bone.mass.value) > 0)
			bone.mass.set = true;
		if (boneSec.Get("jointFriction").GetValues(bone.jointFriction.value) > 0)
			bone.jointFriction.set = true;
		boneSec.Get("bodyPart").GetValues(bone.bodyPart);
		for (const KVSection& ignoreKey : boneSec.Keys("ignoreCollision"))
		{
			for (EqStringRef name : ignoreKey.Values<EqStringRef>())
				bone.ignoreCollision.append(name);
		}

		for (int i = 0; i < elementsOf(s_physAxisKeys); ++i)
		{
			for (const KVSection& axisKey : boneSec.Keys(s_physAxisKeys[i]))
				physParseJointAxis(axisKey, bone.axes[i]);
		}
	}
	return true;
}

// no bones section when it is not set: the section makes a ragdoll
static bool physWriteBones(KVSection& key, const PhysBonesDesc& in)
{
	if (!in.set)
		return false;

	for (const PhysBoneDesc& bone : in.bones)
	{
		KVSection& boneSec = key.CreateSection(bone.name);
		if (bone.mass.set)
			boneSec.SetKey("mass", bone.mass.value);
		if (bone.jointFriction.set)
			boneSec.SetKey("jointFriction", bone.jointFriction.value);
		boneSec.SetKey("bodyPart", bone.bodyPart);
		if (bone.ignoreCollision.numElem())
		{
			KVSection& ignoreKey = boneSec.CreateSection("ignoreCollision");
			for (const EqString& name : bone.ignoreCollision)
				ignoreKey.AddValue(name);
		}

		for (int i = 0; i < elementsOf(s_physAxisKeys); ++i)
		{
			const PhysJointAxisDesc& axis = bone.axes[i];
			KVSection& axisKey = boneSec.CreateSection(s_physAxisKeys[i]);
			axisKey.AddValue("limit");
			axisKey.AddValue(axis.limit.x);
			axisKey.AddValue(axis.limit.y);
			axisKey.AddValue("limitOffset");
			axisKey.AddValue(axis.limitOffset);
		}
	}
	return true;
}

BEGIN_KEYVALUES_DESC(PhysObjectDesc)
	KV_DESC_VALUE(name, 0)
	KV_DESC_FIELD(model)
	KV_DESC_FIELD(comments)
	KV_DESC_FIELD(surfaceProps)
	KV_DESC_CUSTOM(bones, physParseBones, physWriteBones)
	KV_DESC_OPTIONAL(massCenter)
	KV_DESC_OPTIONAL(groupDivision)
	KV_DESC_OPTIONAL(compound)
	KV_DESC_FIELD(mass)
	KV_DESC_FIELD(margin)
	KV_DESC_FIELD(jointFriction)
	KV_DESC_FIELD(isDynamic)
	KV_DESC_FIELD_NAMED(dontSimplify, "dont_simplify")
	KV_DESC_FIELD_NAMED(isStatic, "static")
	KV_DESC_FIELD(concave)
END_KEYVALUES_DESC

//---------------------------------------------------------------------------------------------------

CEGFPhysicsGenerator::CEGFPhysicsGenerator()
	: m_srcModel(nullptr)
	, m_physicsParams(nullptr)
	, m_forceGroupSubdivision(false)
{
	m_props.usageType = PHYSMODEL_USAGE_RIGID_COMP;
}

CEGFPhysicsGenerator::~CEGFPhysicsGenerator()
{
	Cleanup();
}

void CEGFPhysicsGenerator::Cleanup()
{
	m_srcModel = nullptr;
	m_physicsParams = nullptr;

	m_vertices.clear();
	m_indices.clear();
	m_shapes.clear();
	m_objects.clear();
	m_joints.clear();

	m_bbox.Reset();
}

void CEGFPhysicsGenerator::SetupRagdollJoints(Array<RagdollJoint>& boneArray)
{
	// setup each bone's transformation
	for(int i = 0; i < m_srcModel->bones.numElem(); i++)
	{
		RagdollJoint& joint = boneArray[i];
		const DSBone& bone = m_srcModel->bones[i];

		// setup transformation
		joint.localTrans = identity4;

		joint.localTrans.setRotation(bone.angles);
		joint.localTrans.setTranslation(bone.position);

		if(bone.parentIdx != -1)
			joint.absTrans = joint.localTrans * boneArray[bone.parentIdx].absTrans;
		else
			joint.absTrans = joint.localTrans;
	}
}

// adds shape to datas
int CEGFPhysicsGenerator::AddShape(ArrayCRef<DSVertex> vertices, ArrayCRef<int> indices, float margin, EPhysShapeType shapeType, bool assumedAsConvex)
{
	physgeominfo_t geomInfo;
	geomInfo.type = shapeType;

	geomInfo.startIndices = m_indices.numElem();

	// make hull
	if( geomInfo.type == PHYSSHAPE_TYPE_CONVEX)
	{
		if(assumedAsConvex)
		{
			const int startIndex = m_vertices.numElem();

			for(int i = 0; i < indices.numElem(); i+=3)
			{
				m_vertices.append(vertices[indices[i]].position);
				m_vertices.append(vertices[indices[i + 1]].position);
				m_vertices.append(vertices[indices[i + 2]].position);

				m_indices.append(i + startIndex);
				m_indices.append(i + 1 + startIndex);
				m_indices.append(i + 2 + startIndex);
			}

			geomInfo.numIndices = indices.numElem();

			Msg("Adding convex shape, %d verts %d indices\n", vertices.numElem(), geomInfo.numIndices);
		}
		else
		{
			// first generate triangle mesh
			btTriangleMesh trimesh(true, false);

			for(int i = 0; i < indices.numElem(); i+=3)
			{
				maVec3 pos1 = vertices[indices[i]].position;
				maVec3 pos2 = vertices[indices[i+1]].position;
				maVec3 pos3 = vertices[indices[i+2]].position;

				trimesh.addTriangle(	btVector3(pos1.x,pos1.y,pos1.z),
										btVector3(pos2.x,pos2.y,pos2.z),
										btVector3(pos3.x,pos3.y,pos3.z),
										true);
			}

			// second is to generate convex mesh
			btConvexTriangleMeshShape tmpConvexShape(&trimesh);

			// make shape hull
			btShapeHull shapeHull(&tmpConvexShape);
			tmpConvexShape.setMargin(margin);

			// cook hull
			shapeHull.buildHull( 0.0 /*this even not work*/, 0 );

			// finally, add indices and vertices:
			const int startIndex = m_vertices.numElem();
			for(int i = 0; i < shapeHull.numVertices(); i++)
			{
				const btVector3& vertex = shapeHull.getVertexPointer()[i];
				m_vertices.append(maVec3(vertex[0], vertex[1], vertex[2]));
			}

			for(int i = 0; i < shapeHull.numIndices(); i++)
				m_indices.append(shapeHull.getIndexPointer()[i] + startIndex);

			geomInfo.numIndices = shapeHull.numIndices();

			Msg("Adding generated convex shape, %d verts %d indices\n", shapeHull.numVertices(), shapeHull.numIndices());
		}
	}
	else
	{
		// just make trimesh

		Array<maVec3> shapeVerts(PP_SL);

		int start_vertex = m_vertices.numElem();

		for(int i = 0; i < indices.numElem(); i++)
		{
			maVec3 pos = vertices[indices[i]].position;

			const int found_idx = arrayFindIndex(shapeVerts, pos);
			if(found_idx == -1 && indices[i] != found_idx)
			{
				int nVerts = shapeVerts.append(pos);
				m_indices.append(nVerts + start_vertex);
			}
			else
				m_indices.append(found_idx + start_vertex);
		}

		geomInfo.numIndices = m_indices.numElem() - geomInfo.startIndices;

		Msg("Adding trimesh shape, %d verts\n", indices.numElem());

		for(int i = 0; i < shapeVerts.numElem(); i++)
		{
			m_vertices.append(shapeVerts[i]);
		}
	}

	return m_shapes.append(geomInfo);
}

//
// Joint valid parenting
//

int CEGFPhysicsGenerator::FindJointIdx(const char* name)
{
	return arrayFindIndexF(m_joints, [=](const physjoint_t& joint) {
		return CString::CompareCaseIns(joint.name, name) == 0;
	});
}

int CEGFPhysicsGenerator::MakeBoneValidParent(int boneId)
{
	int parent = m_srcModel->bones[boneId].parentIdx;
	int jointIdx = -1;

	if(parent != -1)
	{
		jointIdx = FindJointIdx(m_srcModel->bones[parent].name);
		if(jointIdx == -1)
			jointIdx = MakeBoneValidParent(parent);
		else
			return jointIdx;
	}

	return jointIdx;
}

// this procedure useful for ragdolls
// it collects information about neighbour surfaces and joins triangles into subparts
void CEGFPhysicsGenerator::SubdivideModelParts( Array<DSVertex>& vertices, Array<int>& indices, Array<IdxIsland>& indexGroups)
{
	for(int i = 0 ; i < m_srcModel->meshes.numElem(); i++)
	{
		DSMesh* group = m_srcModel->meshes[i];
		for(int j = 0; j < group->verts.numElem(); j++)
		{
			indices.append(vertices.numElem());
			vertices.append(group->verts[j]);
			m_bbox.AddVertex(group->verts[j].position);
		}
	}

	// connect same vertices, sorted they go one after another and the first one is used
	Array<int> sorted(PP_SL);
	sorted.append(indices);
	arraySort(sorted, [&](int a, int b) {
		const maVec3& posA = vertices[a].position;
		const maVec3& posB = vertices[b].position;
		for (int i = 0; i < 3; ++i)
		{
			if (posA[i] != posB[i])
				return posA[i] < posB[i] ? -1 : 1;
		}
		return a - b;
	});
	for (int i = 1; i < sorted.numElem(); ++i)
	{
		if (vertices[sorted[i]].position == vertices[sorted[i - 1]].position)
			indices[sorted[i]] = indices[sorted[i - 1]];
	}

	Msg("Building neighbour triangle table... (%d indices)\n", indices.numElem());

	CAdjacentTriangleGraph triangleGraph;
	const Array<Triangle>& triangles = triangleGraph.GetTriangles();

	// build neighbours
	triangleGraph.Build(indices.ptr(),indices.numElem());
	triangleGraph.GetIslands(indexGroups);

	MsgInfo("Detected %d groups out of %d triangles\n", indexGroups.numElem(), triangles.numElem());
}

void CEGFPhysicsGenerator::CreateRagdollObjects(ArrayRef<DSVertex> vertices, ArrayCRef<int> indices, ArrayCRef<IdxIsland> indexGroups )
{
	// setup pose bones
	Array<RagdollJoint> ragJoints(PP_SL);
	ragJoints.setNum(m_srcModel->bones.numElem());
	SetupRagdollJoints(ragJoints);

	const float defaultMass = m_physicsParams->mass;

	if(m_physicsParams->isDynamic)
	{
		m_props.usageType = PHYSMODEL_USAGE_DYNAMIC;
		Msg("  Model is dynamic\n");
	}
	else
	{
		m_props.usageType = PHYSMODEL_USAGE_RAGDOLL;
		Msg("  Model is ragdoll\n");
	}

	Msg("Assigning bones to groups...\n");

	Array<int> boneGroupIndices(PP_SL);
	for(int i = 0; i < indexGroups.numElem(); i++)
	{
		const IdxIsland& list = indexGroups[i];
		const int firstTriIdx = list.front()[0];

		int boneIdx = -1;
		if(vertices[firstTriIdx].weights.numElem() > 0)
			boneIdx = vertices[firstTriIdx].weights[0].bone;
		boneGroupIndices.append(boneIdx);

		if(boneIdx != -1)
			Msg("Mesh %d uses bone %s\n", i+1, m_srcModel->bones[boneIdx].name.ToCString());
		else
			Msg("Mesh %d doesn't use bones, it will be static\n", i+1);

		for(int j = 1; j < list.numElem(); j++)
		{
			const ITriangle tri = list[j];
			for (int k = 0; k < 3; ++k)
			{
				if (vertices[tri[k]].weights.front().bone != boneIdx)
				{
					EGFScriptErrorMsg(nullptr, nullptr, nullptr, "Invalid bone id: a mesh part must use a single bone index, separate the model parts of the bones");
					break;
				}
			}						
		}
	}

	Array<int> boneGeomIndices(PP_SL);
	const EqStringRef defaultSurfaceProps = m_physicsParams->surfaceProps;

	for(int i = 0; i < m_srcModel->bones.numElem(); i++)
	{
		const DSBone& bone = m_srcModel->bones[i];
		boneGeomIndices.clear();

		maBox localBox;

		// add indices of attached groups and also build bounding box
		for(int j = 0; j < indexGroups.numElem(); j++)
		{
			if (boneGroupIndices[j] != i)
				continue;

			const IdxIsland& list = indexGroups[j];
			for(const ITriangle& tri : list)
			{
				for (int k = 0; k < 3; ++k)
				{
					boneGeomIndices.append(tri[k]);
					localBox.AddVertex(vertices[tri[k]].position);
				}			
			}
		}

		m_bbox.Merge(localBox);

		// we should have at least more than 3 triangles for convex shapes
		if( boneGeomIndices.numElem() <= 9 )
			continue;

		// compute object center
		const maVec3 objCenter = localBox.GetCenter();
				
		// transform objects to origin
		Array<int> processed_index(PP_SL);
		for(int idx : boneGeomIndices)
		{
			if(arrayFindIndex(processed_index, idx) == -1)
			{
				vertices[idx].position -= objCenter;
				processed_index.append(idx);
			}
		}
				
		// generate physics shape
		const int shapeID = AddShape(vertices, boneGeomIndices);

		// build object data
		physobject_t object;
		memset(object.shapeIndex, -1, sizeof(object.shapeIndex));
		object.bodyPartId = 0;
		object.numShapes = 1;
		object.shapeIndex[0] = shapeID;
		object.offset = objCenter;
		object.massCenter = vec3_zero;
		object.mass = defaultMass;

		EqStringRef surfaceProps = defaultSurfaceProps;

		const PhysBoneDesc* thisBoneDesc = nullptr;
		for (const PhysBoneDesc& boneDesc : m_physicsParams->bones.bones)
		{
			if (!boneDesc.name.CompareCaseIns(bone.name))
			{
				thisBoneDesc = &boneDesc;
				break;
			}
		}

		if( thisBoneDesc )
		{
			if (thisBoneDesc->mass.set)
				object.mass = thisBoneDesc->mass.value;
			object.bodyPartId = thisBoneDesc->bodyPart;
		}

		strcpy(object.surfaceprops, surfaceProps);

		// build joint information
		physjoint_t joint;

		memset(joint.name, 0, sizeof(joint.name));
		strcpy(joint.name, bone.name);

		PhyNamedObject obj;
		memset(obj.name, 0, sizeof(obj.name));
		strcpy(obj.name, bone.name);
		obj.object = object;

		// add object after building
		m_objects.append(obj);

		// setup default limits
		joint.minLimit = vec3_zero;
		joint.maxLimit = vec3_zero;
		joint.friction = m_physicsParams->jointFriction;

		// set bone position
		maVec3 bone_position = ragJoints[i].absTrans.rows[3].xyz();
		joint.position = bone_position;
		joint.objA = m_objects.numElem() - 1;

		if(bone.parentIdx == -1)
		{
			// join to itself
			joint.objB = joint.objA;
		}
		else
		{
			const int physParentId = MakeBoneValidParent(i);
			if(physParentId == -1)
				joint.objB = joint.objA;
			else
				joint.objB = physParentId;
		}

		if(thisBoneDesc)
		{
			if (thisBoneDesc->jointFriction.set)
				joint.friction = thisBoneDesc->jointFriction.value;

			for (int axisIdx = 0; axisIdx < 3; ++axisIdx)
			{
				const PhysJointAxisDesc& axis = thisBoneDesc->axes[axisIdx];
				joint.minLimit[axisIdx] = maDeg2Rad(axis.limit.x) + maDeg2Rad(axis.limitOffset);
				joint.maxLimit[axisIdx] = maDeg2Rad(axis.limit.y) + maDeg2Rad(axis.limitOffset);
			}
		}

		// add new joint
		m_joints.append(joint);
	}

	SetupIgnoredCollisions();
}

// an object and a joint of the ragdoll have the same index
void CEGFPhysicsGenerator::SetupIgnoredCollisions()
{
	for (const PhysBoneDesc& bone : m_physicsParams->bones.bones)
	{
		for (const EqString& ignoredName : bone.ignoreCollision)
		{
			const int objA = FindJointIdx(bone.name);
			const int objB = FindJointIdx(ignoredName);
			if (objA == -1 || objB == -1)
			{
				EGFScriptErrorMsg("physics", m_physicsParams->name, "ignoreCollision", "ignoreCollision of the bone '%s': no physics object of the bone '%s'",
					bone.name.ToCString(), objA == -1 ? bone.name.ToCString() : ignoredName.ToCString());
				continue;
			}
			if (maMax(objA, objB) >= MAX_PHYS_IGNORE_OBJECTS)
			{
				EGFScriptErrorMsg("physics", m_physicsParams->name, "ignoreCollision", "ignoreCollision of the bone '%s' works only for the first %d objects",
					bone.name.ToCString(), MAX_PHYS_IGNORE_OBJECTS);
				continue;
			}
			m_objects[objA].object.IgnoreObject(objB);
			m_objects[objB].object.IgnoreObject(objA);
		}
	}
}

EqString CEGFPhysicsGenerator::GetObjectName() const
{
	if (m_physicsParams->name.Length())
		return m_physicsParams->name;
	return EqString::Format("obj_%d", m_objects.numElem());
}

EPhysShapeType CEGFPhysicsGenerator::GetShapeType() const
{
	if (!m_physicsParams->concave)
		return PHYSSHAPE_TYPE_CONVEX;
	return m_physicsParams->isStatic ? PHYSSHAPE_TYPE_CONCAVE : PHYSSHAPE_TYPE_MOVABLECONCAVE;
}

const char* CEGFPhysicsGenerator::GetSurfaceProps() const
{
	return m_physicsParams->surfaceProps.Length() ? m_physicsParams->surfaceProps.ToCString() : "default";
}

void CEGFPhysicsGenerator::CreateCompoundObject(ArrayCRef<DSVertex> vertices, ArrayCRef<int> indices, ArrayCRef<IdxIsland> indexGroups)
{
	const EqString objName = GetObjectName();

	PhyNamedObject& obj = m_objects.append();
	strncpy(obj.name, objName, sizeof(obj.name));
	obj.name[sizeof(obj.name) - 1] = 0;

	physobject_t& object = obj.object;
	memset(object.shapeIndex, -1, sizeof(object.shapeIndex));
	object.bodyPartId = 0;
	object.numShapes = 0;
	object.offset = vec3_zero;
	object.massCenter = m_physicsParams->massCenter.set ? m_physicsParams->massCenter.value : m_bbox.GetCenter();
	object.mass = m_physicsParams->mass;

	strcpy(object.surfaceprops, GetSurfaceProps());

	for (const IdxIsland& tris : indexGroups)
	{
		if (object.numShapes >= MAX_PHYS_GEOM_PER_OBJECT)
		{
			EGFScriptWarningMsg(nullptr, nullptr, nullptr, "Exceeded physics shape count (%d)", object.numShapes);
			break;
		}

		object.shapeIndex[object.numShapes++] = AddShape(vertices, ArrayCRef(&tris[0].x, tris.numElem() * 3), m_physicsParams->margin, PHYSSHAPE_TYPE_CONVEX, m_physicsParams->dontSimplify);
	}
}


void CEGFPhysicsGenerator::CreateMultipleObjects(ArrayCRef<DSVertex> vertices, ArrayCRef<int> indices, ArrayCRef<IdxIsland> indexGroups)
{
	if (indexGroups.numElem() == 1)
		Msg("  Model is single\n");
	else
		Msg("  Model is compound\n");

	const bool isAssumedAsConvex = m_physicsParams->dontSimplify;
	const EPhysShapeType shapeType = GetShapeType();
	const EqStringRef surfaceProps = GetSurfaceProps();
	const float objectMass = m_physicsParams->mass;
	const float margin = m_physicsParams->margin;

	int islandIdx = 0;
	for (const IdxIsland& tris : indexGroups)
	{
		EqString objName;
		if (m_physicsParams->name.Length())
			objName = EqString::Format("%s_part%d", m_physicsParams->name.ToCString(), islandIdx);
		else
			objName = EqString::Format("obj_%d", m_objects.numElem());

		PhyNamedObject& obj = m_objects.append();
		strncpy(obj.name, objName, sizeof(obj.name));
		obj.name[sizeof(obj.name) - 1] = 0;

		physobject_t& object = obj.object;
		memset(object.shapeIndex, -1, sizeof(object.shapeIndex));
		object.shapeIndex[0] = AddShape(vertices, ArrayCRef(&tris[0].x, tris.numElem() * 3), margin, shapeType, isAssumedAsConvex);
		object.numShapes = 1;
		object.bodyPartId = islandIdx;
		object.offset = vec3_zero;
		object.massCenter = vec3_zero;
		object.mass = objectMass;

		strncpy(object.surfaceprops, surfaceProps, sizeof(object.surfaceprops));
		object.surfaceprops[sizeof(object.surfaceprops) - 1] = 0;

		++islandIdx;
	}
}

void CEGFPhysicsGenerator::CreateSingleObject(ArrayCRef<DSVertex> vertices, ArrayCRef<int> indices )
{
	const EqString objName = GetObjectName();
	const bool isAssumedAsConvex = m_physicsParams->dontSimplify;
	const float margin = m_physicsParams->margin;
	const EPhysShapeType shapeType = GetShapeType();
	const EqStringRef surfaceProps = GetSurfaceProps();

	PhyNamedObject& obj = m_objects.append();
	strncpy(obj.name, objName, sizeof(obj.name));
	obj.name[sizeof(obj.name) - 1] = 0;

	physobject_t& object = obj.object;
	memset(object.shapeIndex, -1, sizeof(object.shapeIndex));
	object.shapeIndex[0] = AddShape(vertices, indices, margin, shapeType, isAssumedAsConvex);
	object.numShapes = 1;
	object.offset = vec3_zero;
	object.mass = m_physicsParams->mass;
	object.massCenter = m_physicsParams->massCenter.set ? m_physicsParams->massCenter.value : m_bbox.GetCenter();
	object.bodyPartId = 0;

	strncpy(object.surfaceprops, surfaceProps, sizeof(object.surfaceprops));
	object.surfaceprops[sizeof(object.surfaceprops) - 1] = 0;
}

bool CEGFPhysicsGenerator::GenerateGeometry(DSModel* srcModel, const PhysObjectDesc& physInfo, bool forceGroupSubdivision)
{
	m_srcModel = srcModel;
	m_physicsParams = &physInfo;
	m_forceGroupSubdivision = forceGroupSubdivision;

	if(!m_srcModel)
		return false;

	MsgInfo("Generating physics geometry...\n");

	if(m_srcModel->bones.numElem() > 0)
		m_forceGroupSubdivision = true;
	if (physInfo.groupDivision.set)
		m_forceGroupSubdivision = physInfo.groupDivision.value;

	const bool bCompound = physInfo.compound.set && physInfo.compound.value;
	if(physInfo.compound.set)
		m_forceGroupSubdivision = bCompound;

	memset(m_props.commentStr, 0, sizeof(m_props.commentStr));
	strcpy(m_props.commentStr, physInfo.comments);

	Array<DSVertex> vertices(PP_SL);
	Array<int> indices(PP_SL);

	m_props.usageType = PHYSMODEL_USAGE_RIGID_COMP;

	// a ragdoll needs the bones of the model
	if (physInfo.bones.set && m_srcModel->bones.numElem() <= 1)
		EGFScriptWarningMsg("physics", physInfo.name, "bones", "Ragdoll needs a model with bones, compiling as regular physics model");

	// if we've got ragdoll
	if( m_forceGroupSubdivision || (m_srcModel->bones.numElem() > 1)  )
	{
		// generate index groups
		Array<IdxIsland> indexGroups(PP_SL);
		SubdivideModelParts(vertices, indices, indexGroups);

		Msg("Processed %d verts and %d indices\n", vertices.numElem(), indices.numElem());

		const bool hasBones = physInfo.bones.set;

		// generate ragdoll
		if(hasBones && m_srcModel->bones.numElem() > 1)
			CreateRagdollObjects(vertices, indices, indexGroups);
		else if(bCompound)
			CreateCompoundObject(vertices, indices, indexGroups);
		else
			CreateMultipleObjects(vertices, indices, indexGroups);
	}
	else
	{
		// move all vertices and indices from groups to shared buffer (no multiple shapes)
		for(const DSMesh* group : m_srcModel->meshes)
		{
			for(DSVertex& vert : group->verts)
			{
				indices.append(vertices.numElem());
				vertices.append(vert);

				m_bbox.AddVertex(vert.position);
			}
		}

		Msg("Processed %d verts and %d indices\n", vertices.numElem(), indices.numElem());
		CreateSingleObject( vertices, indices );
	}

	// the description is used only while generating
	m_physicsParams = nullptr;

	return true;
}

//
// file writeage
//

#define MAX_PHYSICSFILE_SIZE 16*1024*1024

static void physWriteLump(IFileStream* stream, int lumpType, const void* data, int dataSize)
{
	lumpfilelump_t lump;
	lump.type = lumpType;
	lump.size = dataSize;

	stream->Write(&lump, 1, sizeof(lump));
	stream->Write(data, 1, dataSize);
}

template<typename T>
static void physWriteLump(IFileStream* stream, int lumpType, ArrayCRef<T> data)
{
	physWriteLump(stream, lumpType, data.ptr(), sizeof(T) * data.numElem());
}

void EGFWritePhysModel(IFileStream* stream, const physmodelprops_t& props, ArrayCRef<physgeominfo_t> shapes, ArrayCRef<PhyNamedObject> objects,
	ArrayCRef<physjoint_t> joints, ArrayCRef<maVec3> vertices, ArrayCRef<int> indices)
{
	CMemoryStream lumpsStream(PP_SL);
	lumpsStream.Open(FS_OPEN_WRITE, nullptr, MAX_PHYSICSFILE_SIZE);

	physWriteLump(&lumpsStream, PHYSFILE_PROPERTIES, &props, sizeof(props));
	physWriteLump(&lumpsStream, PHYSFILE_SHAPEINFO, shapes);

	// write names lump before objects lump
	// PHYSLUMP_OBJECTNAMES
	{
		CMemoryStream objNamesLump(PP_SL);
		objNamesLump.Open(FS_OPEN_WRITE, nullptr, 2048);

		for (const PhyNamedObject& object : objects)
			objNamesLump.Write(object.name, 1, strlen(object.name) + 1);

		char nullChar = '\0';
		objNamesLump.Write(&nullChar, 1, 1);

		physWriteLump(&lumpsStream, PHYSFILE_OBJECTNAMES, objNamesLump.GetBasePointer(), objNamesLump.Tell());
	}

	// PHYSLUMP_OBJECTS
	{
		CMemoryStream objDataLump(PP_SL);
		objDataLump.Open(FS_OPEN_WRITE, nullptr, 2048);

		for (const PhyNamedObject& object : objects)
			objDataLump.Write(&object.object, 1, sizeof(object.object));

		physWriteLump(&lumpsStream, PHYSFILE_OBJECTS, objDataLump.GetBasePointer(), objDataLump.Tell());
	}

	physWriteLump(&lumpsStream, PHYSFILE_INDEXDATA, indices);
	physWriteLump(&lumpsStream, PHYSFILE_VERTEXDATA, vertices);
	physWriteLump(&lumpsStream, PHYSFILE_JOINTDATA, joints);

	Msg("Total lumps size: %" PRId64 "\n", lumpsStream.GetSize());

	Msg("Total:\n");
	Msg("  Vertex count: %d\n", vertices.numElem());
	Msg("  Index count: %d\n", indices.numElem());
	Msg("  Shape count: %d\n", shapes.numElem());
	Msg("  Object count: %d\n", objects.numElem());
	Msg("  Joints count: %d\n", joints.numElem());

	lumpfilehdr_t header;
	header.ident = PHYSFILE_ID;
	header.version = PHYSFILE_VERSION;
	header.numLumps = PHYSFILE_LUMPS;

	stream->Write(&header, 1, sizeof(header));
	lumpsStream.WriteToStream(stream);
}

void CEGFPhysicsGenerator::WriteToStream(IFileStream* stream)
{
	EGFWritePhysModel(stream, m_props, m_shapes, m_objects, m_joints, m_vertices, m_indices);
}