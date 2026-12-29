//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2024
//////////////////////////////////////////////////////////////////////////////////
// Description: WebGPU window surface swap chain
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "renderers/ISwapChain.h"
#include "renderers/ShaderAPI_defs.h"

#include "WGPUBackend.h"
#include "WGPUTexture.h"

class CWGPURenderLib;

class CWGPUSwapChain : public ISwapChain
{
public:
	friend class CWGPURenderLib;

	~CWGPUSwapChain();
	CWGPUSwapChain(CWGPURenderLib* host, const RenderWindowInfo& windowInfo, ITexturePtr swapChainTexture);

	void			SetVSync(int interval);

	void*			GetWindow() const;
	ITexturePtr		GetBackbuffer() const;

	void			GetBackbufferSize(int& wide, int& tall) const;
	bool			SetBackbufferSize(int wide, int tall);

	bool			SwapBuffers();
	bool			UpdateResize();
	
protected:

	void			UpdateBackbufferView() const;

	CRefPtr<CWGPUTexture>	m_textureRef;

	CWGPURenderLib*		m_host{ nullptr };
	RenderWindowInfo	m_winInfo;

	WGPUSurface			m_surface{ nullptr };
	maIntVec2			m_backbufferSize{ 0 };
	int					m_vSync{ -1 };
};