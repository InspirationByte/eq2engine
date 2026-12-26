//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Camera settings
//////////////////////////////////////////////////////////////////////////////////

#pragma once

static constexpr const float CAMERA_DEFAULT_ZNEAR = 1.0f;
static constexpr const float CAMERA_DEFAULT_FOV = 72.0f;

class CViewParams
{
public:
	CViewParams();

	//Initializes the CViewParams. Angles and FOV in degrees
	CViewParams(const maVec3 &origin,const maVec3 &angles,float fFov);

	const maVec3&	GetOrigin() const;
	const maVec3&	GetAngles() const;
	float			GetFOV() const;
	float			GetZNear() const;

	void			SetOrigin( const maVec3 &origin );
	void			SetAngles( const maVec3 &angles );

	void			SetFOV( float fFov );
	void			SetZNear( float fNear );

	float			GetLodScale() const;
	float			GetLODScaledDistFrom(const maVec3& position ) const;

	void			GetMatrices(maMat4& proj, maMat4& view, float width, float height, float zNear, float zFar, bool orthographic = false) const;
	void			GetMatricesOrtho(maMat4& proj, maMat4& view, maRect rect, float zNear, float zFar) const;

	static void		Interpolate(const CViewParams& from, const CViewParams& to, float factor, CViewParams& out);
protected:

	maVec3		m_vecOrigin{ 0 };
	maVec3		m_vecAngles{ 0 };
	float			m_fFOV{ CAMERA_DEFAULT_FOV };
	float			m_fZNear{ CAMERA_DEFAULT_ZNEAR };
};