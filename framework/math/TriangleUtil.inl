//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Geometry tools - not so inline
//////////////////////////////////////////////////////////////////////////////////

template <typename T>
void maComputeTriangleNormal( const TVec3D<T> &v0, const TVec3D<T> &v1, const TVec3D<T> &v2, TVec3D<T>& normal)
{
	normal = maNormalize(maCross(v2 - v1, v0 - v1));
}

template <typename T, typename T2>
void maComputeTriangleTBN( const TVec3D<T> &v0, const TVec3D<T> &v1, const TVec3D<T> &v2, const TVec2D<T2> &t0, const TVec2D<T2> &t1, const TVec2D<T2> &t2, TVec3D<T>& normal, TVec3D<T>& tangent, TVec3D<T>& binormal)
{
	//Calculate vectors along polygon sides
	TVec3D<T> side0 = v0-v1;
	TVec3D<T> side1 = v2-v1;

	//Calculate normal
	normal = maCross(side1, side0);
	normal = maNormalize(normal);

	//Calculate s tangent
	float deltaT0 = t0.y - t1.y;
	float deltaT1 = t2.y - t1.y;

	TVec3D<T> tempSTangent = deltaT1 * side0 - deltaT0 * side1;
	tempSTangent = maNormalize(tempSTangent);

	//Calculate t tangent
	float deltaS0 = t0.x - t1.x;
	float deltaS1 = t2.x - t1.x;
	TVec3D<T> tempTTangent = deltaS1 * side0 - deltaS0 * side1;
	tempTTangent = maNormalize(tempTTangent);

	//reverse tangents if necessary
	TVec3D<T> tangentCross = maCross(tempSTangent, tempTTangent);
	if(maDot(tangentCross, normal)<0.0f)
	{
		tempSTangent = -tempSTangent;
		tempTTangent = -tempTTangent;
	}

	//Output results
	tangent = tempSTangent;
	binormal = tempTTangent;
}

template <typename T>
float maComputeTriangleArea( const TVec3D<T> &v0, const TVec3D<T> &v1, const TVec3D<T> &v2 )
{
	return 0.25f * maLength(maCross(v1 - v0, v2 - v0));
}