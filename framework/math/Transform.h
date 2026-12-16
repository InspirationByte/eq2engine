#pragma once

struct maTransform
{
	maVec3		t{ vec3_zero };
	maQuat		r{ qidentity };
	maVec3		s{ 1.0f };

	maTransform() = default;

	maTransform(const maVec3& origin, const maQuat& orientation = qidentity, const maVec3& scale = maVec3(1.0f));
	maTransform(const maVec3& origin, const maVec3& eulerAnglesXYZ = vec3_zero, const maVec3& scale = maVec3(1.0f));
	maTransform(const maMat4& matrix);

	bool			isValid() const;

	maVec3		forward() const;
	maVec3		right() const;
	maVec3		up() const;

	maMat4		toMatrix() const;
	maTransform		operator!() const;
};

// rotates vector by transform
template <typename T>
TVec3D<T> maRotateVector(const TVec3D<T>& in, const maTransform& trs);

// transforms point by transform
template <typename T>
TVec3D<T> maTransformPoint(const TVec3D<T>& in, const maTransform& trs);

// transforms point by transform (inverse)
template <typename T>
TVec3D<T> maTransformPointInverse(const TVec3D<T>& in, const maTransform& trs);

// inverts transform
maTransform	maInverse(const maTransform& trs);