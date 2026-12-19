//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: View parameters.
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "math/Utility.h"
#include "ViewParams.h"

const float BASE_LOD_FOV	=	(1.0f / 39.0f);		// the good value

CViewParams::CViewParams() 
{
	m_vecOrigin = vec3_zero;
	m_vecAngles = vec3_zero;
	m_fFOV = 90;
}

CViewParams::CViewParams(const maVec3 &origin,const maVec3 &angles,float fFov)
{
	m_vecOrigin = origin;
	m_vecAngles = maNormalizeAngles180(angles);
	m_fFOV = fFov;
}

void CViewParams::SetOrigin(const maVec3 &origin)
{
	m_vecOrigin = origin;
}

void CViewParams::SetAngles(const maVec3 &angles)
{
	m_vecAngles = maNormalizeAngles180(angles);
}

void CViewParams::SetFOV(float fFov)
{
	m_fFOV = fFov;
}

void CViewParams::SetZNear(float fNear)
{
	m_fZNear = fNear;
}

const maVec3& CViewParams::GetOrigin() const
{
	return m_vecOrigin;
}

const maVec3& CViewParams::GetAngles() const
{
	return m_vecAngles;
}

float CViewParams::GetFOV() const
{
	return m_fFOV;
}

float CViewParams::GetZNear() const
{
	return m_fZNear;
}

float CViewParams::GetLodScale() const
{
	return maMin(1.0f, m_fFOV * BASE_LOD_FOV);
}

float CViewParams::GetLODScaledDistFrom( const maVec3& position ) const
{
	return maDistance(position, m_vecOrigin) * GetLodScale();
}

void CViewParams::GetMatrices(maMat4& proj, maMat4& view, float width, float height, float zNear, float zFar, bool orthographic) const
{
	maVec3 vRadianRotation = maDeg2Rad(m_vecAngles);

	if(orthographic)
		proj = maOrthoMatrixR(width*-m_fFOV, width*m_fFOV, height*-m_fFOV, height*m_fFOV, zNear, zFar);
	else
		proj = maPerspectiveMatrixY(maDeg2Rad(m_fFOV), width, height, zNear, zFar);

	view = maRotateZXY4(-vRadianRotation.x,-vRadianRotation.y,-vRadianRotation.z);

	view.translate(-m_vecOrigin);
}

void CViewParams::GetMatricesOrtho(maMat4& proj, maMat4& view, maRect rect, float zNear, float zFar) const
{
	maVec3 vRadianRotation = maDeg2Rad(m_vecAngles);

	proj = maOrthoMatrixR(rect.leftTop.x, rect.rightBottom.x, rect.leftTop.y, rect.rightBottom.y , zNear, zFar);

	view = maRotateZXY4(-vRadianRotation.x,-vRadianRotation.y,-vRadianRotation.z);

	view.translate(-m_vecOrigin);
}

void CViewParams::Interpolate(const CViewParams& from, const CViewParams& to, float factor, CViewParams& out)
{
	const maVec3 anglesA = from.GetAngles();
	const maVec3 anglesB = to.GetAngles();
	const maVec3 vRadianRotationA = maDeg2Rad(anglesA);
	const maVec3 vRadianRotationB = maDeg2Rad(anglesB);

	maQuat qA = maRotateXYZ(vRadianRotationA.x, vRadianRotationA.y, vRadianRotationA.z);
	maQuat qB = maRotateXYZ(vRadianRotationB.x, vRadianRotationB.y, vRadianRotationB.z);
	qA.normalize();
	qB.normalize();
	maQuat qR = maSlerp(qA, qB, factor);
	qR.normalize();

	maVec3 qRotationEulers = maQuaternionToEulers(qR, QuatRot_yzx);
	qRotationEulers = maVec3(qRotationEulers.x, qRotationEulers.z, qRotationEulers.y);

	out.SetOrigin(maLerp(from.GetOrigin(), to.GetOrigin(), factor));
	out.SetAngles(maRad2Deg(qRotationEulers));
	out.SetFOV(maLerp(from.GetFOV(), to.GetFOV(), factor));
}