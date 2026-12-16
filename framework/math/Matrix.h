//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Matrix classes (m2x2,m3x3,m4x4)
//////////////////////////////////////////////////////////////////////////////////

#pragma once

struct Quaternion;

template <class T>
struct TMat2 // Matrix2x2
{
	union
	{
		struct {
			TVec2D<T> rows[2];
		};
		struct {
			TVec2D<T> r1;
			TVec2D<T> r2;
		};
		struct {
			float m11;
			float m12;
			float m21;
			float m22;
		};
	};

	TMat2<T>(){}

	template <class T2>
	TMat2<T>(const TMat2<T2>& other) : rows(other)
	{}

	TMat2<T>(const TVec2D<T>& row0, const TVec2D<T>& row1) 
		: rows{ row0, row1 }
	{}

	TMat2<T>(	const T m00, const T m01,
				const T m10, const T m11) 
		: rows{ {m00, m01 }, { m10, m11 }}
	{}

	operator const T *() const { return (const T *) rows; }
};


template <typename T>
TMat2<T> operator + (const TMat2<T> &m, const TMat2<T> &n);

template <typename T>
TMat2<T> operator - (const TMat2<T> &m, const TMat2<T> &n);

template <typename T>
TMat2<T> operator - (const TMat2<T> &m);

template <typename T>
TMat2<T> operator * (const TMat2<T> &m, const TMat2<T> &n);

template <typename T>
TVec2D<T> operator * (const TMat2<T> &m, const TVec2D<T> &v);

template <typename T>
TMat2<T> operator * (const TMat2<T> &m, const T x);

template <typename T>
TMat2<T> operator ! (const TMat2<T> &m);


/* --------------------------------------------------------------------------------- */

template <class T>
struct TMat3 // Matrix3x3
{
	union
	{
		struct {
			TVec3D<T> rows[3];
		};
		struct {
			TVec3D<T> r1;
			TVec3D<T> r2;
			TVec3D<T> r3;
		};
		struct {
			float m11;
			float m12;
			float m13;
			float m21;
			float m22;
			float m23;
			float m31;
			float m32;
			float m33;
		};
	};

	TMat3<T>() {}

	template <class T2>
	TMat3<T>(const TMat3<T2>& other) : rows(other)
	{}

	TMat3<T>(const TVec3D<T> &row0, const TVec3D<T> &row1, const TVec3D<T> &row2) :
		rows{ row0, row1,row2 }
	{}

	TMat3<T>(	const T m00, const T m01, const T m02,
				const T m10, const T m11, const T m12,
				const T m20, const T m21, const T m22)
		: rows{ {m00, m01, m02}, {m10, m11, m12}, {m20, m21, m22} }
	{}

	TMat3<T>(const Quaternion &q);

	TMat3<T>(const TVec3D<T>& axis, const float angle)
	{
		float sinA, cosA;
		maSinCos(angle, &sinA, &cosA);

		rows[0] = TVec3D<T>(axis.x * axis.x * (1 - cosA) + cosA,
			axis.x * axis.y * (cosA - 1) + axis.z * sinA,
			axis.x * axis.z * (1 - cosA) + axis.y * sinA);

		rows[1] = TVec3D<T>(axis.x * axis.y * (cosA - 1) - axis.z * sinA,
			axis.y * axis.y * (1 - cosA) + cosA,
			axis.y * axis.z * (cosA - 1) + axis.x * sinA);

		rows[2] = TVec3D<T>(axis.x * axis.z * (1 - cosA) - axis.y * sinA,
			axis.y * axis.z * (cosA - 1) - axis.x * sinA,
			axis.z * axis.z * (1 - cosA) + cosA);
	}

	T* toRaw() {return (T *) rows;}

	T& operator () (int row, int col) const { return rows[row][col]; }

	operator const T *() const { return (const T *) rows; }
};

template <typename T>
TMat3<T> operator + (const TMat3<T> &m, const TMat3<T> &n);

template <typename T>
TMat3<T> operator - (const TMat3<T> &m, const TMat3<T> &n);

template <typename T>
TMat3<T> operator - (const TMat3<T> &m);

template <typename T>
TMat3<T> operator * (const TMat3<T> &m, const TMat3<T> &n);

template <typename T>
TVec3D<T> operator * (const TMat3<T> &m, const TVec3D<T> &v);

template <typename T>
TMat3<T> operator * (const TMat3<T> &m, const T x);

template <typename T>
TMat3<T> operator ! (const TMat3<T> &m);

/* --------------------------------------------------------------------------------- */

template <class T>
struct TMat4 // Matrix4x4
{
	union
	{
		struct {
			TVec4D<T> rows[4];
		};
		struct {
			TVec4D<T> r1;
			TVec4D<T> r2;
			TVec4D<T> r3;
			TVec4D<T> r4;
		};
		struct {
			float m11;
			float m12;
			float m13;
			float m14;
			float m21;
			float m22;
			float m23;
			float m24;
			float m31;
			float m32;
			float m33;
			float m34;
			float m41;
			float m42;
			float m43;
			float m44;
		};
	};

	TMat4<T>(){}

	template <class T2>
	TMat4<T>(const TMat4<T2>& other) : rows(other)
	{}

	TMat4<T>(const TVec4D<T> &row0, 
			 const TVec4D<T> &row1, 
			 const TVec4D<T> &row2, 
			 const TVec4D<T> &row3)
		: rows {row0, row1, row2, row3}
	{
	}

	TMat4<T>(	const T m00, const T m01, const T m02, const T m03,
				const T m10, const T m11, const T m12, const T m13,
				const T m20, const T m21, const T m22, const T m23,
				const T m30, const T m31, const T m32, const T m33)
		: rows{ {m00, m01, m02, m03}, {m10, m11, m12, m13}, {m20, m21, m22, m23}, {m30, m31, m32, m33} }
	{
	}

	TMat4<T>(const Quaternion &q);

	TMat4<T>(const TVec3D<T> &axis, const float angle)
	{
		float sinA,cosA;
		maSinCos(angle, &sinA, &cosA);

		rows[0] = TVec4D<T>(axis.x * axis.x * (1 - cosA) + cosA,
							axis.x * axis.y * (cosA - 1) + axis.z * sinA,
							axis.x * axis.z * (1 - cosA) + axis.y * sinA,
							0);

		rows[1] = TVec4D<T>(axis.x * axis.y * (cosA - 1) - axis.z * sinA,
							axis.y * axis.y * (1 - cosA) + cosA,
							axis.y * axis.z * (cosA - 1) + axis.x * sinA,
							0);
		rows[2] = TVec4D<T>(axis.x * axis.z * (1 - cosA) - axis.y * sinA,
							axis.y * axis.z * (cosA - 1) - axis.x * sinA,
							axis.z * axis.z * (1 - cosA) + cosA,
							0);

		rows[3] = TVec4D<T>(0, 0, 0, 1);
	}

	template <class T2>
	TMat4<T>(const TMat3<T2> &m)
	{
		rows[0] = TVec4D<T>(m.rows[0], 0);
		rows[1] = TVec4D<T>(m.rows[1], 0);
		rows[2] = TVec4D<T>(m.rows[2], 0);
		rows[3] = TVec4D<T>(0, 0, 0, 1);
	}

	T *toRaw() {return (T *) rows;}

	operator const T *() const { return (const T *) rows; }

	T& operator () (int row, int col) const { return rows[row][col]; }

	void				setRotation(const TVec3D<T> &v);
	void				setTranslation(const TVec3D<T> &v);
	void				setTranslationTransposed(const TVec3D<T>& v);

	void				translate(const TVec3D<T> &v);

	const TVec3D<T>&	getTranslationComponent() const;
	TMat3<T>			getRotationComponent() const;

	const TVec3D<T>		getTranslationComponentTransposed() const;
	TMat3<T>			getRotationComponentTransposed() const;
};

template <typename T>
TMat4<T> operator + (const TMat4<T> &m, const TMat4<T> &n);

template <typename T>
TMat4<T> operator - (const TMat4<T> &m, const TMat4<T> &n);

template <typename T>
TMat4<T> operator - (const TMat4<T> &m);

template <typename T>
TMat4<T> operator * (const TMat4<T> &m, const TMat4<T> &n);

template <typename T>
TVec4D<T> operator * (const TMat4<T> &m, const TVec4D<T> &v);

template <typename T>
TVec3D<T> operator * (const TMat4<T> &m, const TVec3D<T> &v);

template <typename T>
TMat4<T> operator * (const TMat4<T> &m, const T x);

template <typename T>
TMat4<T> operator ! (const TMat4<T> &m);

// Define common matrix types:

typedef TMat2<float> Matrix2x2;
typedef TMat3<float> Matrix3x3;
typedef TMat4<float> Matrix4x4;

typedef TMat2<int> IMatrix2x2;
typedef TMat3<int> IMatrix3x3;
typedef TMat4<int> IMatrix4x4;

/* --------------------------------------------------------------------------------- */

// finds matrix2 determinant
template <typename T>
T maDet(const TMat2<T> &m);

// finds matrix3 determinant
template <typename T>
T maDet(const TMat3<T> &m);

// does swap (rows-columns) of matrix4
template <typename T>
TMat2<T> maTranspose(const TMat2<T> &m);

// does swap (rows-columns) of matrix3
template <typename T>
TMat3<T> maTranspose(const TMat3<T> &m);

// does swap (rows-columns) of matrix4
template <typename T>
TMat4<T> maTranspose(const TMat4<T> &m);

//----------------------------------------------------------------------------------

// matrix rotation
template <typename T>
TMat2<T> maRotate2(const T angle);

//----------------------------------------------------------------------------------

// matrix3 x rotation
template <typename T>
TMat3<T> maRotateX3(const T angle);

// matrix3 y rotation
template <typename T>
TMat3<T> maRotateY3(const T angle);

// matrix3 z rotation
template <typename T>
TMat3<T> maRotateZ3(const T angle);

// matrix3 x-y rotation
template <typename T>
TMat3<T> maRotateXY3(const T angleX, const T angleY);

// matrix3 y-x rotation
template <typename T>
TMat3<T> maRotateYX3(const T angleX, const T angleY);

// matrix3 x-y-z rotation
template <typename T>
TMat3<T> maRotateXYZ3(const T angleX, const T angleY, const T angleZ);

// matrix3 z-x-y rotation
template <typename T>
TMat3<T> maRotateZXY3(const T angleX, const T angleY, const T angleZ);

// matrix3 y-z-x rotation
template <typename T>
TMat3<T> maRotateYZX3(const T angleX, const T angleY, const T angleZ);

// maxtrix3 axis angle rotation
template <typename T>
TMat3<T> maRotateAxis3(const TVec3D<T>& axis, T angle);

//----------------------------------------------------------------------------------

// matrix4 x rotation
template <typename T>
TMat4<T> maRotateX4(const T angle);

// matrix4 y rotation
template <typename T>
TMat4<T> maRotateY4(const T angle);

// matrix4 z rotation
template <typename T>
TMat4<T> maRotateZ4(const T angle);

// matrix4 x-y rotation
template <typename T>
TMat4<T> maRotateXY4(const T angleX, const T angleY);

// matrix4 y-x rotation
template <typename T>
TMat4<T> maRotateYX4(const T angleX, const T angleY);

// matrix4 x-y-z rotation
template <typename T>
TMat4<T> maRotateXYZ4(const T angleX, const T angleY, const T angleZ);

// matrix4 z-x-y rotation
template <typename T>
TMat4<T> maRotateZXY4(const T angleX, const T angleY, const T angleZ);

// matrix4 y-z-x rotation
template <typename T>
TMat4<T> maRotateYZX4(const T angleX, const T angleY, const T angleZ);

//----------------------------------------------------------------------------------

// matrix4 vector translation
template <typename T>
TMat4<T> maTranslate(const TVec3D<T> &v);

// matrix4 xyz translation
template <typename T>
TMat4<T> maTranslate(const T x, const T y, const T z);

// matrix2 uv scaling
template <typename T>
TMat2<T> maScale2(const T u, const T v);

// matrix3 xyz scaling
template <typename T>
TMat3<T> maScale3(const T x, const T y, const T z);

// matrix4 xyz scaling
template <typename T>
TMat4<T> maScale4(const T x, const T y, const T z);

// makes identity matrix2
template <typename T>
TMat2<T> _identity2();

// makes identity matrix3
template <typename T>
TMat3<T> _identity3();

// makes identity matrix4
template <typename T>
TMat4<T> _identity4();

// rotates vector by matrix3
template <typename T>
TVec3D<T> maRotateVector(const TVec3D<T> &in, const TMat3<T>& mat);

// rotates vector by matrix4
template <typename T>
TVec3D<T> maRotateVector(const TVec3D<T>& in, const TMat4<T>& mat);

// rotates vector by transposed matrix3
template <typename T>
TVec3D<T> maRotateVectorTransposed(const TVec3D<T>& in, const TMat3<T>& mat);

// rotates vector by transposed matrix4
template <typename T>
TVec3D<T> maRotateVectorTransposed(const TVec3D<T>& in, const TMat4<T>& mat);

// transforms point by matrix4
template <typename T>
TVec3D<T> maTransformPoint(const TVec3D<T> &in, const TMat4<T>& mat);

// transforms point by transposed matrix4
template <typename T>
TVec3D<T> maTransformPointTransposed(const TVec3D<T>& in, const TMat4<T>& mat);

// translates vector by matrix4
template <typename T>
TVec3D<T> maTranslateVector(const TVec3D<T>& in, const TMat4<T>& mat);

// translate vector by transposed matrix
template <typename T>
TVec3D<T> maTranslateVectorTransposed(const TVec3D<T>& in, const TMat4<T>& mat);

// inverts matrix
template <typename T>
TMat4<T> maInverse(const TMat4<T> &m);

// generates perspective projection matrix
Matrix4x4 maPerspectiveMatrix(const float fov, const float zNear, const float zFar);

// generates perspective projection matrix with view width/height x aspect
Matrix4x4 maPerspectiveMatrixX(const float fov, const int width, const int height, const float zNear, const float zFar);

// generates perspective projection matrix with view width/height y aspect
Matrix4x4 maPerspectiveMatrixY(const float fov, const int width, const int height, const float zNear, const float zFar);

// generates right-handed orthographic projection matrix correct for rendering
Matrix4x4 maOrthoMatrixR(const float left, const float right, const float top, const float bottom, const float zNear, const float zFar);

// generates right-handed orthographic projection matrix correct for computations
Matrix4x4 maOrthoMatrix(const float left, const float right, const float top, const float bottom, const float zNear, const float zFar);

// generates right-handed, screen-oriented 2D matrix
Matrix4x4 maProjection2DScreen(float wide, float tall);

// converts projection to Direct3D
Matrix4x4 maToD3DProjection(const Matrix4x4 &m);

// converts projection to OpenGL (NDC depth)
Matrix4x4 maToGLProjection(const Matrix4x4 &m);

// generates cubic modelview matrix
Matrix4x4 maCubeViewMatrix(ECubeSide side);

// generates cubeprojection matrix for OpenGL
Matrix4x4 maCubeProjectionMatrixGL(const float zNear, const float zFar);

// generates cubeprojection matrix for Direct3D
Matrix4x4 maCubeProjectionMatrixD3D(const float zNear, const float zFar);

// converts matrix3 to euler angles of X-Y-Z order
Vector3D maEulerMatrixXYZ(const Matrix3x3 &matrix);

// converts matrix3 to euler angles of Z-X-Y order
Vector3D maEulerMatrixZXY(const Matrix3x3 &matrix);

// Like D3D
typedef TMat2<float> float2x2;
typedef TMat3<float> float3x3;
typedef TMat4<float> float4x4;

// template specialization
static const Matrix2x2 identity2 = _identity2<float>();
static const Matrix3x3 identity3 = _identity3<float>();
static const Matrix4x4 identity4 = _identity4<float>();

