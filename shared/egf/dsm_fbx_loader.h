//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description:
//////////////////////////////////////////////////////////////////////////////////

#pragma once

namespace SharedModel
{
struct DSModel;
using DSModelPtr = CRefPtr<DSModel>;
struct DSShapeData;
using DSShapeDataPtr = CRefPtr<DSShapeData>;
struct DSAnimData;

struct DSModelContainer
{
	DSModelPtr		model;
	DSShapeDataPtr	shapeData;
	Matrix4x4		transform{ identity4 };
};

// loads multiple FBX geometries; animationNames gets the animations LoadFBXAnimations can make
bool LoadFBX(Array<DSModelContainer>& modelContainerList, const char* filename, Array<EqString>* animationNames = nullptr);
bool LoadFBXAnimations(Array<DSAnimData>& animations, const char* filename, const char* meshFilter);

// Loads FBX as a single model. For editor use.
bool LoadFBXCompound(DSModel& model, const char* filename);

// DEPRECATED
bool LoadFBXShapes(DSModelContainer& modelContainer, const char* filename);

} // namespace
