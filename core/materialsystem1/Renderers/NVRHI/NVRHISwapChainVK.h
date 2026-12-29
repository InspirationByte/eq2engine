//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2024
//////////////////////////////////////////////////////////////////////////////////
// Description: NVRHI window surface swap chain
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include <nvrhi/vulkan.h>
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>

#include "renderers/ISwapChain.h"
#include "renderers/ShaderAPI_defs.h"
#include "NVRHITexture.h"

class CNVRHIRenderLibVK;
using nvrhi::RefCountPtr;

class CNVRHISwapChainVK : public ISwapChain
{
public:
	friend class CNVRHIRenderLibVK;

	CNVRHISwapChainVK(const RenderWindowInfo& windowInfo, ITexturePtr swapChainTexture);
	~CNVRHISwapChainVK();

	void			SetVSync(int interval);

	void*			GetWindow() const;
	ITexturePtr		GetBackbuffer() const;

	void			GetBackbufferSize(int& wide, int& tall) const;
	bool			SetBackbufferSize(int wide, int tall);

	bool			SwapBuffers();

	bool			UpdateResize();

protected:

	void			UpdateBackbufferView();

	// returns the time to show the next presented frame at, 0 when it is not known
	uint64			SchedulePresent();

	// waits until the frame before the last presented one is shown, otherwise the frames wait in the queue
	void			WaitForFrameStart() const;

	vk::SurfaceKHR				m_vkWindowSurface;
	vk::SwapchainKHR			m_vkSwapChain;

	Array<nvrhi::TextureHandle>	m_rhiSwapChainTextures{ PP_SL };
	Array<vk::Image>			m_vkSwapChainBuffers{ PP_SL };
	// one signal semaphore per swapchain image, selected by the acquired image index
	Array<vk::Semaphore>		m_vkPresentSemaphores{ PP_SL };
	// acquire semaphores are consumed by the next graphics queue submit, so they rotate
	Array<vk::Semaphore>		m_vkAcquireSemaphores{ PP_SL };
	vk::Semaphore				m_vkCurrentPresentSemaphore;

	uint						m_swapChainBufferIndex{ COM_UINT_MAX };
	uint						m_vkAcquireSemaphoreIndex{ 0 };

	nvrhi::Format				m_swapChainFormat{ nvrhi::Format::RGBA8_UNORM };
	CRefPtr<CNVRHITexture>		m_textureRef;

	RenderWindowInfo			m_winInfo;
	maIntVec2					m_swapChainDimensions{ 0 };
	int							m_vSync{ 0 };

	// VK_GOOGLE_display_timing, used when a frame is shown once per several refreshes. Times are in nanoseconds
	int							m_presentInterval{ 0 };
	uint						m_presentId{ 0 };
	uint						m_lastShownId{ 0 };
	uint64						m_lastShownTime{ 0 };
	uint64						m_frameStartTime{ 0 };
};