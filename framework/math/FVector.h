//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium fixed vector math part
//////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "FixedMath.h"

template<typename T> struct TVec2D;
template<typename T> struct TVec3D;
template<typename T> struct TVec4D;
template<typename T> struct TMat2;
template<typename T> struct TMat3;
template<typename T> struct TMat4;
template<typename T> struct TPlane;
template<typename T> struct TAABBox3D;

// fixed vectors
typedef TVec2D<FReal>	maFixVec2;
typedef TVec3D<FReal>	maFixVec3;
typedef TVec4D<FReal>	maFixVec4;

// fixed matrices
typedef TMat2<FReal>	maFixMat2;
typedef TMat3<FReal>	maFixMat3;
typedef TMat4<FReal>	maFixMat4;

typedef TPlane<FReal>	maFixPlane;
typedef TAABBox3D<FReal>	maFixBox;

// define some functions that only can be used correctly on fixed point variables
