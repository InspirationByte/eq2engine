//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2023
//////////////////////////////////////////////////////////////////////////////////
// Description: Spline functions
//////////////////////////////////////////////////////////////////////////////////

#pragma once

// Catmull-Rom spline, based on http://iquilezles.org/www/articles/minispline/minispline.htm
// key format (for DIM == 1) is [t0,x0, t1,x1 ...]
// key format (for DIM == 2) is [t0,x0,y0, t1,x1,y1 ...]
// key format (for DIM == 3) is [t0,x0,y0,z0, t1,x1,y1,z1 ...]
template<int DIM>
void maSpline(const float* key, int num, float t, float* v)
{
	static float coefs[16] = {
		-1.0f, 2.0f,-1.0f, 0.0f,
		 3.0f,-5.0f, 0.0f, 2.0f,
		-3.0f, 4.0f, 1.0f, 0.0f,
		 1.0f,-1.0f, 0.0f, 0.0f
	};

	const int size = DIM + 1;

	const float tmin = key[0];
	const float tmax = key[(num - 1) * size];

	t = maClamp(t, tmin, tmax);

	// find key
	int k = 0;
	while (key[k * size] < t)
		++k;

	if (!k)
		++k;

	const float key0 = key[(k - 1) * size];
	const float key1 = key[k * size];

	// interpolant
	const float h = (t - key0) / (key1 - key0);

	// init result
	for (int i = 0; i < DIM; i++)
		v[i] = 0.0f;

	// add basis functions
	for (int i = 0; i < 4; ++i)
	{
		const float* co = &coefs[4 * i];
		const float b = 0.5f * (((co[0] * h + co[1]) * h + co[2]) * h + co[3]);

		const int kn = maClamp(k + i - 2, 0, num - 1);
		for (int j = 0; j < DIM; j++)
			v[j] += b * key[kn * size + j + 1];
	}
}

enum ESplineTangent : int
{
	TANGENT_BEFORE,
	TANGENT_AFTER,
	TANGENT_COUNT,
};

class CSpline3D
{
public:
	struct Point
	{
		//Quaternion	rotation;
		maVec3	position{ vec3_zero };
		maVec3	tangents[TANGENT_COUNT]{ -vec3_forward, vec3_forward };
		float		time{ -1.0f };

		const maVec3& GetTangentBefore() const { return tangents[TANGENT_BEFORE]; }
		void			SetTangentBefore(const maVec3& tangent) { tangents[TANGENT_BEFORE] = tangent; }

		const maVec3& GetTangentAfter() const { return tangents[TANGENT_AFTER]; }
		void			SetTangentAfter(const maVec3& tangent) { tangents[TANGENT_AFTER] = tangent; }
	};

	CSpline3D() = default;
	void				Clear();

	void				SetLooped(bool loop) { m_loop = loop; }
	bool				IsLooped() const { return m_loop; }

	float				GetDuration() const { return m_duration; }
	void				SetDuration(float duration) { m_duration = duration; }
	float				GetLength() const { return m_distances.numElem() ? m_distances.back().y : 0.0f; }

	// raw points
	ArrayCRef<Point>	GetPoints() const { return m_points; }

	int					GetPointsCount() const { return m_points.numElem(); }
	const Point&		GetPoint(int idx) const { return m_points[idx]; }
	float				GetPointTime(int idx) const { return m_points[idx].time; }
	float				GetPointDistance(int idx) const { return m_distances[idx * m_stepsPerSegment].y; }
	const maVec3&		GetTangent(int idx, ESplineTangent tangentId) const { return m_points[idx].tangents[tangentId]; }

	// spline samplers
	maVec3			GetPositionAtTime(float time) const;
	maVec3			GetTangentAtTime(float time) const;
	float				GetDistanceAtTime(float time) const;
	float				GetTimeAtDistance(float time) const;

	// distance utils
	void				UpdateDistances();
	maVec3			GetPositionAtDistance(float dist) const;
	maVec3			GetTangentAtDistance(float dist) const;

	// segments
	float				GetSegmentLength(int segIdx) const;
	int					GetSegmentIndexByLocalTime(float time) const;
	int					GetSegmentIndexByDistance(float dist) const;

	Array<Point>		m_points{ PP_SL };
	bool				m_loop{ false };

protected:
	int					GetSegmentIndexAndLocalTime(float time, float& localTime) const;
protected:
	Array<maVec2>		m_distances{ PP_SL };
	float				m_duration{ 0.0f };
	int					m_stepsPerSegment{ 5 };
};

maVec3 maBezierCubicPoint(const maVec3& p0, const maVec3& p1, const maVec3& p2, const maVec3& p3, float t);
maVec3 maBezierCubicTangent(const maVec3& d0, const maVec3& d1, const maVec3& d2, float t);

maVec3 maSpline3DPositionAtLocalTime(ArrayCRef<CSpline3D::Point> points, int startPtIdx, float t);
maVec3 maSpline3DTangentAtLocalTime(ArrayCRef<CSpline3D::Point> points, int startPtIdx, float t);