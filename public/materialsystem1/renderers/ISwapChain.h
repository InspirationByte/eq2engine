//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2014
//////////////////////////////////////////////////////////////////////////////////
// Description: Renderer swapchain for using to draw in multiple windows
//////////////////////////////////////////////////////////////////////////////////

#pragma once

struct RenderWindowInfo;

class ITexture;
using ITexturePtr = CRefPtr<ITexture>;

class ISwapChain
	: public RefCountedObject<ISwapChain, RefCountDefaultPolicy, RefCountedUnsafe>
{
public:
	virtual ~ISwapChain() = default;

	// interval is a number of screen refreshes per frame, 0 - no vertical sync
	virtual void		SetVSync(int interval) = 0;

	virtual void*		GetWindow()  const = 0;
	virtual ITexturePtr	GetBackbuffer() const = 0;

	virtual void		GetBackbufferSize(int& wide, int& tall) const = 0;
	virtual bool		SetBackbufferSize(int wide, int tall) = 0;
};

using ISwapChainPtr = CRefPtr<ISwapChain>;