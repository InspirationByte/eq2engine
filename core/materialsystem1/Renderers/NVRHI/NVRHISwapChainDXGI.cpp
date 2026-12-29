//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2024
//////////////////////////////////////////////////////////////////////////////////
// Description: NVRHI window surface swap chain
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "NVRHIBackend.h"
#include "NVRHISwapChainDXGI.h"
#include "NVRHILibraryDXGIBase.h"
#include "NVRHIRenderAPI.h"
#include "NVRHIRenderDefs.h"
#include <nvrhi/d3d12.h>

// Triple buffering for NVRHI with command queue event query sync method
static constexpr int DXGI_SWAP_CHAIN_BUFFERS = 3;

// limit of IDXGISwapChain::Present
static constexpr int DXGI_MAX_SYNC_INTERVAL = 4;

//DECLARE_CVAR_E(dxgi_maxFrameLatency);

CNVRHISwapChainDXGI::CNVRHISwapChainDXGI(const RenderWindowInfo& windowInfo, ITexturePtr swapChainTexture)
	: m_winInfo(windowInfo)
{
	m_textureRef = CRefPtr<CNVRHITexture>(static_cast<CNVRHITexture*>(swapChainTexture.Ptr()));
	auto rhiDefaultTexViewDesc = nvrhi::TextureSubresourceSet()
		.setNumMipLevels(nvrhi::TextureSubresourceSet::AllMipLevels)
		.setNumArraySlices(nvrhi::TextureSubresourceSet::AllArraySlices);
	m_textureRef->m_rhiViews.append(rhiDefaultTexViewDesc);
	m_textureRef->m_format = FORMAT_RGBA8;

	m_dxgiSwapChainDesc = {};
	m_dxgiSwapChainDesc.Width = 800;
	m_dxgiSwapChainDesc.Height = 600;
	m_dxgiSwapChainDesc.SampleDesc.Count = 1;	// TODO
	m_dxgiSwapChainDesc.SampleDesc.Quality = 0; // TODO
	m_dxgiSwapChainDesc.BufferUsage = DXGI_USAGE_SHADER_INPUT | DXGI_USAGE_RENDER_TARGET_OUTPUT;
	m_dxgiSwapChainDesc.BufferCount = DXGI_SWAP_CHAIN_BUFFERS;
	m_dxgiSwapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	m_dxgiSwapChainDesc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;

	if (CNVRHIRenderLibDXGIBase::Instance->m_dxgiTearingSupported)
		m_dxgiSwapChainDesc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;

	switch (m_swapChainFormat)
	{
	case nvrhi::Format::SRGBA8_UNORM:
		m_dxgiSwapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		m_textureRef->m_format = MakeTexFormat(FORMAT_RGBA8, TEXFORMAT_FLAG_SRGB);
		break;
	case nvrhi::Format::SBGRA8_UNORM:
		m_dxgiSwapChainDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		m_textureRef->m_format = MakeTexFormat(FORMAT_RGBA8, TEXFORMAT_FLAG_SWAP_RB | TEXFORMAT_FLAG_SRGB);
		break;
	default:
		m_dxgiSwapChainDesc.Format = nvrhi::d3d12::convertFormat(m_swapChainFormat);
		break;
	}
	//m_dxgiSwapChainDesc.Flags = (dxgi_maxFrameLatency.GetInt() > 0 ? DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT : 0);
}

void* CNVRHISwapChainDXGI::GetWindow() const
{
	return m_winInfo.get(RenderWindowInfo::WINDOW);
}

ITexturePtr CNVRHISwapChainDXGI::GetBackbuffer() const
{
	return ITexturePtr(m_textureRef);
}

void CNVRHISwapChainDXGI::UpdateBackbufferView() const
{
	m_textureRef->m_rhiTexture = m_rhiSwapChainTextures[m_dxgiSwapChain->GetCurrentBackBufferIndex()];
}

void CNVRHISwapChainDXGI::GetBackbufferSize(int& wide, int& tall) const
{	 
	wide = m_dxgiSwapChainDesc.Width;
	tall = m_dxgiSwapChainDesc.Height;
}

void CNVRHISwapChainDXGI::SetVSync(int interval)
{
	m_vSync = maMin(interval, DXGI_MAX_SYNC_INTERVAL);
}

bool CNVRHISwapChainDXGI::UpdateResize()
{
	if (m_textureRef->GetWidth() == m_dxgiSwapChainDesc.Width && m_textureRef->GetHeight() == m_dxgiSwapChainDesc.Height)
		return true;

	// Make sure all frame is finished
	nvrhi::DeviceHandle nvrhiDevice = CNVRHIRenderLibDXGIBase::Instance->m_nvrhiDevice;
	CNVRHIRenderLibDXGIBase::Instance->WaitForGpuIdle();

	CNVRHIRenderAPI::Instance.ReleaseCachedFramebuffers();

	// release render targets
	m_d3d12SwapChainBuffers.clear();
	m_rhiSwapChainTextures.clear();
	m_textureRef->m_rhiTexture = nullptr;

	// release the remaining nvrhi references before the buffers are recreated
	nvrhiDevice->runGarbageCollection();

	const HRESULT hr = m_dxgiSwapChain->ResizeBuffers(
		m_dxgiSwapChainDesc.BufferCount,
		m_dxgiSwapChainDesc.Width,
		m_dxgiSwapChainDesc.Height,
		m_dxgiSwapChainDesc.Format,
		m_dxgiSwapChainDesc.Flags);

	if (FAILED(hr))
	{
		MsgError("CNVRHISwapChainDXGI UpdateResize failed (hr=0x%08x)\n", hr);
		return false;
	}

	m_textureRef->SetDimensions(m_dxgiSwapChainDesc.Width, m_dxgiSwapChainDesc.Height);

	CNVRHIRenderLibDXGIBase::Instance->CreateSwapchainTargets(this);
	m_textureRef->m_rhiTexture = nullptr;

	return true;
}

bool CNVRHISwapChainDXGI::SetBackbufferSize(int wide, int tall)
{	 
	m_dxgiSwapChainDesc.Width = wide;
	m_dxgiSwapChainDesc.Height = tall;
	return true;
}
	 
bool CNVRHISwapChainDXGI::SwapBuffers()
{
	UINT presentFlags = 0;
	if (m_vSync == 0 && (m_dxgiSwapChainDesc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING))
		presentFlags |= DXGI_PRESENT_ALLOW_TEARING;

	m_dxgiSwapChain->Present(m_vSync, presentFlags);

	return true;
}