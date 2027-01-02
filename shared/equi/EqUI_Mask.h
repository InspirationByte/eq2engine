//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: EGUI image mask
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "EqUI_Image.h"

class ITexture;
using ITexturePtr = CRefPtr<ITexture>;

namespace equi
{
// eq mask class
class Mask : public IUIControl
{
public:
	EQUI_CLASS(Mask, IUIControl)

	Mask();
	virtual ~Mask();

	void				Parse(const KVSection& sec) override;
	void				DrawSelf(const maIntRect& rect, IGPURenderPassRecorder* rendPassRecorder) override;
	void				RenderChilds(int depth, RenderContextAbstract& context) override;

	// UV rectangle
	maRect			GetUVRegion() const;
	void				SetUVRegion(const maRect& rect);

private:
	void				InitMask(const char* fileName);

	maIntRect		m_renderRect;
	ITexturePtr			m_maskedChilds;
	IMaterialPtr		m_maskMaterial;
	maRect			m_uvRegion;
	ColorRGBA			m_color{ color_white };
};

};
