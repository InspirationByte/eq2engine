#pragma once
#include "renderers/IShaderAPI.h"
#include "NVRHIStates.h"
#include "NVRHITracy.h"
#include "ResourcePool.h"

class CNVRHIBuffer;

class CNVRHIRenderPassRecorder : public IGPURenderPassRecorder
{
public:
	DECLARE_RENDER_RESOURCE(CNVRHIRenderPassRecorder);

	CNVRHIRenderPassRecorder(nvrhi::ICommandList* cmdList, int cmdListIdx, void* userData);
	~CNVRHIRenderPassRecorder();

	maIntVec2				GetRenderTargetDimensions() const { return m_renderTargetDims; }
	ArrayCRef<ETextureFormat>	GetRenderTargetFormats() const { return ArrayCRef(m_renderTargetsFormat); }
	ETextureFormat			GetDepthTargetFormat() const { return m_depthTargetFormat; }

	bool					IsDepthReadOnly() const { return m_depthReadOnly; }
	bool					IsStencilReadOnly() const { return m_stencilReadOnly; }
	int						GetTargetMultiSamples() const { return m_renderTargetMSAASamples; }

	void					DbgPopGroup() const;
	void					DbgPushGroup(const char* groupLabel) const;
	void					DbgAddMarker(const char* label) const;

	void					SetPipeline(IGPURenderPipeline* pipeline);
	IGPURenderPipelinePtr	GetPipeline() const { return IGPURenderPipelinePtr(m_pipeline); }

	void					SetBindGroup(int groupIndex, IGPUBindGroup* bindGroup);
	void					SetVertexBuffer(int slot, IGPUBuffer* vertexBuffer, int64 offset = 0, int64 size = -1);
	void					SetIndexBuffer(IGPUBuffer* indexBuf, EIndexFormat indexFormat, int64 offset = 0, int64 size = -1);

	void					SetViewport(const maRect& rectangle, float minDepth, float maxDepth);
	void					SetScissorRectangle(const maIntRect& rectangle);

	void					Draw(int vertexCount, int firstVertex, int instanceCount, int firstInstance = 0);
	void					DrawIndexed(int indexCount, int firstIndex, int instanceCount, int baseVertex = 0, int firstInstance = 0);
	void					DrawIndexedIndirect(IGPUBuffer* indirectBuffer, int indirectOffset);
	void					DrawIndirect(IGPUBuffer* indirectBuffer, int indirectOffset);

	void					MultiDrawIndexedIndirect(IGPUBuffer* indirectBuffer, int indirectOffset, int maxDrawCount, IGPUBuffer* drawCountBuffer, int drawCountBufferOffset);
	void					MultiDrawIndirect(IGPUBuffer* indirectBuffer, int indirectOffset, int maxDrawCount, IGPUBuffer* drawCountBuffer, int drawCountBufferOffset);

	// TODO:

	// BeginOcclusionQuery(uint32_t queryIndex);
	// EndOcclusionQuery();

	// ExecuteBundles(size_t bundleCount, WGPURenderBundle const* bundles);
	// PixelLocalStorageBarrier();

	// SetBlendConstant(WGPUColor const* color);
	// SetStencilReference(uint32_t reference);

	void					Complete();
	IGPUCommandBufferPtr	End();
	void*					GetUserData() const { return m_userData; }
	void					InternalBeginRenderPass(const RenderPassDesc& renderPassDesc);

	void					CommitGraphicsState(nvrhi::IBuffer* indirectBuffer = nullptr, nvrhi::IBuffer* indirectCountBuffer = nullptr);
	bool					IsViewportAndScissorValid() const;

	GPUBufferView				m_rhiVertexBuffers[MAX_VERTEXSTREAM];
	CNVRHIBindGroupPtr			m_bindings[MAX_BINDGROUPS];
	GPUBufferView				m_indexBuffer;
	CNVRHIBuffer*				m_lastIndirectBuffer{ nullptr };
	CNVRHIBuffer*				m_lastDrawCountBuffer{ nullptr };
    nvrhi::FramebufferHandle	m_rhiFramebuffer;
    nvrhi::Viewport				m_rhiViewport;
	nvrhi::Rect					m_rhiScissor;
	EIndexFormat				m_indexFormat;
	nvrhi::GraphicsState		m_rhiGraphicsState;			// last committed state, holds no references

	ETextureFormat				m_renderTargetsFormat[MAX_RENDERTARGETS]{ FORMAT_NONE };
	ETextureFormat				m_depthTargetFormat{ FORMAT_NONE };
	maIntVec2					m_renderTargetDims{ 0 };
	int							m_renderTargetMSAASamples{ 1 };
	bool						m_depthReadOnly{ false };
	bool						m_stencilReadOnly{ false };

	CNVRHIRenderPipelinePtr		m_pipeline;
	nvrhi::CommandListHandle	m_rhiCommandList{ nullptr };

	EqString					m_dbgName;
	void*						m_userData{ nullptr };
	int							m_cmdListIdx{ -1 };

	CNVRHITracyGpuScope*							m_tracyPassScope{ nullptr };
	mutable FixedArray<CNVRHITracyGpuScope*, 16>	m_tracyGroupScopes;

	mutable bool				m_graphicsStateDirty{ true };
	bool						m_buffersDirty{ true };		// vertex and index buffers
	bool						m_bindingsDirty{ true };	// pipeline and bind groups

	// strides the vertex buffers were set with (D3D11, D3D12), unknown until the first draw
	uint16						m_committedVertexStrides[MAX_VERTEXSTREAM]{ 0 };
	bool						m_committedVertexStridesValid{ false };
};