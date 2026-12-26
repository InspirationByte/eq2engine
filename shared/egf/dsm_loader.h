//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Shared Model loader
//////////////////////////////////////////////////////////////////////////////////

#pragma once

namespace SharedModel
{

struct DSWeight
{
	int		bone{ 0 };
	float	weight{ 0.0f };
};
using DSWeightList = FixedArray<DSWeight, 48>;

struct DSVertex
{
	maVec3		position{ 0.0f };
	maVec3		normal{ 0.5f };
	maColor			color{ color_white };

	maVec2		texcoord{ 0.0f };
	int				vertexId{ 0 };

	DSWeightList	weights;
};

struct DSMesh
{
	EqString		texture;
	Array<DSVertex>	verts{ PP_SL };
	Array<int>		indices{ PP_SL };
};

struct DSBone
{
	EqString		name;
	EqString		parentName;

	int				boneIdx{ -1 };
	int				parentIdx{ -1 };

	maVec3		position{ 0 };
	maVec3		angles{ 0 };
};

struct DSModel
	: public RefCountedObject<DSModel, RefCountDefaultPolicy, RefCountedUnsafe>
{
	~DSModel();
	EqString		name;

	Array<DSMesh*>	meshes{ PP_SL };
	Array<DSBone>	bones{ PP_SL };

	DSBone*			FindBone(const char* name);
	DSMesh*			FindMeshByName(const char* name);
};
using DSModelPtr = CRefPtr<DSModel>;

struct DSAnimFrame
{
	maVec3		position;
	maVec3		angles;
};

struct DSBoneFrames
{
	DSAnimFrame*	keyFrames{ nullptr };
	int				numFrames{ 0 };
};

struct DSAnimData
{
	EqString		name;
	DSBoneFrames*	bones{ nullptr };
};

//------------------------------------------------------------------------------------

int		SortAndBalanceBones(int count, int maxCount, int* bones, float* weights, const float minWeight = 0.05f);

bool	LoadSharedModel(DSModel& model, const char* filename);
// .esm (binary ESM2) or .obj; pass SP_DIRECT for an absolute path
bool	SaveSharedModel(const DSModel& model, const char* filename, int searchPath = -1);

struct DSShapeData;
bool	SaveSharedShapes(const DSShapeData& shapeData, const char* filename, int searchPath = -1);	// binary ESX2
bool	SaveSharedAnimation(const DSModel& skeleton, const DSAnimData& animData, const char* filename, int searchPath = -1);	// binary ESA2

int		GetTotalVertsOfDSM(const DSModel& model);

} // namespace
