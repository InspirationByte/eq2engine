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

// an animation LoadFBXAnimations makes
struct FBXAnimationInfo
{
	EqString	name;
	int			numFrames{ 0 };
};

struct DSModelContainer
{
	DSModelPtr		model;
	DSShapeDataPtr	shapeData;
	Matrix4x4		transform{ identity4 };
};

// loads multiple FBX geometries; animations gets the animations LoadFBXAnimations can make
bool LoadFBX(Array<DSModelContainer>& modelContainerList, const char* filename, Array<FBXAnimationInfo>* animations = nullptr);
bool LoadFBXAnimations(Array<DSAnimData>& animations, const char* filename, const char* meshFilter);

// Loads FBX as a single model. For editor use.
bool LoadFBXCompound(DSModel& model, const char* filename);

// DEPRECATED
bool LoadFBXShapes(DSModelContainer& modelContainer, const char* filename);

} // namespace
