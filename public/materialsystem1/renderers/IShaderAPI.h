//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Middle-Level rendering API (ShaderAPI)
//				For high level look for the material system (Engine)
//				Contains FFP functions and Shader (FFP overriding programs)
//////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "imaging/textureformats.h"

#include "ShaderAPI_defs.h"

#include "IGPUBuffer.h"
#include "IGPUCommandRecorder.h"
#include "IVertexFormat.h"
#include "ITexture.h"

struct KVSection;
class CImage;

// shader api initializer
struct ShaderAPIParams
{
	RenderWindowInfo	windowInfo;
	ETextureFormat		screenFormat{ FORMAT_RGB8 };		// screen back buffer format

	int					screenRefreshRateHZ{ 0 };			// refresh rate in HZ
	int					depthBits{ 24 };					// bit depth for depth/stencil
};

//---------------------------------------------------------------

struct ShaderAPIStats
{
	uint64		bufferMem{ 0 };
	uint64		textureMem{ 0 };
	uint		bindGroups{ 0 };
	uint		pipelines{ 0 };

	uint		drawCount{ 0 };
	uint		dispatchCount{ 0 };
	uint		indirectDrawCount{ 0 };
	uint		indirectDispatchCount{ 0 };
	uint		bufferUpdateCount{ 0 };
	uint		textureUpdateCount{ 0 };
};

//---------------------------------
// Pipeline layout. Used for creating bind groups and pipelines
class IGPUBindingLayout : public RefCountedObject<IGPUBindingLayout> {};
using IGPUBindingLayoutPtr = CRefPtr<IGPUBindingLayout>;

//---------------------------------
// Render pipeline. Used for rendering things
class IGPURenderPipeline : public RefCountedObject<IGPURenderPipeline> {};
using IGPURenderPipelinePtr = CRefPtr<IGPURenderPipeline>;

//---------------------------------
// Compute pipeline
class IGPUComputePipeline : public RefCountedObject<IGPUComputePipeline> {};
using IGPUComputePipelinePtr = CRefPtr<IGPUComputePipeline>;

//---------------------------------
// Bind group. References used resources needed to render (textures, uniform buffers etc)
// not used for Vertex and Index buffers.
class IGPUBindGroup : public RefCountedObject<IGPUBindGroup> {};
using IGPUBindGroupPtr = CRefPtr<IGPUBindGroup>;

//---------------------------------
// ShaderAPI interface
//
class IShaderAPI
{
public:
	virtual ~IShaderAPI() {}

	// initializes shader api.
	// Don't use this, this already called by materials->Init()
	virtual void						Init( const ShaderAPIParams &params ) = 0;

	// shutdowns shader api. Don't use this, this already called by materials->Shutdown()
	virtual void						Shutdown() = 0;

	// returns the parameters
	virtual const ShaderAPIParams&		GetParams() const = 0;

//-------------------------------------------------------------
// Renderer capabilities and information
//-------------------------------------------------------------

	virtual const ShaderAPICapabilities&	GetCaps() const = 0;

	virtual EShaderAPIType				GetShaderAPIClass() const = 0;
	virtual const char*					GetRendererName() const = 0;
	virtual void						PrintAPIInfo() const = 0;

//-------------------------------------------------------------
// Device statistics
//-------------------------------------------------------------

	virtual bool						IsDeviceActive() const = 0;
	virtual bool						IsDeviceValidationActive() const = 0;
	virtual const ShaderAPIStats&		GetStats() const = 0;

//-------------------------------------------------------------
// MT Synchronization
//-------------------------------------------------------------

	virtual void						Flush() = 0;
	// waits until all queued GPU work has been completed. Use before freeing resources
	// that can still be referenced by the queued command buffers
	virtual void						WaitForDeviceIdle() = 0;

//-------------------------------------------------------------
// Buffer management

	virtual IGPUBufferPtr				CreateBuffer(const BufferInfo& bufferInfo, int bufferUsageFlags, const char* name = nullptr) const = 0;

	// creates one buffer with data of several arrays. A view is returned for each array, it's empty for an empty array.
	// A separate buffer takes at least 64 KB of video memory, so prefer it for small data that is freed together
	void								CreateSharedBuffer(ArrayCRef<BufferInfo> bufferInfos, ArrayRef<GPUBufferView> views, int bufferUsageFlags, const char* name = nullptr) const;

	// DEPRECATED
	virtual IVertexFormatPtr			CreateVertexFormat(const char* name, ArrayCRef<VertexLayoutDesc> vertexLayout) = 0;
	virtual void						DestroyVertexFormat(IVertexFormat* pFormat) = 0;
	virtual IVertexFormat*				FindVertexFormat(const char* name) const = 0;
	virtual IVertexFormat*				FindVertexFormatById(int nameHash) const = 0;

//-------------------------------------------------------------
// Pipeline management

	virtual IGPUBindingLayoutPtr		CreateBindingLayout(const BindingLayoutDesc& layoutDesc) const = 0;
	virtual IGPURenderPipelinePtr		CreateRenderPipeline(const RenderPipelineDesc& pipelineDesc, const IGPUBindingLayout* pipelineLayout = nullptr) const = 0;
	virtual IGPUComputePipelinePtr		CreateComputePipeline(const ComputePipelineDesc& pipelineDesc, const IGPUBindingLayout* pipelineLayout = nullptr) const = 0;

	// constructs relaxed bind group using explicit user-defined pipeline layoyt
	// useful where bind group is used between different shader and stages
	virtual IGPUBindGroupPtr			CreateSharedBindGroup(const IGPUBindingLayout* pipelineLayout, const BindGroupDesc& bindGroupDesc) const = 0;
	
	// constructs bind group using render pipeline layout  defined by shader module
	virtual IGPUBindGroupPtr			CreateBindGroup(const IGPURenderPipeline* renderPipeline, const BindGroupDesc& bindGroupDesc) const = 0;
	
	// constructs bind group using compute pipeline layout defined by shader module
	virtual IGPUBindGroupPtr			CreateBindGroup(const IGPUComputePipeline* computePipeline, const BindGroupDesc& bindGroupDesc) const = 0;
//-------------------------------------------------------------
// Command management

	virtual IGPUCommandRecorderPtr		CreateCommandRecorder(const char* name = nullptr, void* userData = nullptr) const = 0;
	virtual IGPURenderPassRecorderPtr	BeginRenderPass(const RenderPassDesc& renderPassDesc, void* userData = nullptr) const = 0;
	virtual IGPUComputePassRecorderPtr	BeginComputePass(const char* name, void* userData = nullptr) const = 0;

//-------------------------------------------------------------
// Command buffer management
	
	virtual void						SubmitCommandBuffers(ArrayCRef<IGPUCommandBufferPtr> cmdBuffers) const = 0;
	virtual void						SubmitCommandBuffer(const IGPUCommandBuffer* cmdBuffer) const = 0;

	virtual Future<bool>				SubmitCommandBuffersAwaitable(ArrayCRef<IGPUCommandBufferPtr> cmdBuffers) const = 0;
	virtual Future<bool>				SubmitCommandBufferAwaitable(const IGPUCommandBuffer* cmdBuffer) const = 0;

//-------------------------------------------------------------
// Shader resource managenent

	virtual int					LoadShaderPackage(const char* filename) = 0;
	virtual int					ReloadShaderPackage(int id) = 0;
	virtual void				FreeShaderPackage(int id) = 0;
	virtual void				ClearShaderPackages() = 0;

	// loads shader modules (caches in RHI/Driver)
	virtual void				LoadShaderModules(const char* shaderName, ArrayCRef<EqString> defines, const char* entryPointName) const = 0;

//-------------------------------------------------------------
// Texture resource managenent

	// texture LOD uploading frequency
	virtual void				SetProgressiveTextureFrequency(int frames) = 0;
	virtual int					GetProgressiveTextureFrequency() const = 0;

	virtual ITexturePtr			FindOrCreateTexture(const char* pszName, bool& justCreated) = 0;
	virtual ITexturePtr			FindTexture(const char* pszName) = 0;

	virtual void				FreeTexture(ITexture* pTexture) = 0;

	// creates static texture from image (array for animated textures)
	virtual	ITexturePtr			CreateTexture(const CRefPtr<CImage> image, const SamplerStateParams& sampler, int flags = 0) = 0;
	
	// creates texture that will be render target or storage target
	virtual ITexturePtr			CreateRenderTarget(const TextureDesc& targetDesc) = 0;
	
	// resizes render target with new size (NOTE: data is not preserved)
	virtual void				ResizeRenderTarget(ITexture* renderTarget, const TextureExtent& newSize, int mipmapCount = 1, int sampleCount = 1) = 0;

//-------------------------------------------------------------
// DEPRECATED Procedural texture creation
//-------------------------------------------------------------

	// creates lockable texture
	virtual ITexturePtr			CreateProceduralTexture(const TextureDesc& texDesc, const ubyte* data = nullptr, int dataSize = 0) = 0;
};

inline void IShaderAPI::CreateSharedBuffer(ArrayCRef<BufferInfo> bufferInfos, ArrayRef<GPUBufferView> views, int bufferUsageFlags, const char* name) const
{
	ASSERT(bufferInfos.numElem() == views.numElem());

	int totalSize = 0;
	for (const BufferInfo& info : bufferInfos)
		totalSize += AlignBufferSize(info.dataSize);

	if (!totalSize)
		return;

	ubyte* data = reinterpret_cast<ubyte*>(PPAlloc(totalSize));
	defer{
		PPFree(data);
	};

	int offset = 0;
	for (const BufferInfo& info : bufferInfos)
	{
		if (info.dataSize)
			memcpy(data + offset, info.data, info.dataSize);
		offset += AlignBufferSize(info.dataSize);
	}

	IGPUBufferPtr buffer = CreateBuffer(BufferInfo(data, totalSize), bufferUsageFlags, name);

	offset = 0;
	for (int i = 0; i < bufferInfos.numElem(); ++i)
	{
		if (bufferInfos[i].dataSize)
			views[i] = GPUBufferView(buffer, offset, bufferInfos[i].dataSize);
		offset += AlignBufferSize(bufferInfos[i].dataSize);
	}
}

// it always external, declare new one in your app...
extern IShaderAPI* g_renderAPI;
