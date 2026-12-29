#pragma once
#include "WGPUBackend.h"
#include "renderers/IShaderAPI.h"
#include "ResourcePool.h"

struct ShaderInfo;

class CWGPUBindingLayout : public IGPUBindingLayout
{
public:
	DECLARE_RENDER_RESOURCE(CWGPUBindingLayout);

	~CWGPUBindingLayout();

	struct LayoutEntry
	{
		int					binding{ 0 };
		ETextureDimension	texDimension{ TEXDIMENSION_2D };	// sampled textures only
	};
	using BindGroupLayoutMap = Map<int, LayoutEntry>;
	FixedArray<BindGroupLayoutMap, MAX_BINDGROUPS>	m_layoutMap;
	FixedArray<WGPUBindGroupLayout, MAX_BINDGROUPS>	m_rhiBindGroupLayout;
	int						m_maxBindingIndex[MAX_BINDGROUPS]{ 0 };
	WGPUPipelineLayout		m_rhiPipelineLayout{ nullptr };
};

class CWGPURenderPipeline : public IGPURenderPipeline
{
public:
	DECLARE_RENDER_RESOURCE(CWGPURenderPipeline);

	~CWGPURenderPipeline();
	CWGPURenderPipeline();

	// TODO: name
	WGPURenderPipeline		m_rhiRenderPipeline{ nullptr };
	const ShaderInfo*		m_shaderInfo{ nullptr };
	CRefPtr<CWGPUBindingLayout>	m_bindingLayout;	// null when the layout is made from the shader
	int						m_vertexShaderModuleIdx{ -1 };
	int						m_fragmentShaderModuleIdx{ -1 };
	uint					m_pipelineId{ COM_UINT_MAX };
};

class CWGPUComputePipeline : public IGPUComputePipeline
{
public:
	DECLARE_RENDER_RESOURCE(CWGPUComputePipeline);

	~CWGPUComputePipeline();
	CWGPUComputePipeline();

	// TODO: name
	WGPUComputePipeline		m_rhiComputePipeline{ nullptr };
	const ShaderInfo*		m_shaderInfo{ nullptr };
	int						m_computeShaderModuleIdx{ -1 };
	uint					m_pipelineId{ COM_UINT_MAX };
};

class CWGPUBindGroup : public IGPUBindGroup
{
public:
	DECLARE_RENDER_RESOURCE(CWGPUBindGroup);

	~CWGPUBindGroup();
	CWGPUBindGroup();

	WGPUBindGroup		m_rhiBindGroup{ nullptr };
};

class CWGPUCommandBuffer : public IGPUCommandBuffer
{
public:
	DECLARE_RENDER_RESOURCE(CWGPUCommandBuffer);

	~CWGPUCommandBuffer();

	WGPUCommandBuffer	m_rhiCommandBuffer{ nullptr };
};

void FillWGPUBlendComponent(const BlendStateParams& blendParams, WGPUBlendComponent& rhiBlendComponent);
void FillWGPURenderPassDescriptor(const RenderPassDesc& renderPassDesc, WGPURenderPassDescriptor& rhiRenderPassDesc, FixedArray<WGPURenderPassColorAttachment, MAX_RENDERTARGETS>& rhiColorAttachmentList, WGPURenderPassDepthStencilAttachment& rhiDepthStencilAttachment);

void FillWGPUBindGroupEntriesByLayoutMap(const BindGroupDesc& bindGroupDesc, const CWGPUBindingLayout::BindGroupLayoutMap& groupLayoutMap, int maxBindingIndex, Array<WGPUBindGroupEntry>& rhiBindGroupEntryList);
void FillWGPUBindGroupEntries(const BindGroupDesc& bindGroupDesc, const ShaderInfo& shaderInfo, const CWGPUBindingLayout* bindingLayout, ArrayCRef<int> shaderModuleIdxs, Array<WGPUBindGroupEntry>& rhiBindGroupEntryList);