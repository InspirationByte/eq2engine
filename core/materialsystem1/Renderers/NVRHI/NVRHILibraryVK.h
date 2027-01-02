/////////////////////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2024
//////////////////////////////////////////////////////////////////////////////////
// Description: NVRHI renderer
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include <nvrhi/vulkan.h>
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>

#include "../IRenderLibrary.h"
#include "../RenderWorker.h"
#include "NVRHIBackend.h"	// NVRHI_WITH_VALIDATION, it changes the size of the class
#include "NVRHISwapChainVK.h"

class CNVRHISwapChainVK;

class CNVRHIRenderLibVK
	: public IRenderLibrary
	, public RenderWorkerHandler
{
	friend class CNVRHISwapChainVK;
public:
	static CNVRHIRenderLibVK* Instance;

	CNVRHIRenderLibVK() = default;

	bool			InitCaps();
	bool			InitAPI(const ShaderAPIParams& params);
	void			ExitAPI();
	
	void			BeginFrame(ISwapChain* swapChain, int vSyncInterval);
	void			EndFrame();

	IShaderAPI*		GetRenderer() const;
	ITexturePtr		GetCurrentBackbuffer() const;

	void			SetBackbufferSize(int w, int h);
	void			SetFocused(bool inFocus) {}

	bool			SetWindowed(bool enabled);
	bool			IsWindowed() const;

	bool			CaptureScreenshot(CImage& img);

	virtual ISwapChainPtr	CreateSwapChain(const RenderWindowInfo& windowInfo);
protected:
	bool			PickPhysicalDevice();
	bool			FindQueueFamilies(vk::PhysicalDevice physicalDevice, vk::SurfaceKHR surface);
	bool			CreateDevice();

	const char*		GetAsyncThreadName() const { return "EqRenderThread"; }
	void			BeginAsyncOperation(uintptr_t threadId) {}
	void			EndAsyncOperation() {}
	bool			IsMainThread(uintptr_t threadId) const;

	struct VulkanExtensionSet
	{
		Array<EqString> instance{ PP_SL };
		Array<EqString> layers{ PP_SL };
		Array<EqString> device{ PP_SL };
	};

	// minimal set of required extensions
	VulkanExtensionSet			m_enabledExtensions;
	VulkanExtensionSet			m_optionalExtensions;

	int							m_swapChainCounter{ 0 };
	int							m_swapChainBufferCount = 0;

	CRefPtr<CNVRHISwapChainVK>	m_currentSwapChain;
	CRefPtr<CNVRHISwapChainVK>	m_defaultSwapChain;

	uint32_t					m_vkDeviceApiVersion = VK_HEADER_VERSION_COMPLETE;
	PFN_vkGetInstanceProcAddr	m_vkGetInstanceProcAddr = nullptr;
	nvrhi::vulkan::DeviceHandle	m_nvrhiDevice;
	nvrhi::EventQueryHandle		m_nvrhiFrameWaitQuery;
	// signaled by an empty submission at the end of the frame, the presentation
	// waits it so the late passes (console, HUD) don't race the present;
	// rotated per frame in flight (same scheme as the swapchain semaphores)
	VkSemaphore					m_framePresentSemaphores[4];
	uint32_t					m_framePresentSemaphoreIdx = 0;
	// the semaphore signaled for the current frame (set in EndFrame before the present)
	VkSemaphore					m_framePresentSemaphore = nullptr;
	nvrhi::CommandListHandle	m_nvrhiFramePresentCmdList;

	vk::Instance				m_vkInstance;
	vk::DebugReportCallbackEXT	m_vkDebugReportCallback;
#ifdef NVRHI_WITH_VALIDATION
	vk::ValidationFeaturesEXT	m_validationFeatures;
	vk::ValidationFeatureEnableEXT	m_syncValidationEnable{ vk::ValidationFeatureEnableEXT::eSynchronizationValidation };
	bool						m_useSyncValidation{ false };
#endif
	vk::PhysicalDevice			m_vkPhysicalDevice;
	vk::Device					m_vkDevice;
	vk::Queue					m_vkGraphicsQueue;
	vk::Queue					m_vkComputeQueue;
	vk::Queue					m_vkTransferQueue;
	vk::Queue					m_vkPresentQueue;

	uint32_t					m_vkApiVersion = VK_HEADER_VERSION_COMPLETE;

	int							m_vkGraphicsQueueFamily{ -1 };
	int							m_vkComputeQueueFamily{ -1 };
	int							m_vkTransferQueueFamily{ -1 };
	int							m_vkPresentQueueFamily{ -1 };

	bool						m_windowed{ false };
	bool						m_displayTimingEnabled{ false };
	bool						m_enablePModeMailbox{ false };
	bool						m_enablePModeImmediate{ false };
	bool						m_enablePModeFifoRelaxed{ false };
};

