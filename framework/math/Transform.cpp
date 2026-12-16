#include "math_common.h"
#include "Transform.h"

maTransform::maTransform(const maVec3& origin, const maQuat& orientation, const maVec3& scale)
	: t(origin)
	, r(orientation)
	, s(scale)
{
	ASSERT(isValid());
}

maTransform::maTransform(const maVec3& origin, const maVec3& eulerAnglesXYZ, const maVec3& scale)
	: t(origin)
	, r(maRotateXYZ(eulerAnglesXYZ.x, eulerAnglesXYZ.y, eulerAnglesXYZ.z))
	, s(scale)
{
	ASSERT(isValid());
}

maTransform::maTransform(const maMat4& matrix)
{
	t = matrix.getTranslationComponent();

	maMat3 rotMatrix = matrix.getRotationComponent();
	s.x = maLength(rotMatrix.rows[0]);
	s.y = maLength(rotMatrix.rows[1]);
	s.z = maLength(rotMatrix.rows[2]);

	const float invScaleX = (s.x > F_EPS) ? 1.0f / s.x : FLT_MAX;
	const float invScaleY = (s.y > F_EPS) ? 1.0f / s.y : FLT_MAX;
	const float invScaleZ = (s.z > F_EPS) ? 1.0f / s.z : FLT_MAX;

	rotMatrix.rows[0] *= invScaleX;
	rotMatrix.rows[1] *= invScaleY;
	rotMatrix.rows[2] *= invScaleZ;
	r = rotMatrix;

	ASSERT(isValid());
}

bool maTransform::isValid() const
{
	return r.isValid() && maIsValid(t) && maIsValid(s);
}

maVec3 maTransform::forward() const
{
	return maRotateVector(vec3_forward, r);
}

maVec3 maTransform::right() const
{
	return maRotateVector(vec3_right, r);
}

maVec3 maTransform::up() const
{
	return maRotateVector(vec3_up, r);
}

maMat4 maTransform::toMatrix() const
{
	maMat4 newTransform = r * maScale3(s.x, s.y, s.z);
	newTransform.setTranslationTransposed(t);
	return newTransform;
}

maTransform	maTransform::operator!() const
{
	maTransform invTrs;
	invTrs.r = maInverse(r);
	invTrs.t = -t;
	invTrs.s = 1.0f / s;
	return invTrs;
}

maTransform	maInverse(const maTransform& trs)
{
	return !trs;
}
 
template <typename T>
TVec3D<T> maRotateVector(const TVec3D<T>& in, const maTransform& trs)
{
	return maRotateVector(maVec3(in), trs.r);
}

template <typename T>
TVec3D<T> maTransformPoint(const TVec3D<T>& in, const maTransform& trs)
{
	const maVec3 pointRot = maRotateVector(maVec3(in), trs.r) * trs.s;
	return trs.t + pointRot;
}

template <typename T>
TVec3D<T> maTransformPointInverse(const TVec3D<T>& in, const maTransform& trs)
{
	maTransform invTrs = maInverse(trs);
	const maVec3 pointRot = maRotateVector(maVec3(in) + invTrs.t, invTrs.r) * invTrs.s;
	return pointRot;
}

template maVec3 maRotateVector(const maVec3& in, const maTransform& trs);
template maFixVec3 maRotateVector(const maFixVec3& in, const maTransform& trs);
template maVec3 maTransformPoint(const maVec3& in, const maTransform& trs);
template maFixVec3 maTransformPoint(const maFixVec3& in, const maTransform& trs);
template maVec3 maTransformPointInverse(const maVec3& in, const maTransform& trs);
template maFixVec3 maTransformPointInverse(const maFixVec3& in, const maTransform& trs);