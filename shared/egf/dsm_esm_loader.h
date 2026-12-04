//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description:
//////////////////////////////////////////////////////////////////////////////////

#pragma once
class Tokenizer;

namespace SharedModel
{
struct DSModel;
struct DSAnimData;

struct DSShapeVert
{
	Vector3D	position;
	Vector3D	normal;

	int			vertexId{ -1 };
};

struct DSShapeKey
{
	Array<DSShapeVert>	verts{ PP_SL };
	EqString			name;
	int					time{ 0 };
};

struct DSShapeData
	: RefCountedObject<DSShapeData, RefCountDefaultPolicy, RefCountedUnsafe>
{
	~DSShapeData();

	Array<DSShapeKey*>	shapes{ PP_SL };
	EqString			reference;
};
using DSShapeDataPtr = CRefPtr<DSShapeData>;

bool	ReadBones(Tokenizer& tok, DSModel& pModel);

int		FindShapeKeyIndex(const DSShapeData& data, const char* shapeKeyName );
void	AssignShapeKeyVertexIndexes(DSModel& mod, const DSShapeData* shapeData);

bool	LoadESM(DSModel& model, const char* filename);
bool	LoadESXShapes(DSShapeData& data, const char* filename);

// the ESA file of an animation name in dir: anims/<name>.esa, else <name>.esa; empty when there is none.
// The name may have dots ("Armature.000Action"), .esa is appended unless the name ends with it
EqString FindESAFile(const char* dir, const char* animName);

// reads the bones of an ESA animation to skeleton and their frames to animData (a frame list per bone,
// released by the caller with delete[] like the other DSAnimData)
bool	LoadESA(DSModel& skeleton, DSAnimData& animData, const char* filename);

} // namespace
