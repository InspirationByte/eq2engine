#include <nvrhi/nvrhi.h>
#include "core/core_common.h"

#include "NVRHIBackend.h"
#include "NVRHIBuffer.h"
#include "NVRHIStates.h"
#include "NVRHIRenderPassRecorder.h"
#include "NVRHIRenderDefs.h"
#include "NVRHITexture.h"
#include "NVRHIRenderAPI.h"

//-------------------------------------------

CNVRHIRenderPassRecorder::CNVRHIRenderPassRecorder(nvrhi::ICommandList* cmdList, int cmdListIdx, void* userData)
	: m_rhiCommandList(cmdList)
	, m_userData(userData)
	, m_cmdListIdx(cmdListIdx)
{
}

CNVRHIRenderPassRecorder::~CNVRHIRenderPassRecorder()
{
	NVRHITracyFlushScopes(m_rhiCommandList, m_tracyPassScope, m_tracyGroupScopes);
}

void CNVRHIRenderPassRecorder::DbgPopGroup() const
{
#ifdef RENDER_DEBUG_MARKERS
	m_rhiCommandList->endMarker();
#endif
#ifdef NVRHI_TRACY_PROFILER
	if (!m_tracyGroupScopes.isEmpty())
	{
		// end the rendering pass state before writing the end timestamp
		m_rhiCommandList->clearState();
		m_graphicsStateDirty = true;

		delete m_tracyGroupScopes.back();
		m_tracyGroupScopes.popBack();
	}
#endif
}

void CNVRHIRenderPassRecorder::DbgPushGroup(const char* groupLabel) const
{
#ifdef RENDER_DEBUG_MARKERS
	m_rhiCommandList->beginMarker(groupLabel);
#endif
#ifdef NVRHI_TRACY_PROFILER
	if (!m_tracyGroupScopes.isFull())
	{
		// end the rendering pass state before writing the begin timestamp
		m_rhiCommandList->clearState();
		m_graphicsStateDirty = true;

		m_tracyGroupScopes.append(new CNVRHITracyGpuScope(m_rhiCommandList, groupLabel));
	}
#endif
}

void CNVRHIRenderPassRecorder::DbgAddMarker(const char* label) const
{
#ifdef RENDER_DEBUG_MARKERS
	m_rhiCommandList->beginMarker(label);
	m_rhiCommandList->endMarker();
#endif
}

void CNVRHIRenderPassRecorder::CommitGraphicsState(nvrhi::IBuffer* indirectBuffer, nvrhi::IBuffer* indirectCountBuffer)
{
	if (!m_graphicsStateDirty)
		return;
	m_graphicsStateDirty = false;

	CNVRHIRenderPipeline* pipelineImpl = static_cast<CNVRHIRenderPipeline*>(m_pipeline.Ptr());
	ASSERT(pipelineImpl);

	// a draw usually changes only the buffers, so the state is kept and only the changed parts are filled
	nvrhi::GraphicsState& rhiGraphicsState = m_rhiGraphicsState;

	if (indirectBuffer && rhiGraphicsState.indirectParams != indirectBuffer)
		m_rhiCommandList->setBufferState(indirectBuffer, nvrhi::ResourceStates::IndirectArgument);

	if (indirectCountBuffer && rhiGraphicsState.indirectCountBuffer != indirectCountBuffer)
		m_rhiCommandList->setBufferState(indirectCountBuffer, nvrhi::ResourceStates::IndirectArgument);

	rhiGraphicsState
		.setIndirectParams(indirectBuffer)
		.setIndirectCountBuffer(indirectCountBuffer);

	if (m_buffersDirty)
	{
		m_buffersDirty = false;

		nvrhi::IndexBufferBinding rhiIndexBuffer;
		CNVRHIBuffer* indexBufferImpl = static_cast<CNVRHIBuffer*>(m_indexBuffer.buffer.Ptr());
		if (indexBufferImpl)
		{
			ASSERT_MSG(indexBufferImpl->GetUsageFlags() & BUFFERUSAGE_INDEX, "buffer doesn't have Index buffer usage bit");

			rhiIndexBuffer
				.setBuffer(indexBufferImpl->GetNVRHIBufferHandle())
				.setOffset(m_indexBuffer.offset)
				.setFormat(g_nvrhiIndexFormat[m_indexFormat]);
		}
		rhiGraphicsState.setIndexBuffer(rhiIndexBuffer);

		rhiGraphicsState.vertexBuffers.resize(0);
		for (int slotId = 0; slotId < MAX_VERTEXSTREAM; ++slotId)
		{
			const GPUBufferView& vertexBindings = m_rhiVertexBuffers[slotId];
			if (!vertexBindings.buffer)
				continue;

			CNVRHIBuffer* vertexBufferImpl = static_cast<CNVRHIBuffer*>(vertexBindings.buffer.Ptr());
			ASSERT_MSG(vertexBufferImpl->GetUsageFlags() & BUFFERUSAGE_VERTEX, "buffer at slot %d doesn't have Vertex buffer usage bit", slotId);

			rhiGraphicsState.addVertexBuffer(nvrhi::VertexBufferBinding()
				.setBuffer(vertexBufferImpl->GetNVRHIBufferHandle())
				.setOffset(vertexBindings.offset)
				.setSlot(slotId));
		}
	}

	if (m_bindingsDirty)
	{
		m_bindingsDirty = false;

		const int shaderModuleIdxs[] = {
			pipelineImpl->m_vertexShaderModuleIdx,
			pipelineImpl->m_fragmentShaderModuleIdx
		};

		const nvrhi::GraphicsPipelineDesc& rhiPipelineDesc = pipelineImpl->m_rhiPipelineDesc;
		auto bindingLayouts = ArrayCRef(rhiPipelineDesc.bindingLayouts.data(), rhiPipelineDesc.bindingLayouts.size());

		rhiGraphicsState.setPipeline(pipelineImpl->m_rhiRenderPipeline);
		rhiGraphicsState.bindings.resize(0);
		nvrhiFillBindingSets(*pipelineImpl->m_shaderInfo, shaderModuleIdxs, m_bindings, pipelineImpl->m_pipelineId, bindingLayouts, rhiGraphicsState.bindings);
	}

	// D3D11 and D3D12 take the vertex buffer strides from the input layout of the pipeline, but NVRHI sets
	// the vertex buffers only when the buffers change. A pipeline drawn with the buffers of a pipeline
	// with other strides would read them with the old strides (0 for a buffer the old one did not read,
	// like the GRIM impostor drawn before the model LODs of its archetype): reset the state to set them.
	if (pipelineImpl->m_vertexStridesInState)
	{
		const bool stridesChanged = !m_committedVertexStridesValid
			|| memcmp(m_committedVertexStrides, pipelineImpl->m_vertexStrides, sizeof(m_committedVertexStrides)) != 0;
		if (stridesChanged)
		{
			m_rhiCommandList->clearState();
			memcpy(m_committedVertexStrides, pipelineImpl->m_vertexStrides, sizeof(m_committedVertexStrides));
			m_committedVertexStridesValid = true;
		}
	}

	m_rhiCommandList->setGraphicsState(rhiGraphicsState);
}

void CNVRHIRenderPassRecorder::SetPipeline(IGPURenderPipeline* pipeline)
{
	if (m_pipeline == pipeline)
		return;

	m_graphicsStateDirty = true;
	m_bindingsDirty = true;
	for (int i = 0; i < MAX_BINDGROUPS; ++i)
		m_bindings[i] = nullptr;

	m_pipeline.Assign(static_cast<CNVRHIRenderPipeline*>(pipeline));
}

void CNVRHIRenderPassRecorder::SetBindGroup(int groupIndex, IGPUBindGroup* bindGroup)
{
	if (m_bindings[groupIndex] == bindGroup)
		return;

	m_graphicsStateDirty = true;
	m_bindingsDirty = true;
	m_bindings[groupIndex].Assign(static_cast<CNVRHIBindGroup*>(bindGroup));
}

void CNVRHIRenderPassRecorder::SetVertexBuffer(int slot, IGPUBuffer* vertexBuffer, int64 offset, int64 size)
{
	GPUBufferView vtxBuffer(vertexBuffer, offset, size);
	if (vtxBuffer == m_rhiVertexBuffers[slot])
		return;

	m_graphicsStateDirty = true;
	m_buffersDirty = true;
	m_rhiVertexBuffers[slot] = std::move(vtxBuffer);
}

void CNVRHIRenderPassRecorder::SetIndexBuffer(IGPUBuffer* indexBuf, EIndexFormat indexFormat, int64 offset, int64 size)
{
	GPUBufferView idxBuffer(indexBuf, offset, size);
	if (idxBuffer == m_indexBuffer && m_indexFormat == indexFormat)
		return;

	m_graphicsStateDirty = true;
	m_buffersDirty = true;
	m_indexBuffer = std::move(idxBuffer);
	m_indexFormat = indexFormat;
}

void CNVRHIRenderPassRecorder::SetViewport(const maRect& rectangle, float minDepth, float maxDepth)
{
	const maVec2 rectLT = rectangle.GetLeftTop();
	const maVec2 rectRB = rectangle.GetRightBottom();
	m_rhiViewport = nvrhi::Viewport(rectLT.x, rectRB.x, rectLT.y, rectRB.y, minDepth, maxDepth);

	// FIXME: should be same count as render targets?
	m_rhiGraphicsState.viewport.viewports.resize(0);
	m_rhiGraphicsState.viewport.addViewport(m_rhiViewport);
	m_graphicsStateDirty = true;
}

void CNVRHIRenderPassRecorder::SetScissorRectangle(const maIntRect& rectangle)
{
	// clamp scissor to screen size
	const maIntRect screenRect(maIntVec2(0, 0), GetRenderTargetDimensions());
	maIntRect rect;
	rect.leftTop = maClamp(rectangle.leftTop, screenRect.leftTop, screenRect.rightBottom);
	rect.rightBottom = maClamp(rectangle.rightBottom, screenRect.leftTop, screenRect.rightBottom);

	const maVec2 rectLT = rect.GetLeftTop();
	const maVec2 rectRB = rect.GetRightBottom();
	m_rhiScissor = nvrhi::Rect(rectLT.x, rectRB.x, rectLT.y, rectRB.y);
	m_rhiGraphicsState.viewport.scissorRects.resize(0);
	m_rhiGraphicsState.viewport.addScissorRect(m_rhiScissor);
	m_graphicsStateDirty = true;
}

bool CNVRHIRenderPassRecorder::IsViewportAndScissorValid() const
{
	if (m_rhiScissor.width() == 0 || m_rhiScissor.height() == 0)
		return false;

	if (m_rhiViewport.width() == 0 || m_rhiViewport.height() == 0)
		return false;

	return true;
}

void CNVRHIRenderPassRecorder::Draw(int vertexCount, int firstVertex, int instanceCount, int firstInstance)
{
	if (!IsViewportAndScissorValid())
	{
		DbgAddMarker("Draw skip");
		return;
	}

	CommitGraphicsState();

	m_rhiCommandList->draw(nvrhi::DrawArguments()
		.setVertexCount(vertexCount)
		.setStartVertexLocation(firstVertex)
		.setInstanceCount(instanceCount)
		.setStartInstanceLocation(firstInstance)
	);

	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.drawCount);
}

void CNVRHIRenderPassRecorder::DrawIndexed(int indexCount, int firstIndex, int instanceCount, int baseVertex, int firstInstance)
{
	if (!IsViewportAndScissorValid())
	{
		DbgAddMarker("DrawIndexed skip");
		return;
	}

	CommitGraphicsState();

	m_rhiCommandList->drawIndexed(nvrhi::DrawArguments()
		.setVertexCount(indexCount)
		.setStartIndexLocation(firstIndex)
		.setStartVertexLocation(baseVertex)
		.setInstanceCount(instanceCount)
		.setStartInstanceLocation(firstInstance)
	);

	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.drawCount);
}

void CNVRHIRenderPassRecorder::DrawIndexedIndirect(IGPUBuffer* indirectBuffer, int indirectOffset)
{
	CNVRHIBuffer* indirectBufferImpl = static_cast<CNVRHIBuffer*>(indirectBuffer);
	ASSERT(indirectBufferImpl);
	ASSERT_MSG(indirectBufferImpl->GetUsageFlags() & BUFFERUSAGE_INDIRECT, "buffer doesn't have Indirect buffer usage bit");

	if (!IsViewportAndScissorValid())
	{
		DbgAddMarker("DrawIndexedIndirect skip");
		return;
	}

	// since indirect buffer is part of state, we need to update it
	m_graphicsStateDirty = m_graphicsStateDirty || indirectBuffer != m_lastIndirectBuffer;
	m_lastIndirectBuffer = indirectBufferImpl;
	m_lastDrawCountBuffer = nullptr;

	CommitGraphicsState(indirectBufferImpl->GetNVRHIBufferHandle());

	m_rhiCommandList->drawIndexedIndirect(indirectOffset);

	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.indirectDrawCount);
}

void CNVRHIRenderPassRecorder::DrawIndirect(IGPUBuffer* indirectBuffer, int indirectOffset)
{
	CNVRHIBuffer* indirectBufferImpl = static_cast<CNVRHIBuffer*>(indirectBuffer);
	ASSERT(indirectBufferImpl);
	ASSERT_MSG(indirectBufferImpl->GetUsageFlags() & BUFFERUSAGE_INDIRECT, "buffer doesn't have Indirect buffer usage bit");

	if (!IsViewportAndScissorValid())
	{
		DbgAddMarker("DrawIndirect skip");
		return;
	}

	// since indirect buffer is part of state, we need to update it
	m_graphicsStateDirty = m_graphicsStateDirty || indirectBuffer != m_lastIndirectBuffer;
	m_lastIndirectBuffer = indirectBufferImpl;
	m_lastDrawCountBuffer = nullptr;

	CommitGraphicsState(indirectBufferImpl->GetNVRHIBufferHandle());

	m_rhiCommandList->drawIndirect(indirectOffset);

	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.indirectDrawCount);
}

void CNVRHIRenderPassRecorder::MultiDrawIndexedIndirect(IGPUBuffer* indirectBuffer, int indirectOffset, int maxDrawCount, IGPUBuffer* drawCountBuffer, int drawCountBufferOffset)
{
	CNVRHIBuffer* indirectBufferImpl = static_cast<CNVRHIBuffer*>(indirectBuffer);
	ASSERT(indirectBufferImpl);
	ASSERT_MSG(indirectBufferImpl->GetUsageFlags() & BUFFERUSAGE_INDIRECT, "buffer doesn't have Indirect buffer usage bit");

	// draw count buffer is optional, without it maxDrawCount commands are drawn
	CNVRHIBuffer* drawCountBufferImpl = static_cast<CNVRHIBuffer*>(drawCountBuffer);
	ASSERT_MSG(!drawCountBufferImpl || (drawCountBufferImpl->GetUsageFlags() & BUFFERUSAGE_INDIRECT), "buffer doesn't have Indirect buffer usage bit");

	if (maxDrawCount <= 0)
		return;

	if (!IsViewportAndScissorValid())
	{
		DbgAddMarker("MultiDrawIndexedIndirect skip");
		return;
	}

	// since indirect buffer is part of state, we need to update it
	m_graphicsStateDirty = m_graphicsStateDirty || indirectBuffer != m_lastIndirectBuffer || drawCountBuffer != m_lastDrawCountBuffer;
	m_lastIndirectBuffer = indirectBufferImpl;
	m_lastDrawCountBuffer = drawCountBufferImpl;

	CommitGraphicsState(indirectBufferImpl->GetNVRHIBufferHandle(), drawCountBufferImpl ? drawCountBufferImpl->GetNVRHIBufferHandle() : nullptr);

	if (drawCountBufferImpl)
		m_rhiCommandList->drawIndexedIndirectCount(indirectOffset, drawCountBufferOffset, maxDrawCount);
	else
		m_rhiCommandList->drawIndexedIndirect(indirectOffset, maxDrawCount);

	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.indirectDrawCount);
}

void CNVRHIRenderPassRecorder::MultiDrawIndirect(IGPUBuffer* indirectBuffer, int indirectOffset, int maxDrawCount, IGPUBuffer* drawCountBuffer, int drawCountBufferOffset)
{
	ASSERT_FAIL("Unsupported on this RHI - consider using MultiDrawIndexedIndirect");
}

static void NVRHIBeginRenderPass(const RenderPassDesc& renderPassDesc, nvrhi::CommandListHandle rhiCmdList, nvrhi::FramebufferDesc& rhiFramebufferDesc)
{
	for (const RenderPassDesc::ColorTargetDesc& colorTarget : renderPassDesc.colorTargets)
	{
		const CNVRHITexture* targetTexture = static_cast<CNVRHITexture*>(colorTarget.target.texture.Ptr());
		const CNVRHITexture* resolveTargetTexture = static_cast<CNVRHITexture*>(colorTarget.resolveTarget.texture.Ptr());

		const nvrhi::TextureSubresourceSet rhiSubResource = targetTexture->GetNVRHITextureView(colorTarget.target.arraySlice);
		rhiFramebufferDesc.addColorAttachment(targetTexture->GetNVRHITextureHandle(), rhiSubResource);
		if (colorTarget.loadOp == LOADFUNC_CLEAR)
		{
			rhiCmdList->clearTextureFloat(targetTexture->GetNVRHITextureHandle(), rhiSubResource,
				nvrhi::Color{ colorTarget.clearColor.r, colorTarget.clearColor.g, colorTarget.clearColor.b, colorTarget.clearColor.a });
		}

		// TODO: on Complete()
		//if (resolveTargetTexture)
		//	rhiCmdList->resolveTexture();
	}

	if (renderPassDesc.depthStencil)
	{
		const CNVRHITexture* depthTexture = static_cast<CNVRHITexture*>(renderPassDesc.depthStencil.texture.Ptr());

		auto rhiDepthAttachment = nvrhi::FramebufferAttachment()
			.setSubresources(depthTexture->GetNVRHITextureView(renderPassDesc.depthStencil.arraySlice))
			.setTexture(depthTexture->GetNVRHITextureHandle())
			.setReadOnly(renderPassDesc.depthReadOnly);

		rhiFramebufferDesc.setDepthAttachment(rhiDepthAttachment);

		const bool clearDepth = !renderPassDesc.depthReadOnly && renderPassDesc.depthLoadOp == LOADFUNC_CLEAR;
		const bool clearStencil = !renderPassDesc.stencilReadOnly && IsStencilFormat(renderPassDesc.depthStencil.texture->GetFormat()) && renderPassDesc.stencilLoadOp == LOADFUNC_CLEAR;
		rhiCmdList->clearDepthStencilTexture(depthTexture->GetNVRHITextureHandle(), depthTexture->GetNVRHITextureView(renderPassDesc.depthStencil.arraySlice),
			clearDepth, renderPassDesc.depthClearValue, clearStencil, (uint8)renderPassDesc.stencilClearValue);

		// TODO
		// stencilStoreOp
	}
}

static uint64 nvrhiCalcFramebufferHash(const RenderPassDesc& renderPassDesc)
{
	uint64 framebufferHash = HashFNV1aOffset;
	for (const RenderPassDesc::ColorTargetDesc& colorTarget : renderPassDesc.colorTargets)
	{
		uint64 targetId = 0;
		uint64 resolveId = 0;
		if (colorTarget.target.texture)
			targetId = reinterpret_cast<uint64>(static_cast<const CNVRHITexture*>(colorTarget.target.texture.Ptr())->GetNVRHITextureHandle().Get());
		if (colorTarget.resolveTarget.texture)
			resolveId = reinterpret_cast<uint64>(static_cast<const CNVRHITexture*>(colorTarget.resolveTarget.texture.Ptr())->GetNVRHITextureHandle().Get());
		framebufferHash = HashBytes(framebufferHash, &targetId, sizeof(targetId));
		framebufferHash = HashBytes(framebufferHash, &colorTarget.target.arraySlice, sizeof(colorTarget.target.arraySlice));
		framebufferHash = HashBytes(framebufferHash, &resolveId, sizeof(resolveId));
		framebufferHash = HashBytes(framebufferHash, &colorTarget.resolveTarget.arraySlice, sizeof(colorTarget.resolveTarget.arraySlice));
	}
	if (renderPassDesc.depthStencil)
	{
		uint64 depthId = 0;
		if (renderPassDesc.depthStencil.texture)
			depthId = reinterpret_cast<uint64>(static_cast<const CNVRHITexture*>(renderPassDesc.depthStencil.texture.Ptr())->GetNVRHITextureHandle().Get());
		framebufferHash = HashBytes(framebufferHash, &depthId, sizeof(depthId));
		framebufferHash = HashBytes(framebufferHash, &renderPassDesc.depthStencil.arraySlice, sizeof(renderPassDesc.depthStencil.arraySlice));
		framebufferHash = HashBytes(framebufferHash, &renderPassDesc.depthReadOnly, sizeof(renderPassDesc.depthReadOnly));
	}
	return framebufferHash;
}

void CNVRHIRenderPassRecorder::InternalBeginRenderPass(const RenderPassDesc& renderPassDesc)
{
#ifdef NVRHI_TRACY_PROFILER
	// escape any rendering pass state left on this list by another recorder, then start the
	// pass zone: the clears below are part of it
	m_rhiCommandList->clearState();
	m_tracyPassScope = new CNVRHITracyGpuScope(m_rhiCommandList, renderPassDesc.name);
#endif

	auto rhiFramebufferDesc = nvrhi::FramebufferDesc();
	NVRHIBeginRenderPass(renderPassDesc, m_rhiCommandList, rhiFramebufferDesc);

	// framebuffers are created once per unique attachment set: the engine begins the same
	// passes every frame, and the framebuffer is not a per-pass state. The identity is the
	// nvrhi texture: transient render targets are reallocated from rotating heaps every
	// frame while the engine texture pointer stays the same
	const uint64 framebufferHash = nvrhiCalcFramebufferHash(renderPassDesc);
	m_rhiFramebuffer = CNVRHIRenderAPI::Instance.AcquireFramebuffer(framebufferHash, rhiFramebufferDesc);
	m_rhiGraphicsState.setFramebuffer(m_rhiFramebuffer);

	maIntVec2 renderTargetDims = 0;
	for (int i = 0; i < renderPassDesc.colorTargets.numElem(); ++i)
	{
		const RenderPassDesc::ColorTargetDesc& colorTarget = renderPassDesc.colorTargets[i];
		if (colorTarget.target.texture)
		{
			renderTargetDims = maIntVec2(colorTarget.target.texture->GetWidth(), colorTarget.target.texture->GetHeight());
			m_renderTargetsFormat[i] = colorTarget.target ? colorTarget.target.texture->GetFormat() : FORMAT_NONE;

			if (colorTarget.target)
				m_renderTargetMSAASamples = colorTarget.target.texture->GetSampleCount();
		}
	}

	if (renderPassDesc.depthStencil)
	{
		renderTargetDims = maIntVec2(renderPassDesc.depthStencil.texture->GetWidth(), renderPassDesc.depthStencil.texture->GetHeight());
		m_depthTargetFormat = renderPassDesc.depthStencil.texture->GetFormat();
	}
	else
		m_depthTargetFormat = FORMAT_NONE;

	m_depthReadOnly = renderPassDesc.depthReadOnly;
	m_stencilReadOnly = renderPassDesc.stencilReadOnly;
	m_renderTargetDims = renderTargetDims;
#ifdef RENDER_DEBUG_RESOURCE_NAMES
	m_dbgName = renderPassDesc.name;
#endif

	const maRect defaultViewportRectangle(vec2_zero, maVec2(renderTargetDims));
	SetViewport(defaultViewportRectangle, 0.0f, 1.0f);
	SetScissorRectangle(defaultViewportRectangle);
}

// TODO:

// CNVRHIRenderPassRecorder::BeginOcclusionQuery(uint32_t queryIndex);
// CNVRHIRenderPassRecorder::EndOcclusionQuery();

// CNVRHIRenderPassRecorder::ExecuteBundles(size_t bundleCount, WGPURenderBundle const* bundles);
// CNVRHIRenderPassRecorder::PixelLocalStorageBarrier();

// CNVRHIRenderPassRecorder::InsertDebugMarker(char const* markerLabel);
// CNVRHIRenderPassRecorder::PopDebugGroup();
// CNVRHIRenderPassRecorder::PushDebugGroup(char const* groupLabel);

// CNVRHIRenderPassRecorder::SetBlendConstant(WGPUColor const* color);
// CNVRHIRenderPassRecorder::SetStencilReference(uint32_t reference);

void CNVRHIRenderPassRecorder::Complete()
{
	if (!m_rhiCommandList)
	{
		ASSERT_FAIL("Render pass recorder was already ended");
		return;
	}

	NVRHITracyFlushScopes(m_rhiCommandList, m_tracyPassScope, m_tracyGroupScopes);

	m_rhiCommandList = nullptr;
	m_cmdListIdx = -1;
}

IGPUCommandBufferPtr CNVRHIRenderPassRecorder::End()
{
	if (!m_rhiCommandList)
	{
		ASSERT_FAIL("Render pass recorder was already ended or is owned by GPUCommandRecorder, use Complete in this case");
		return nullptr;
	}

	NVRHITracyFlushScopes(m_rhiCommandList, m_tracyPassScope, m_tracyGroupScopes);

	m_rhiCommandList->close();

	CRefPtr<CNVRHICommandBuffer> commandBuffer = CNVRHICommandBuffer::Create();
	commandBuffer->m_rhiCommandList = m_rhiCommandList;
#ifdef RENDER_DEBUG_RESOURCE_NAMES
	commandBuffer->m_dbgName = std::move(m_dbgName);
#endif
	commandBuffer->m_cmdListIdx = m_cmdListIdx;

	m_rhiCommandList = nullptr;
	m_cmdListIdx = -1;

	return IGPUCommandBufferPtr(commandBuffer);
}
