//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Matrix (m2x2,m3x3,m4x4)
//////////////////////////////////////////////////////////////////////////////////

#include "math_common.h"
#include "Matrix.h"

/* --------------------------------------------------------------------------------- */

Matrix4x4 maPerspectiveMatrix(const float fov, const float zNear, const float zFar)
{
	float sinF, cosF;
	maSinCos(0.5f * fov,&sinF,&cosF);

	const float s = cosF / sinF;

	return Matrix4x4(
		s, 0, 0, 0,
		0, s, 0, 0,
		0, 0, zNear / (zNear - zFar), (zFar * zNear) / (zFar - zNear),
		0, 0, 1, 0);
}

Matrix4x4 maPerspectiveMatrixX(const float fov, const int width, const int height, const float zNear, const float zFar)
{
	float sinF, cosF;
	maSinCos(0.5f * fov,&sinF,&cosF);

	const float w = cosF / sinF;
	const float h = (w * width) / height;

	return Matrix4x4(
		w, 0, 0, 0,
		0, h, 0, 0,
		0, 0, zNear / (zNear - zFar), (zFar * zNear) / (zFar - zNear),
		0, 0, 1, 0);
}

Matrix4x4 maPerspectiveMatrixY(const float fov, const int width, const int height, const float zNear, const float zFar)
{
	float sinF, cosF;
	maSinCos(0.5f * fov, &sinF, &cosF);

	const float h = cosF / sinF;
	const float w = (h * height) / width;

	return Matrix4x4(
		w, 0, 0, 0,
		0, h, 0, 0,
		0, 0, zNear / (zNear - zFar), (zFar * zNear) / (zFar - zNear),
		0, 0, 1, 0);
}

Matrix4x4 maOrthoMatrixR(const float left, const float right, const float top, const float bottom, const float zNear, const float zFar)
{
	Matrix4x4 mat = _identity4<float>();

	const float yy = 1.0f / (bottom - top);

	mat.rows[0][0] = 2.0f / (right - left);
	mat.rows[1][1] = 2.0f * yy;
	mat.rows[2][2] = 1.0f / (zNear - zFar);

	mat.rows[0][3] = (left + right) / (left - right);
	mat.rows[1][3] = (top + bottom) * yy;
	mat.rows[2][3] = zFar / (zFar - zNear);

	return mat;
}

Matrix4x4 maOrthoMatrix(const float left, const float right, const float top, const float bottom, const float zNear, const float zFar)
{
	Matrix4x4 mat = _identity4<float>();

	const float yy = 1.0f / (bottom - top);
	const float zz = 1.0f / (zNear - zFar);

	mat.rows[0][0] = 2.0f / (right - left);
	mat.rows[1][1] = 2.0f * yy;
	mat.rows[2][2] = 2.0f * zz;

	mat.rows[0][3] = (right + left) / (left - right);
	mat.rows[1][3] = (top + bottom) * yy;
	mat.rows[2][3] = (zNear + zFar) * zz;

	return mat;
}

Matrix4x4 maProjection2DScreen(float wide, float tall)
{
	// create valid screen matrix
	Matrix4x4 mat = _identity4<float>();

	mat.rows[0].x = (2.0f / wide);
	mat.rows[0].w = -1.0f;

	mat.rows[1].y = -(2.0f / tall);
	mat.rows[1].w = 1.0f;

	return mat;
}

Matrix4x4 maToD3DProjection(const Matrix4x4 &m)
{
	Matrix4x4 mat;

	mat.rows[0] = m.rows[0];
	mat.rows[1] = m.rows[1];
	mat.rows[2] = 0.5f * (m.rows[2] + m.rows[3]);
	mat.rows[3] = m.rows[3];

	return mat;
}

Matrix4x4 maToGLProjection(const Matrix4x4 &m)
{
	Matrix4x4 mat;

	mat.rows[0] = m.rows[0];
	mat.rows[1] = m.rows[1];
	mat.rows[2] = m.rows[2] * 2.0f - m.rows[3];
	mat.rows[3] = m.rows[3];

	return mat;
}

Matrix4x4 maCubeViewMatrix(ECubeSide side)
{
	switch(side)
	{
	case ECubeSide::POSITIVE_X:
		return Matrix4x4(
			0, 0, -1, 0,
			0, 1,  0, 0,
			1, 0,  0, 0,
			0, 0,  0, 1);
	case ECubeSide::NEGATIVE_X:
		return Matrix4x4(
			 0, 0, 1, 0,
			 0, 1, 0, 0,
			-1, 0, 0, 0,
			 0, 0, 0, 1);
	case ECubeSide::POSITIVE_Y:
		return Matrix4x4(
			1, 0,  0, 0,
			0, 0, -1, 0,
			0, 1,  0, 0,
			0, 0,  0, 1);
	case ECubeSide::NEGATIVE_Y:
		return Matrix4x4(
			1,  0, 0, 0,
			0,  0, 1, 0,
			0, -1, 0, 0,
			0,  0, 0, 1);
	case ECubeSide::POSITIVE_Z:
		return Matrix4x4(
			1, 0, 0, 0,
			0, 1, 0, 0,
			0, 0, 1, 0,
			0, 0, 0, 1);
	//case ECubeSide::NEGATIVE_Z:
	default:
		return Matrix4x4(
			-1, 0,  0, 0,
			 0, 1,  0, 0,
			 0, 0, -1, 0,
			 0, 0,  0, 1);
	}
}

Matrix4x4 maCubeProjectionMatrixGL(const float zNear, const float zFar)
{
	const float zz = 1.0f / (zFar - zNear);
	return Matrix4x4(
		1,  0, 0, 0,
		0, -1, 0, 0,
		0,  0, (zFar + zNear) * zz, -(2 * zFar * zNear) * zz,
		0,  0, 1, 0);
}

Matrix4x4 maCubeProjectionMatrixD3D(const float zNear, const float zFar)
{
	return Matrix4x4(
		1, 0, 0, 0,
		0, 1, 0, 0,
		0, 0, zFar / (zFar - zNear), (zFar * zNear) / (zNear - zFar),
		0, 0, 1, 0);
}

// converts matrix to euler angles of X-Y-Z order
Vector3D maEulerMatrixXYZ(const Matrix3x3 &matrix)
{
	double angle_x,angle_y,angle_z;
	double ftrx,ftry;

	angle_y = -maAsin( (double)matrix.rows[0][2]);
	const double C =  maCos( (double)angle_y );

	if ( C * 8192.0f > FLT_EPSILON )
	{
		const double onyByC = 1.0f / C;

		ftrx      =  matrix.rows[2][2] * onyByC;
		ftry      = -matrix.rows[1][2] * onyByC;

		angle_x  = maAtan2( ftry, ftrx );

		ftrx      =  matrix.rows[0][0] * onyByC;
		ftry      = -matrix.rows[0][1] * onyByC;

		angle_z  = maAtan2( ftry, ftrx );
	}
	else
	{
		angle_x  = 0;

		ftrx      = matrix.rows[1][1];
		ftry      = matrix.rows[1][0];

		angle_z  = maAtan2( ftry, ftrx );
	}

	return Vector3D(-angle_x,angle_y,-angle_z);
}

// converts matrix to euler angles of Z-X-Y order
Vector3D maEulerMatrixZXY(const Matrix3x3 &matrix)
{
	const float a = maAsin(matrix.rows[1][2]);
	const float ca = maCos(a);

	if (maAbs(static_cast<double>(ca)) > 0.0005f) // handle gimbal lock
	{
		const double onyByCa = 1.0f / ca;

		return Vector3D(
			a,
			maAtan2(static_cast<float>(-matrix.rows[0][2] * onyByCa), static_cast<float>(matrix.rows[2][2] * onyByCa)),
			maAtan2(static_cast<float>(-matrix.rows[1][0] * onyByCa), static_cast<float>(matrix.rows[1][1] * onyByCa))
		);
	}
	else // gimbal lock has occurred
	{
		return Vector3D(
			a,
			maAtan2(matrix.rows[2][0], matrix.rows[0][0]),
			0
		);
	}
}
