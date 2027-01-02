//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium physics model processor
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "egf/model.h"
#include "utils/KeyValuesDesc.h"

struct KVSection;

// x_axis / y_axis / z_axis limit <first> <second> limitOffset <offset>, degrees
struct PhysJointAxisDesc
{
	maVec2	limit{ vec2_zero };		// joint min and max limits
	float		limitOffset{ 0.0f };	// added to both limits
};

// bones { <bone name> { mass ...; jointFriction ...; bodyPart ...; ignoreCollision <bone name> [<bone name> ...]; x_axis limit -30 30; } }
struct PhysBoneDesc
{
	EqString				name;
	KVOptional<float>		mass;		// object mass by default
	KVOptional<float>		jointFriction;	// of the object by default
	int						bodyPart{ 0 };
	PhysJointAxisDesc		axes[3];
	Array<EqString>			ignoreCollision{ PP_SL };	// bones that don't collide with this one, one of the two is enough
};

struct PhysBonesDesc
{
	Array<PhysBoneDesc>		bones{ PP_SL };
	bool					set{ false };	// the bones section makes a ragdoll of a model with bones
};

// physics [name] { model <model name>; ... } section of the egfCa script
struct PhysObjectDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString					name;
	EqString					model;
	EqString					comments;
	EqString					surfaceProps;		// "default" when empty, except for the ragdoll bones
	PhysBonesDesc				bones;
	KVOptional<maVec3>		massCenter;			// bounding box center by default
	KVOptional<bool>			groupDivision;		// object per mesh island, on for models with bones
	KVOptional<bool>			compound;			// one object of the mesh islands, replaces groupDivision
	float						mass{ PHYS_DEFAULT_MASS };
	float						margin{ 0.0f };
	float						jointFriction{ PHYS_DEFAULT_JOINT_FRICTION };	// of the ragdoll bones, see physjoint_t
	bool						isDynamic{ false };	// ragdoll model is dynamic
	bool						dontSimplify{ false };
	bool						isStatic{ false };
	bool						concave{ false };
};

struct RagdollJoint;

struct PhyNamedObject
{
	char			name[32]{ 0 };
	physobject_t	object;
};

// writes the physics model file (.pod)
void EGFWritePhysModel(IFileStream* stream, const physmodelprops_t& props, ArrayCRef<physgeominfo_t> shapes, ArrayCRef<PhyNamedObject> objects,
	ArrayCRef<physjoint_t> joints, ArrayCRef<maVec3> vertices, ArrayCRef<int> indices);

// same as AdjacentTriangles::ITriangle & AdjacentTriangles::Island
using IdxTriangle = maIntVec3;
using IdxIsland = Array<IdxTriangle>;

namespace SharedModel
{
	struct DSModel;
	struct DSVertex;
}

class CEGFPhysicsGenerator
{
public:
	CEGFPhysicsGenerator();
	~CEGFPhysicsGenerator();

	void		Cleanup();

	bool		GenerateGeometry(SharedModel::DSModel* srcModel, const PhysObjectDesc& physInfo, bool forceGroupSubdivision);
	void		WriteToStream(IFileStream* stream);
	bool		HasObjects() const {return m_objects.numElem() > 0;}

protected:
	void		SetupRagdollJoints(Array<RagdollJoint>& boneArray);

	EqString		GetObjectName() const;
	EPhysShapeType	GetShapeType() const;
	const char*		GetSurfaceProps() const;

	int			FindJointIdx(const char* name);
	int			MakeBoneValidParent(int boneId);

	int			AddShape(ArrayCRef<SharedModel::DSVertex> vertices, ArrayCRef<int> indices, float margin = 0.0f, EPhysShapeType shapeType = PHYSSHAPE_TYPE_CONVEX, bool assumedAsConvex = false);

	void		SubdivideModelParts( Array<SharedModel::DSVertex>& vertices, Array<int>& indices, Array<IdxIsland>& indexGroups);

	void		CreateRagdollObjects(ArrayRef<SharedModel::DSVertex> vertices, ArrayCRef<int> indices, ArrayCRef<IdxIsland> indexGroups );
	void		SetupIgnoredCollisions();
	void		CreateCompoundObject(ArrayCRef<SharedModel::DSVertex> vertices, ArrayCRef<int> indices, ArrayCRef<IdxIsland> indexGroups);
	void		CreateMultipleObjects(ArrayCRef<SharedModel::DSVertex> vertices, ArrayCRef<int> indices, ArrayCRef<IdxIsland> indexGroups);
	void		CreateSingleObject(ArrayCRef<SharedModel::DSVertex> vertices, ArrayCRef<int> indices );

	// data
	SharedModel::DSModel*	m_srcModel;
	const PhysObjectDesc*	m_physicsParams;

	Array<maVec3>				m_vertices{ PP_SL };		// generated verts
	Array<int>					m_indices{ PP_SL };			// generated indices
	Array<physgeominfo_t>		m_shapes{ PP_SL };			// shapes
	Array<PhyNamedObject>		m_objects{ PP_SL };			// objects that use shapes
	Array<physjoint_t>			m_joints{ PP_SL };			// joints which uses objects

	maBox					m_bbox;

	physmodelprops_t			m_props;					// model usage
	bool						m_forceGroupSubdivision;
};
