//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Effect renderer
//////////////////////////////////////////////////////////////////////////////////

#pragma once

class CParticleBatch;
using PFXAtlasRef = int;

class IEffect
{
public:
	virtual ~IEffect() = default;

	// Draws effect. required for overriding
	virtual bool	DrawEffect(float dTime) = 0;
	virtual void	Release() { delete this; }

	void			SetSortOrigin(const maVec3 &origin);
	const maVec3& GetOrigin() const { return m_origin; }

	float			GetLifetimePercent() const	{ return m_lifeTime * m_lifeTimeRcp; }
	float			GetDistanceToCamera() const	{ return m_distToView; }

protected:
	void			InternalInit(const maVec3& origin, float lifetime, PFXAtlasRef atlasRef);

	maVec3		m_origin{ vec3_zero };
	PFXAtlasRef		m_atlasRef;

	float			m_lifeTimeRcp{ 0.0f };
	float			m_lifeTime{ 0.0f };
	float			m_distToView{ 0.0f };
};

//-------------------------------------------------------------------------------------
// Effect Renderer class
// Used to render variuos effects, programmer can define own rendering algorithm
//-------------------------------------------------------------------------------------

class CEffectRenderer
{
	friend class IEffect;
public:
	CEffectRenderer();

	void		AddEffect(IEffect* pEffect);
	void		DrawEffects(float dt);

	void		RemoveAllEffects();

	void		SetViewSortPosition(const maVec3& origin);
	maVec3	GetViewSortPosition() const;

private:
	Array<IEffect*>	m_effectList{ PP_SL };
	maVec3		m_viewPos{ vec3_zero };
};

extern CStaticAutoPtr<CEffectRenderer> g_effectRenderer;
