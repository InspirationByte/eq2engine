#include "math_common.h"
#include "Transform.h"

Transform3D::Transform3D(const Vector3D& origin, const Quaternion& orientation, const Vector3D& scale)
	: t(origin)
	, r(orientation)
	, s(scale)
{
	ASSERT(isValid());
}

Transform3D::Transform3D(const Vector3D& origin, const Vector3D& eulerAnglesXYZ, const Vector3D& scale)
	: t(origin)
	, r(maRotateXYZ(eulerAnglesXYZ.x, eulerAnglesXYZ.y, eulerAnglesXYZ.z))
	, s(scale)
{
	ASSERT(isValid());
}

Transform3D::Transform3D(const Matrix4x4& matrix)
{
	t = matrix.getTranslationComponent();

	Matrix3x3 rotMatrix = matrix.getRotationComponent();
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

bool Transform3D::isValid() const
{
	return r.isValid() && maIsValid(t) && maIsValid(s);
}

Vector3D Transform3D::forward() const
{
	return maRotateVector(vec3_forward, r);
}

Vector3D Transform3D::right() const
{
	return maRotateVector(vec3_right, r);
}

Vector3D Transform3D::up() const
{
	return maRotateVector(vec3_up, r);
}

Matrix4x4 Transform3D::toMatrix() const
{
	Matrix4x4 newTransform = r * maScale3(s.x, s.y, s.z);
	newTransform.setTranslationTransposed(t);
	return newTransform;
}

Transform3D	Transform3D::operator!() const
{
	Transform3D invTrs;
	invTrs.r = maInverse(r);
	invTrs.t = -t;
	invTrs.s = 1.0f / s;
	return invTrs;
}

Transform3D	maInverse(const Transform3D& trs)
{
	return !trs;
}
 
template <typename T>
TVec3D<T> maRotateVector(const TVec3D<T>& in, const Transform3D& trs)
{
	return maRotateVector(Vector3D(in), trs.r);
}

template <typename T>
TVec3D<T> maTransformPoint(const TVec3D<T>& in, const Transform3D& trs)
{
	const Vector3D pointRot = maRotateVector(Vector3D(in), trs.r) * trs.s;
	return trs.t + pointRot;
}

template <typename T>
TVec3D<T> maTransformPointInverse(const TVec3D<T>& in, const Transform3D& trs)
{
	Transform3D invTrs = maInverse(trs);
	const Vector3D pointRot = maRotateVector(Vector3D(in) + invTrs.t, invTrs.r) * invTrs.s;
	return pointRot;
}

template Vector3D maRotateVector(const Vector3D& in, const Transform3D& trs);
template FVector3D maRotateVector(const FVector3D& in, const Transform3D& trs);
template Vector3D maTransformPoint(const Vector3D& in, const Transform3D& trs);
template FVector3D maTransformPoint(const FVector3D& in, const Transform3D& trs);
template Vector3D maTransformPointInverse(const Vector3D& in, const Transform3D& trs);
template FVector3D maTransformPointInverse(const FVector3D& in, const Transform3D& trs);