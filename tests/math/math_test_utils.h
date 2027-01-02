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
	maVec3	Vec3(float range = 10.0f)
	{
		maVec3 v;
		v.x = Float(-range, range);
		v.y = Float(-range, range);
		v.z = Float(-range, range);
		return v;
	}

	maVec4	Vec4(float range = 10.0f)
	{
		maVec4 v;
		v.xyz() = Vec3(range);
		v.w = Float(-range, range);
		return v;
	}

	maMat3	Mat3()
	{
		maMat3 m;
		for (maVec3& row : m.rows)
			row = Vec3();
		return m;
	}

	maMat4	Mat4()
	{
		maMat4 m;
		for (maVec4& row : m.rows)
			row = Vec4();
		return m;
	}

	// unit quaternion without trigonometry: the C runtimes differ in sin and cos
	maQuat	Quat()
	{
		maQuat q(Vec4(1.0f));
		q.normalize();
		return q;
	}

	// AABB with min <= max
	maBox	Box(float range = 10.0f, float maxSize = 4.0f)
	{
		const maVec3 mins = Vec3(range);
		maVec3 size;
		size.x = Float(0.0f, maxSize);
		size.y = Float(0.0f, maxSize);
		size.z = Float(0.0f, maxSize);
		return maBox(mins, mins + size);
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
	void	Put(const maVec2& v) { Put(v.x); Put(v.y); }
	void	Put(const maVec3& v) { Put(v.x); Put(v.y); Put(v.z); }
	void	Put(const maVec4& v) { Put(v.x); Put(v.y); Put(v.z); Put(v.w); }
	void	Put(const maQuat& q) { Put(q.x); Put(q.y); Put(q.z); Put(q.w); }
	void	Put(const maPlane& p) { Put(p.normal); Put(p.offset); }
	void	Put(const maBox& b) { Put(b.minPoint); Put(b.maxPoint); }
	void	Put(const maMat3& m) { Put(m.rows[0]); Put(m.rows[1]); Put(m.rows[2]); }
	void	Put(const maMat4& m) { Put(m.rows[0]); Put(m.rows[1]); Put(m.rows[2]); Put(m.rows[3]); }

	uint32	Hash() const { return CRC32_BlockChecksum(m_bits.ptr(), m_bits.numElem() * sizeof(m_bits[0])); }

private:
	Array<uint32>	m_bits{ PP_SL };
};
