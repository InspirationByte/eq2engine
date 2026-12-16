//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Math test helpers: seeded inputs and the bit hash of results
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "math/Random.h"
#include "utils/CRC32.h"

// seeded inputs, the same on every run
class MathTestInputs
{
public:
	MathTestInputs(int seed) { m_rnd.SetSeed(seed); }

	float		Float(float minVal = -10.0f, float maxVal = 10.0f) { return m_rnd.RandomFloat(minVal, maxVal); }

	// each value in its own statement: the order of argument evaluation differs between compilers
	Vector3D	Vec3(float range = 10.0f)
	{
		Vector3D v;
		v.x = Float(-range, range);
		v.y = Float(-range, range);
		v.z = Float(-range, range);
		return v;
	}

	Vector4D	Vec4(float range = 10.0f)
	{
		Vector4D v;
		v.xyz() = Vec3(range);
		v.w = Float(-range, range);
		return v;
	}

	Matrix3x3	Mat3()
	{
		Matrix3x3 m;
		for (Vector3D& row : m.rows)
			row = Vec3();
		return m;
	}

	Matrix4x4	Mat4()
	{
		Matrix4x4 m;
		for (Vector4D& row : m.rows)
			row = Vec4();
		return m;
	}

	// unit quaternion without trigonometry: the C runtimes differ in sin and cos
	Quaternion	Quat()
	{
		Quaternion q(Vec4(1.0f));
		q.normalize();
		return q;
	}

	// AABB with min <= max
	BoundingBox	Box(float range = 10.0f, float maxSize = 4.0f)
	{
		const Vector3D mins = Vec3(range);
		Vector3D size;
		size.x = Float(0.0f, maxSize);
		size.y = Float(0.0f, maxSize);
		size.z = Float(0.0f, maxSize);
		return BoundingBox(mins, mins + size);
	}

private:
	CUniformRandomStream	m_rnd;
};

// collects the bits of results: an optimization must keep every bit, replays depend on them
class MathGoldenHash
{
public:
	void	Put(const float v) { m_bits.append(*reinterpret_cast<const uint32*>(&v)); }
	void	Put(const bool v) { m_bits.append(v ? 1u : 0u); }
	void	Put(const Vector2D& v) { Put(v.x); Put(v.y); }
	void	Put(const Vector3D& v) { Put(v.x); Put(v.y); Put(v.z); }
	void	Put(const Vector4D& v) { Put(v.x); Put(v.y); Put(v.z); Put(v.w); }
	void	Put(const Quaternion& q) { Put(q.x); Put(q.y); Put(q.z); Put(q.w); }
	void	Put(const Plane& p) { Put(p.normal); Put(p.offset); }
	void	Put(const BoundingBox& b) { Put(b.minPoint); Put(b.maxPoint); }
	void	Put(const Matrix3x3& m) { Put(m.rows[0]); Put(m.rows[1]); Put(m.rows[2]); }
	void	Put(const Matrix4x4& m) { Put(m.rows[0]); Put(m.rows[1]); Put(m.rows[2]); Put(m.rows[3]); }

	uint32	Hash() const { return CRC32_BlockChecksum(m_bits.ptr(), m_bits.numElem() * sizeof(m_bits[0])); }

private:
	Array<uint32>	m_bits{ PP_SL };
};
