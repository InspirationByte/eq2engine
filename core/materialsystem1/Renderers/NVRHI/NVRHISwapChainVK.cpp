//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2024
//////////////////////////////////////////////////////////////////////////////////
// Description: NVRHI window surface swap chain
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ConVar.h"

#include "NVRHIBackend.h"
#include "NVRHISwapChainVK.h"
#include "NVRHILibraryVK.h"
#include "NVRHIRenderAPI.h"
#include "NVRHIRenderDefs.h"

DECLARE_CVAR_F(vulkan_fastSync);

constexpr int TOGGLE_BIT = 0x80000000;

CNVRHISwapChainVK::CNVRHISwapChainVK(const RenderWindowInfo& windowInfo, ITexturePtr swapChainTexture)
	: m_winInfo(windowInfo)
{
	m_textureRef = CRefPtr<CNVRHITexture>(static_cast<CNVRHITexture*>(swapChainTexture.Ptr()));
	auto rhiDefaultTexViewDesc = nvrhi::TextureSubresourceSet()
		.setNumMipLevels(nvrhi::TextureSubresourceSet::AllMipLevels)
		.setNumArraySlices(nvrhi::TextureSubresourceSet::AllArraySlices);
	m_textureRef->m_rhiViews.append(rhiDefaultTexViewDesc);
	m_textureRef->m_format = FORMAT_RGBA8;

	m_swapChainDimensions.x = 800;
	m_swapChainDimensions.y = 600;

	if (m_swapChainFormat == nvrhi::Format::SRGBA8_UNORM)
	{
		m_swapChainFormat = nvrhi::Format::SBGRA8_UNORM;
		m_textureRef->m_format = MakeTexFormat(FORMAT_RGBA8, TEXFORMAT_FLAG_SWAP_RB | TEXFORMAT_FLAG_SRGB);
	}
	else if (m_swapChainFormat == nvrhi::Format::RGBA8_UNORM)
	{
		m_swapChainFormat = nvrhi::Format::BGRA8_UNORM;
		m_textureRef->m_format = MakeTexFormat(FORMAT_RGBA8, TEXFORMAT_FLAG_SWAP_RB);
	}
}

CNVRHISwapChainVK::~CNVRHISwapChainVK()
{
	vk::Device vkDevice = CNVRHIRenderLibVK::Instance->m_vkDevice;
	vk::Instance vkInstance = CNVRHIRenderLibVK::Instance->m_vkInstance;

	// the swapchain must be destroyed before the surface it was created from
	if (m_vkSwapChain)
	{
		vkDevice.waitIdle();
		vkDevice.destroySwapchainKHR(m_vkSwapChain);
		m_vkSwapChain = nullptr;
	}

	for(vk::Semaphore& vkImgSemaphore : m_vkPresentSemaphores)
		vkDevice.destroySemaphore(vkImgSemaphore);
	m_vkPresentSemaphores.clear();

	for(vk::Semaphore& vkImgSemaphore : m_vkAcquireSemaphores)
		vkDevice.destroySemaphore(vkImgSemaphore);
	m_vkAcquireSemaphores.clear();
	m_vkCurrentPresentSemaphore = vk::Semaphore{};

	if (m_vkWindowSurface)
	{
		vkInstance.destroySurfaceKHR(m_vkWindowSurface);
		m_vkWindowSurface = nullptr;
	}
}

void* CNVRHISwapChainVK::GetWindow() const
{
	return m_winInfo.get(RenderWindowInfo::WINDOW);
}

ITexturePtr CNVRHISwapChainVK::GetBackbuffer() const
{
	return ITexturePtr(m_textureRef);
}

void CNVRHISwapChainVK::UpdateBackbufferView()
{
	nvrhi::vulkan::DeviceHandle nvrhiDevice = CNVRHIRenderLibVK::Instance->m_nvrhiDevice;

	vk::Device vkDevice = CNVRHIRenderLibVK::Instance->m_vkDevice;

	// rotate the acquire semaphore: it stays signaled until the next graphics queue submit consumes it
	vk::Semaphore& vkAcquireSemaphore = m_vkAcquireSemaphores[m_vkAcquireSemaphoreIndex];
	m_vkAcquireSemaphoreIndex = (m_vkAcquireSemaphoreIndex + 1) % m_vkAcquireSemaphores.numElem();

	const vk::Result res = vkDevice.acquireNextImageKHR(m_vkSwapChain,
		std::numeric_limits<uint64_t>::max(),
		vkAcquireSemaphore,
		vk::Fence(),
		&m_swapChainBufferIndex);

	// consume the acquire semaphore on the next graphics queue submit even if this frame is skipped
	nvrhiDevice->queueWaitForSemaphore(nvrhi::CommandQueue::Graphics, vkAcquireSemaphore, 0);

	// not sure if this is fine
	if (res != vk::Result::eNotReady)
	{
		ASSERT_MSG(res == vk::Result::eSuccess || res == vk::Result::eSuboptimalKHR, "Aquire Next Image failure (%d)", res);

		if (!m_rhiSwapChainTextures.inRange(m_swapChainBufferIndex))
		{
			m_textureRef->m_rhiTexture = nullptr;
			return;
		}
		m_textureRef->m_rhiTexture = m_rhiSwapChainTextures[m_swapChainBufferIndex];
	}

	// the semaphore is selected by the acquired image index, so it cannot be reused
	// while the presented image has not been re-acquired
	m_vkCurrentPresentSemaphore = m_vkPresentSemaphores[m_swapChainBufferIndex];
	nvrhiDevice->queueSignalSemaphore(nvrhi::CommandQueue::Graphics, m_vkCurrentPresentSemaphore, 0);
}

void CNVRHISwapChainVK::GetBackbufferSize(int& wide, int& tall) const
{
	wide = m_swapChainDimensions.x;
	tall = m_swapChainDimensions.y;
}

void CNVRHISwapChainVK::SetVSync(bool enable)
{
	if ((m_vSync > 0) != enable)
		m_vSync = TOGGLE_BIT | (int)enable;
}

bool CNVRHISwapChainVK::UpdateResize()
{
	if ((m_vSync & TOGGLE_BIT) == 0 && m_textureRef->GetWidth() == m_swapChainDimensions.x && m_textureRef->GetHeight() == m_swapChainDimensions.y)
		return true;

	m_vSync &= ~TOGGLE_BIT;

	m_textureRef->SetDimensions(m_swapChainDimensions.x, m_swapChainDimensions.y);

	vk::Device vkDevice = CNVRHIRenderLibVK::Instance->m_vkDevice;
	vk::PhysicalDevice vkPhysicalDevice = CNVRHIRenderLibVK::Instance->m_vkPhysicalDevice;

	// Make sure all frame is finished
	nvrhi::DeviceHandle nvrhiDevice = CNVRHIRenderLibVK::Instance->m_nvrhiDevice;
	nvrhiDevice->waitForIdle();

	CNVRHIRenderAPI::Instance.ReleaseCachedFramebuffers();
	nvrhiDevice->runGarbageCollection();

	const bool enablePModeMailbox = CNVRHIRenderLibVK::Instance->m_enablePModeMailbox;
	const bool enablePModeImmediate = CNVRHIRenderLibVK::Instance->m_enablePModeImmediate;
	const bool enablePModeFifoRelaxed = CNVRHIRenderLibVK::Instance->m_enablePModeFifoRelaxed;

	vk::SurfaceFormatKHR vkSurfaceFormat =
	{
		vk::Format(nvrhi::vulkan::convertFormat(m_swapChainFormat)),
		vk::ColorSpaceKHR::eSrgbNonlinear
	};

	// Clamp swap chain extent within the range supported by the device / window surface
	auto surfaceCaps = vkPhysicalDevice.getSurfaceCapabilitiesKHR(m_vkWindowSurface);
	const int backBufferWidth = maClamp(m_swapChainDimensions.x, surfaceCaps.minImageExtent.width, surfaceCaps.maxImageExtent.width);
	const int backBufferHeight = maClamp(m_swapChainDimensions.y, surfaceCaps.minImageExtent.height, surfaceCaps.maxImageExtent.height);

	// set up Vulkan present mode based on vsync setting and available surface features
	vk::PresentModeKHR presentMode;
	switch (m_vSync)
	{
	case 0:
		presentMode = enablePModeMailbox && vulkan_fastSync.GetBool() ? vk::PresentModeKHR::eMailbox :
					 (enablePModeImmediate ? vk::PresentModeKHR::eImmediate : vk::PresentModeKHR::eFifo);
		break;
	case 1:
		presentMode = enablePModeFifoRelaxed ? vk::PresentModeKHR::eFifoRelaxed : vk::PresentModeKHR::eFifo;
		break;
	case 2:
	default:
		presentMode = vk::PresentModeKHR::eFifo;	// eFifo always supported according to Vulkan spec
	}

	FixedArray<uint32_t, 4> queues;
	queues.addUnique(CNVRHIRenderLibVK::Instance->m_vkGraphicsQueueFamily);
	queues.addUnique(CNVRHIRenderLibVK::Instance->m_vkPresentQueueFamily);

	const bool enableSwapChainSharing = queues.numElem() > 1;

	const vk::SwapchainKHR vkOldSwapChain = m_vkSwapChain;

	auto desc = vk::SwapchainCreateInfoKHR()
		.setSurface(m_vkWindowSurface)
		.setMinImageCount(CNVRHIRenderLibVK::Instance->m_swapChainBufferCount)
		.setImageFormat(vkSurfaceFormat.format)
		.setImageColorSpace(vkSurfaceFormat.colorSpace)
		.setImageExtent(vk::Extent2D(backBufferWidth, backBufferHeight))
		.setImageArrayLayers(1)
		.setImageUsage(vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled)
		.setImageSharingMode(enableSwapChainSharing ? vk::SharingMode::eConcurrent : vk::SharingMode::eExclusive)
		.setQueueFamilyIndexCount(enableSwapChainSharing ? queues.numElem() : 0)
		.setPQueueFamilyIndices(enableSwapChainSharing ? queues.ptr() : nullptr)
		.setPreTransform(vk::SurfaceTransformFlagBitsKHR::eIdentity)
		.setCompositeAlpha(vk::CompositeAlphaFlagBitsKHR::eOpaque)
		.setPresentMode(presentMode)
		.setClipped(true)
		.setOldSwapchain(vkOldSwapChain);

	m_rhiSwapChainTextures.clear();
	m_vkSwapChainBuffers.clear();

	for (vk::Semaphore& vkImgSemaphore : m_vkPresentSemaphores)
		vkDevice.destroySemaphore(vkImgSemaphore);
	m_vkPresentSemaphores.clear();

	for (vk::Semaphore& vkImgSemaphore : m_vkAcquireSemaphores)
		vkDevice.destroySemaphore(vkImgSemaphore);
	m_vkAcquireSemaphores.clear();
	m_vkCurrentPresentSemaphore = vk::Semaphore{};
	m_vkAcquireSemaphoreIndex = 0;
	m_swapChainBufferIndex = 0;

	const vk::Result res = vkDevice.createSwapchainKHR(&desc, nullptr, &m_vkSwapChain);
	if (res != vk::Result::eSuccess)
	{
		MsgError("Failed to create a Vulkan swap chain, error code = %s", nvrhi::vulkan::resultToString((VkResult)res));
		return false;
	}

	// retrieve swap chain images
	auto images = vkDevice.getSwapchainImagesKHR(m_vkSwapChain);
	for (auto image : images)
	{
		nvrhi::TextureDesc textureDesc;
		textureDesc.width = backBufferWidth;
		textureDesc.height = backBufferHeight;
		textureDesc.format = m_swapChainFormat;
		textureDesc.debugName = m_textureRef->GetName();
		textureDesc.isRenderTarget = true;
		textureDesc.isUAV = false;
		textureDesc.initialState = nvrhi::ResourceStates::Present;
		textureDesc.keepInitialState = true;

		nvrhi::TextureHandle rhiHandle = nvrhiDevice->createHandleForNativeTexture(nvrhi::ObjectTypes::VK_Image, nvrhi::Object(image), textureDesc);
		m_rhiSwapChainTextures.append(rhiHandle);
		m_vkSwapChainBuffers.append(image);

		// Give each swapchain image its own semaphore in case of overlap (e.g.MoltenVK async queue submit)
		m_vkPresentSemaphores.append(vkDevice.createSemaphore(vk::SemaphoreCreateInfo()));
		m_vkAcquireSemaphores.append(vkDevice.createSemaphore(vk::SemaphoreCreateInfo()));
	}

	// the old swapchain was retired by the new one and must be destroyed
	if (vkOldSwapChain)
		vkDevice.destroySwapchainKHR(vkOldSwapChain);

	m_textureRef->m_rhiTexture = nullptr;

	return true;
}

bool CNVRHISwapChainVK::SetBackbufferSize(int wide, int tall)
{
	m_swapChainDimensions.x = wide;
	m_swapChainDimensions.y = tall;
	return true;
}

bool CNVRHISwapChainVK::SwapBuffers()
{
	CNVRHIRenderLibVK* renderLib = CNVRHIRenderLibVK::Instance;

	// the per-image semaphore is signaled by the FIRST Graphics submission of the frame
	// (BeginFrame registers the signal), while the actual rendering is submitted later;
	// additionally wait for the frame-present semaphore, which the render library signals
	// with an empty submission at the end of the frame, or the last drawn passes
	// (console, HUD) race the presentation
	vk::Semaphore vkWaitSemaphores[2] = { m_vkCurrentPresentSemaphore, renderLib->m_framePresentSemaphore };

	vk::PresentInfoKHR info = vk::PresentInfoKHR()
		.setWaitSemaphoreCount(2)
		.setPWaitSemaphores(vkWaitSemaphores)
		.setSwapchainCount(1)
		.setPSwapchains(&m_vkSwapChain)
		.setPImageIndices(&m_swapChainBufferIndex);

	const vk::Result res = renderLib->m_vkPresentQueue.presentKHR(&info);
	ASSERT_MSG(res == vk::Result::eSuccess || res == vk::Result::eErrorOutOfDateKHR || res == vk::Result::eSuboptimalKHR, "Present failure");

	// no semaphore rotation here: m_vkCurrentPresentSemaphore is selected
	// by the acquired image index in UpdateBackbufferView

	return true;
}