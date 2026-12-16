//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Quaternion math class
//////////////////////////////////////////////////////////////////////////////////

#include "math_common.h"
#include "Quaternion.h"

#pragma warning(push)
#pragma warning(disable:4244)

Quaternion::Quaternion(const Matrix3x3 &matrix)
{

// METHOD 3

	float trace, s;

    trace = matrix(0,0) + matrix(1,1) + matrix(2,2);
    if (trace > 0.0f)
    {
        s = maSqrt(trace + 1.0f);
        w = s * 0.5f;
        s = 0.5f / s;

        x = (matrix(2,1) - matrix(1,2)) * s;
        y = (matrix(0,2) - matrix(2,0)) * s;
        z = (matrix(1,0) - matrix(0,1)) * s;
    }
    else
    {
		constexpr const float TRACE_QZERO_TOLERANCE = 0.1f;

        int biggest;
        enum { A, E, I };
        if (matrix(0,0) > matrix(1,1))
        {
            if (matrix(2,2) > matrix(0,0))
                biggest = I;
            else
                biggest = A;
        }
        else
        {
            if (matrix(2,2) > matrix(0,0))
                biggest = I;
            else
                biggest = E;
        }

        // in the unusual case the original trace fails to produce a good sqrt, try others...
        switch (biggest)
        {
        case A:
            s = maSqrt(matrix(0,0) - (matrix(1,1) + matrix(2,2)) + 1.0f);
            if (s > TRACE_QZERO_TOLERANCE)
            {
                x = s * 0.5f;
                s = 0.5f / s;
                w = (matrix(2,1) - matrix(1,2)) * s;
                y = (matrix(0,1) + matrix(1,0)) * s;
                z = (matrix(0,2) + matrix(2,0)) * s;
                break;
            }
            // I
            s = maSqrt(matrix(2,2) - (matrix(0,0) + matrix(1,1)) + 1.0f);
            if (s > TRACE_QZERO_TOLERANCE)
            {
                z = s * 0.5f;
                s = 0.5f / s;
                w = (matrix(1,0) - matrix(0,1)) * s;
                x = (matrix(2,0) + matrix(0,2)) * s;
                y = (matrix(2,1) + matrix(1,2)) * s;
                break;
            }
            // E
            s = maSqrt(matrix(1,1) - (matrix(2,2) + matrix(0,0)) + 1.0f);
            if (s > TRACE_QZERO_TOLERANCE)
            {
                y = s * 0.5f;
                s = 0.5f / s;
                w = (matrix(0,2) - matrix(2,0)) * s;
                z = (matrix(1,2) + matrix(2,1)) * s;
                x = (matrix(1,0) + matrix(0,1)) * s;
                break;
            }
            break;
        case E:
            s = maSqrt(matrix(1,1) - (matrix(2,2) + matrix(0,0)) + 1.0f);
            if (s > TRACE_QZERO_TOLERANCE)
            {
                y = s * 0.5f;
                s = 0.5f / s;
                w = (matrix(0,2) - matrix(2,0)) * s;
                z = (matrix(1,2) + matrix(2,1)) * s;
                x = (matrix(1,0) + matrix(0,1)) * s;
                break;
            }
            // I
            s = maSqrt(matrix(2,2) - (matrix(0,0) + matrix(1,1)) + 1.0f);
            if (s > TRACE_QZERO_TOLERANCE)
            {
                z = s * 0.5f;
                s = 0.5f / s;
                w = (matrix(1,0) - matrix(0,1)) * s;
                x = (matrix(2,0) + matrix(0,2)) * s;
                y = (matrix(2,1) + matrix(1,2)) * s;
                break;
            }
            // A
            s = maSqrt(matrix(0,0) - (matrix(1,1) + matrix(2,2)) + 1.0f);
            if (s > TRACE_QZERO_TOLERANCE)
            {
                x = s * 0.5f;
                s = 0.5f / s;
                w = (matrix(2,1) - matrix(1,2)) * s;
                y = (matrix(0,1) + matrix(1,0)) * s;
                z = (matrix(0,2) + matrix(2,0)) * s;
                break;
            }
            break;
        case I:
            s = maSqrt(matrix(2,2) - (matrix(0,0) + matrix(1,1)) + 1.0f);
            if (s > TRACE_QZERO_TOLERANCE)
            {
                z = s * 0.5f;
                s = 0.5f / s;
                w = (matrix(1,0) - matrix(0,1)) * s;
                x = (matrix(2,0) + matrix(0,2)) * s;
                y = (matrix(2,1) + matrix(1,2)) * s;
                break;
            }
            // A
            s = maSqrt(matrix(0,0) - (matrix(1,1) + matrix(2,2)) + 1.0f);
            if (s > TRACE_QZERO_TOLERANCE)
            {
                x = s * 0.5f;
                s = 0.5f / s;
                w = (matrix(2,1) - matrix(1,2)) * s;
                y = (matrix(0,1) + matrix(1,0)) * s;
                z = (matrix(0,2) + matrix(2,0)) * s;
                break;
            }
            // E
            s = maSqrt(matrix(1,1) - (matrix(2,2) + matrix(0,0)) + 1.0f);
            if (s > TRACE_QZERO_TOLERANCE)
            {
                y = s * 0.5f;
                s = 0.5f / s;
                w = (matrix(0,2) - matrix(2,0)) * s;
                z = (matrix(1,2) + matrix(2,1)) * s;
                x = (matrix(1,0) + matrix(0,1)) * s;
                break;
            }
            break;
        }
    }
}


Quaternion::Quaternion(const Vector4D &v)
{
	w = v.w;
	x = v.x;
	y = v.y;
	z = v.z;
}

Quaternion::Quaternion(const float a, const Vector3D& axis)
{
	double sa = maSin( static_cast<double>(a * 0.5f));

	x = axis.x * sa;
	y = axis.y * sa;
	z = axis.z * sa;

	w = maCos( a * 0.5f);
}

void Quaternion::normalize()
{
	const float slen = w * w + x * x + y * y + z * z;

	if(slen == 1.0f)
		return;

	if(slen == 0.0f)
	{
		*this = qidentity;
		return;
	}

	const float invLen = 1.0f / maSqrt(slen);

	x *= invLen;
	y *= invLen;
	z *= invLen;
	w *= invLen;
}

void Quaternion::fastNormalize()
{
	float invLen = maRsqrt(w * w + x * x + y * y + z * z);

	x *= invLen;
	y *= invLen;
	z *= invLen;
	w *= invLen;
}

bool Quaternion::isValid() const
{
	return maIsValid(*(Vector4D*)this);
}

//-------------------------------------------------

Quaternion maRotateX(float angle)
{
	Quaternion qr;

	float s, c;
	maSinCos(angle * 0.5f, &s, &c);

	qr.w = c;
	qr.x = s;
	qr.y = 0;
	qr.z = 0;
	return qr;
}

Quaternion maRotateY(float angle)
{
	Quaternion qr;

	float s, c;
	maSinCos(angle * 0.5f, &s, &c);

	qr.w = c;
	qr.x = 0;
	qr.y = s;
	qr.z = 0;
	return qr;
}

Quaternion maRotateZ(float angle)
{
	Quaternion qr;

	float s, c;
	maSinCos(angle * 0.5f, &s, &c);

	qr.w = c;
	qr.x = 0;
	qr.y = 0;
	qr.z = s;
	return qr;
}

Quaternion maRotateXY(float x, float y)
{
	Quaternion qr;
	double cx, sx, cy, sy;

	maSinCos(x * 0.5f, &sx, &cx);
	maSinCos(y * 0.5f, &sy, &cy);

	qr.x = (float)(-cy * sx);
	qr.y = (float)(cx * sy);
	qr.z = (float)(sx * sy);
	qr.w = (float)(cx * cy);

	return qr;
}

Quaternion maRotateXYZ(float x, float y, float z)
{
	Quaternion qr;
	double cx, sx, cy, sy, cz, sz;

	maSinCos(x * 0.5f, &sx, &cx);
	maSinCos(y * 0.5f, &sy, &cy);
	maSinCos(z * 0.5f, &sz, &cz);

	double cycz = cy * cz;
	double sycz = sy * cz;
	double cysz = cy * sz;
	double sysz = sy * sz;

	qr.x = (float)(sx * cycz - cx * sysz);
	qr.y = (float)(cx * sycz + sx * cysz);
	qr.z = (float)(cx * cysz - sx * sycz);
	qr.w = (float)(cx * cycz + sx * sysz);

	qr.normalize(); // FIXME: is that needed?

	return qr;
}

Quaternion maRotateZXY(float x, float y, float z)
{
	Quaternion qx, qy, qz;
	qx = maRotateX(x);
	qy = maRotateY(y);
	qz = maRotateZ(z);

	return (qz * qy) * qx;
}

Quaternion maLookAt(const Vector3D& forward, const Vector3D& up)
{
	const Vector3D& forwardVec = forward;
	const Vector3D sideVec = maNormalize(maCross(up, forwardVec));
	const Vector3D upVec = maCross(forwardVec, sideVec);

	const double z = 1 + sideVec.x + upVec.y + forwardVec.z;
	double fd = 2 * maSqrt(z);

	Quaternion result;
	if (z > F_EPS)
	{
		const double oneByFd = 1.0 / fd;

		result.w = 0.25 * fd;
		result.x = (forwardVec.y - upVec.z) * oneByFd;
		result.y = (sideVec.z - forwardVec.x) * oneByFd;
		result.z = (upVec.x - sideVec.y) * oneByFd;
	}
	else if (sideVec.x > upVec.y && sideVec.x > forwardVec.z)
	{
		fd = 2.0 * maSqrt(1.0 + sideVec.x - upVec.y - forwardVec.z);

		const double oneByFd = 1.0 / fd;
		result.w = (forwardVec.y - upVec.z) * oneByFd;
		result.x = 0.25 * fd;
		result.y = (upVec.x + sideVec.y) * oneByFd;
		result.z = (sideVec.z + forwardVec.x) * oneByFd;
	}
	else if (upVec.y > forwardVec.z)
	{
		fd = 2.0 * maSqrt(1.0 + upVec.y - sideVec.x - forwardVec.z);

		const double oneByFd = 1.0 / fd;
		result.w = (sideVec.z - forwardVec.x) * oneByFd;
		result.x = (upVec.x + sideVec.y) * oneByFd;
		result.y = 0.25 * fd;
		result.z = (forwardVec.y + upVec.z) * oneByFd;
	}
	else
	{
		fd = 2.0 * maSqrt(1.0 + forwardVec.z - sideVec.x - upVec.y);
		const double oneByFd = 1.0 / fd;
		result.w = (upVec.x - sideVec.y) * oneByFd;
		result.x = (sideVec.z + forwardVec.x) * oneByFd;
		result.y = (forwardVec.y + upVec.z) * oneByFd;
		result.z = 0.25 * fd;
	}

	return result;
}

Quaternion maSlerp(const Quaternion &x, const Quaternion &y, const float a)
{
	double cosTheta = maDot(x.asVector4D(), y.asVector4D());

	Quaternion z = y;

	// If cosTheta < 0, the interpolation will take the long way around the sphere. 
	// To fix this, one quat must be negated.
	if (cosTheta < 0)
	{
		z = -y;
		cosTheta = -cosTheta;
	}

	// also when quaternions are slightly longer than 1 (converted from half), acos is not defined for it
	if (1.0 - cosTheta < F_EPS)
	{
		// perform linear interpolation, towards the negated one too (y close to -x is the same rotation)
		Quaternion result = x * (1.0 - a) + z * a;
		result.normalize();
		return result;
	}
	else
	{
		const double theta = maAcos(cosTheta);

		// sin(theta) from cos(theta) without a sin call, theta is in (0, pi/2] here;
		// one division: its reciprocal scales both weights
		const double invSinTheta = 1.0 / maSqrt(1.0 - cosTheta * cosTheta);
		return x * (maSin((1.0 - a) * theta) * invSinTheta) + z * (maSin(a * theta) * invSinTheta);
	}
}


Quaternion maScerp(const Quaternion &q0, const Quaternion &q1, const Quaternion &q2, const Quaternion &q3, const float t)
{
	return maSlerp(maSlerp(q1, q2, t), maSlerp(q0, q3, t), 2.0 * t * (1.0 - t));
}

// inverses quaternion
Quaternion maInverse(const Quaternion& q)
{
	const float len = 1.0f / maLength(q);
	const Quaternion cq = !q; // find conjugate

	return Quaternion(cq.w * len, cq.x * len, cq.y * len, cq.z * len);
}			
// ------------------------------------------------------------------------------

static void maThreeAxisRot(float r11, float r12, float r21, float r31, float r32, float* res)
{
	res[0] = maAtan2(r31, r32);
	res[1] = maAsin(r21);
	res[2] = maAtan2(r11, r12);
}

Vector3D maQuaternionToEulers(const Quaternion& q, EQuatRotationSequence seq)
{
	
	Vector3D res;
	switch(seq)
	{
		case QuatRot_zyx:
		{
			maThreeAxisRot(2 * (q.x * q.y + q.w * q.z),
				q.w * q.w + q.x * q.x - q.y * q.y - q.z * q.z,
				-2 * (q.x * q.z - q.w * q.y),
				2 * (q.y * q.z + q.w * q.x),
				q.w * q.w - q.x * q.x - q.y * q.y + q.z * q.z, 
				res);
			break;
		}
		case QuatRot_zxy:
		{
			maThreeAxisRot(-2 * (q.x * q.y - q.w * q.z),
				q.w * q.w - q.x * q.x + q.y * q.y - q.z * q.z,
				2 * (q.y * q.z + q.w * q.x),
				-2 * (q.x * q.z - q.w * q.y),
				q.w * q.w - q.x * q.x - q.y * q.y + q.z * q.z, 
				res);

			break;
		}
		case QuatRot_yxz:
		{
			maThreeAxisRot(2 * (q.x * q.z + q.w * q.y),
					 q.w * q.w - q.x * q.x - q.y * q.y + q.z * q.z,
					-2 * (q.y * q.z - q.w * q.x),
					 2 * (q.x * q.y + q.w * q.z),
					 q.w * q.w - q.x * q.x + q.y * q.y - q.z * q.z, 
				res);
			break;
		}
		case QuatRot_yzx:
		{
			maThreeAxisRot(-2 * (q.x * q.z - q.w * q.y),
				q.w * q.w + q.x * q.x - q.y * q.y - q.z * q.z,
				2 * (q.x * q.y + q.w * q.z),
				-2 * (q.y * q.z - q.w * q.x),
				q.w * q.w - q.x * q.x + q.y * q.y - q.z * q.z,
				res);

			break;
		}
		case QuatRot_xyz:
		{
			maThreeAxisRot(-2 * (q.y * q.z - q.w * q.x),
				q.w * q.w - q.x * q.x - q.y * q.y + q.z * q.z,
				2 * (q.x * q.z + q.w * q.y),
				-2 * (q.x * q.y - q.w * q.z),
				q.w * q.w + q.x * q.x - q.y * q.y - q.z * q.z, 
				res);

			break;
		}
		case QuatRot_xzy:
		{
			maThreeAxisRot(2 * (q.y * q.z + q.w * q.x),
				q.w * q.w - q.x * q.x + q.y * q.y - q.z * q.z,
				-2 * (q.x * q.y - q.w * q.z),
				2 * (q.x * q.z + q.w * q.y),
				q.w * q.w + q.x * q.x - q.y * q.y - q.z * q.z, 
				res);
			break;
		}
		default:
		{
			res[0] = 0.0f;
			res[1] = 0.0f;
			res[2] = 0.0f;
		}
	}

	return res;
}

Vector3D maEulersXYZ(const Quaternion &q)
{
	constexpr const double Q_D_EPS = 0.000001;

	const double sqw = q.w*q.w;
	const double sqx = q.x*q.x;
	const double sqy = q.y*q.y;
	const double sqz = q.z*q.z;
	const double test = 2.0 * (q.y*q.w - q.x*q.z);

	Vector3D euler;

	if (maSimilar(test, 1.0, Q_D_EPS))
	{
		// heading = rotation about z-axis
		euler.z = (float) (-2.0*maAtan2(static_cast<double>(q.x), static_cast<double>(q.w)));
		// bank = rotation about x-axis
		euler.x = 0;
		// attitude = rotation about y-axis
		euler.y = (float) (M_PI_D * 0.5);
	}
	else if (maSimilar(test, -1.0, Q_D_EPS))
	{
		// heading = rotation about z-axis
		euler.z = (float) (2.0 * maAtan2(static_cast<double>(q.x), static_cast<double>(q.w)));
		// bank = rotation about x-axis
		euler.x = 0;
		// attitude = rotation about y-axis
		euler.y = (float) (M_PI_D * -0.5);
	}
	else
	{
		// heading = rotation about z-axis
		euler.z = (float) maAtan2(2.0 * (q.x*q.y +q.z*q.w),(sqx - sqy - sqz + sqw));
		// bank = rotation about x-axis
		euler.x = (float) maAtan2(2.0 * (q.y*q.z +q.x*q.w),(-sqx - sqy + sqz + sqw));
		// attitude = rotation about y-axis
		euler.y = (float) maAsin( maClamp(test, -1.0, 1.0) );
	}

	return euler;
}

// compares two quaternions with epsilon
bool maSimilar(const Quaternion &u, const Quaternion &v, const float eps)
{
	// FIXME: use quaternion difference
	return	maSimilar(u.x,v.x, eps) &&
			maSimilar(u.y,v.y, eps) &&
			maSimilar(u.z,v.z, eps) &&
			maSimilar(u.w,v.w, eps);
}

void maRenormalize(Quaternion& q)
{
	const float len = 1.0f - q.x*q.x - q.y*q.y - q.z*q.z;

	if ( len < F_EPS )
		q.w = 0;
	else
		q.w = -maSqrt( len );
}

void maAxisAngle(const Quaternion& q, Vector3D &axis, float &angle)
{
	const float scale = maSqrt(q.x*q.x + q.y*q.y + q.z*q.z);

	if (scale == 0.0f || q.w > 1.0f || q.w < -1.0f)
	{
		angle = 0.0f;
		axis.x = 0.0f;
		axis.y = 1.0f;
		axis.z = 0.0f;
	}
	else
	{
		const float invscale = 1.0f / scale;
		angle = 2.0f * maAcos(q.w);
		axis.x = q.x * invscale;
		axis.y = q.y * invscale;
		axis.z = q.z * invscale;
	}
}

#pragma warning(pop)