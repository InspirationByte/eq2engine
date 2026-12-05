//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description:
//////////////////////////////////////////////////////////////////////////////////

#pragma once
class Tokenizer;
class IFileStream;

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

// The binary formats (the transfer format of the Blender link and the saved files): a loader tells
// them from the text formats ("ESM1" / text) by the identifier in the first bytes.
static constexpr int ESM_BINARY_IDENT = MAKECHAR4('E', 'S', 'M', '2');
static constexpr int ESX_BINARY_IDENT = MAKECHAR4('E', 'S', 'X', '2');
static constexpr int ESA_BINARY_IDENT = MAKECHAR4('E', 'S', 'A', '2');

void	WriteESM(IFileStream* stream, const DSModel& model);
bool	ReadESM(IFileStream* stream, DSModel& model);

void	WriteESX(IFileStream* stream, const DSShapeData& data);
bool	ReadESX(IFileStream* stream, DSShapeData& shapeData);

// the frames of each skeleton bone
void	WriteESA(IFileStream* stream, const DSModel& skeleton, const DSAnimData& animData);
bool	ReadESA(IFileStream* stream, DSModel& skeleton, DSAnimData& animData);

// reads the bones of an ESA animation to skeleton and their frames to animData (a frame list per bone,
// released by the caller with delete[] like the other DSAnimData)
bool	LoadESA(DSModel& skeleton, DSAnimData& animData, const char* filename);

} // namespace
