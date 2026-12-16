#include "core/core_common.h"

#include "WGPUBuffer.h"
#include "WGPUStates.h"
#include "WGPURenderPassRecorder.h"
#include "WGPURenderDefs.h"
#include "WGPURenderAPI.h"

//-------------------------------------------

CWGPURenderPassRecorder::~CWGPURenderPassRecorder()
{
	if (m_rhiRenderPassEncoder)
		wgpuRenderPassEncoderRelease(m_rhiRenderPassEncoder);

	if(m_rhiCommandEncoder)
		wgpuCommandEncoderRelease(m_rhiCommandEncoder);
}

void CWGPURenderPassRecorder::DbgPopGroup() const
{
#ifdef RENDER_DEBUG_MARKERS
	wgpuRenderPassEncoderPopDebugGroup(m_rhiRenderPassEncoder);
#endif
}

void CWGPURenderPassRecorder::DbgPushGroup(const char* groupLabel) const
{
#ifdef RENDER_DEBUG_MARKERS
	wgpuRenderPassEncoderPushDebugGroup(m_rhiRenderPassEncoder, _WSTR(groupLabel));
#endif
}

void CWGPURenderPassRecorder::DbgAddMarker(const char* label) const
{
#ifdef RENDER_DEBUG_MARKERS
	wgpuRenderPassEncoderInsertDebugMarker(m_rhiRenderPassEncoder, _WSTR(label));
#endif
}

void CWGPURenderPassRecorder::SetPipeline(IGPURenderPipeline* pipeline)
{
	m_pipeline.Assign(pipeline);

	ASSERT(pipeline);
	CWGPURenderPipeline* pipelineImpl = static_cast<CWGPURenderPipeline*>(pipeline);
	if (!pipelineImpl)
		return;
	wgpuRenderPassEncoderSetPipeline(m_rhiRenderPassEncoder, pipelineImpl->m_rhiRenderPipeline);
}

void CWGPURenderPassRecorder::SetBindGroup(int groupIndex, IGPUBindGroup* bindGroup)
{
	CWGPUBindGroup* bindGroupImpl = static_cast<CWGPUBindGroup*>(bindGroup);
	if(bindGroupImpl)
		wgpuRenderPassEncoderSetBindGroup(m_rhiRenderPassEncoder, groupIndex, bindGroupImpl->m_rhiBindGroup, 0, nullptr);
	else
		wgpuRenderPassEncoderSetBindGroup(m_rhiRenderPassEncoder, groupIndex, nullptr, 0, nullptr);
}

void CWGPURenderPassRecorder::SetVertexBuffer(int slot, IGPUBuffer* vertexBuffer, int64 offset, int64 size)
{
	CWGPUBuffer* vertexBufferImpl = static_cast<CWGPUBuffer*>(vertexBuffer);
	if (vertexBufferImpl)
	{
		if (size < 0) size = WGPU_WHOLE_SIZE;
		ASSERT_MSG(vertexBufferImpl->GetUsageFlags() & BUFFERUSAGE_VERTEX, "buffer doesn't have Vertex buffer usage bit");
		wgpuRenderPassEncoderSetVertexBuffer(m_rhiRenderPassEncoder, slot, vertexBufferImpl->GetWGPUBuffer(), offset, size);
	}
	else
		wgpuRenderPassEncoderSetVertexBuffer(m_rhiRenderPassEncoder, slot, nullptr, 0, 0);
}

void CWGPURenderPassRecorder::SetIndexBuffer(IGPUBuffer* indexBuf, EIndexFormat indexFormat, int64 offset, int64 size)
{
	CWGPUBuffer* indexBufferImpl = static_cast<CWGPUBuffer*>(indexBuf);
	if (indexBufferImpl)
	{
		if (size < 0) size = WGPU_WHOLE_SIZE;
		ASSERT_MSG(indexBufferImpl->GetUsageFlags() & BUFFERUSAGE_INDEX, "buffer doesn't have Index buffer usage bit");
		wgpuRenderPassEncoderSetIndexBuffer(m_rhiRenderPassEncoder, indexBufferImpl->GetWGPUBuffer(), g_wgpuIndexFormat[indexFormat], offset, size);
	}
}

void CWGPURenderPassRecorder::SetViewport(const AARectangle& rectangle, float minDepth, float maxDepth)
{
	const Vector2D rectPos = rectangle.GetLeftTop();
	const Vector2D rectSize = rectangle.GetSize();
	wgpuRenderPassEncoderSetViewport(m_rhiRenderPassEncoder, rectPos.x, rectPos.y, rectSize.x, rectSize.y, minDepth, maxDepth);
}

void CWGPURenderPassRecorder::SetScissorRectangle(const IAARectangle& rectangle)
{
	// clamp scissor to screen size
	const IAARectangle screenRect(IVector2D(0, 0), GetRenderTargetDimensions());
	IAARectangle rect;
	rect.leftTop = maClamp(rectangle.leftTop, screenRect.leftTop, screenRect.rightBottom);
	rect.rightBottom = maClamp(rectangle.rightBottom, screenRect.leftTop, screenRect.rightBottom);

	const IVector2D rectPos = rect.GetLeftTop();
	const IVector2D rectSize = rect.GetSize();
	wgpuRenderPassEncoderSetScissorRect(m_rhiRenderPassEncoder, rectPos.x, rectPos.y, rectSize.x, rectSize.y);
}

void CWGPURenderPassRecorder::Draw(int vertexCount, int firstVertex, int instanceCount, int firstInstance)
{
	wgpuRenderPassEncoderDraw(m_rhiRenderPassEncoder, vertexCount, instanceCount, firstVertex, firstInstance);

	ShaderAPIStats& stats = CWGPURenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.drawCount);
}

void CWGPURenderPassRecorder::DrawIndexed(int indexCount, int firstIndex, int instanceCount, int baseVertex, int firstInstance)
{
	wgpuRenderPassEncoderDrawIndexed(m_rhiRenderPassEncoder, indexCount, instanceCount, firstIndex, baseVertex, firstInstance);

	ShaderAPIStats& stats = CWGPURenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.drawCount);
}

void CWGPURenderPassRecorder::DrawIndexedIndirect(IGPUBuffer* indirectBuffer, int indirectOffset)
{
	CWGPUBuffer* indirectBufferImpl = static_cast<CWGPUBuffer*>(indirectBuffer);
	wgpuRenderPassEncoderDrawIndexedIndirect(m_rhiRenderPassEncoder, indirectBufferImpl->GetWGPUBuffer(), indirectOffset);

	ShaderAPIStats& stats = CWGPURenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.indirectDrawCount);
}

void CWGPURenderPassRecorder::DrawIndirect(IGPUBuffer* indirectBuffer, int indirectOffset)
{
	CWGPUBuffer* indirectBufferImpl = static_cast<CWGPUBuffer*>(indirectBuffer);
	wgpuRenderPassEncoderDrawIndirect(m_rhiRenderPassEncoder, indirectBufferImpl->GetWGPUBuffer(), indirectOffset);

	ShaderAPIStats& stats = CWGPURenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.indirectDrawCount);
}

void CWGPURenderPassRecorder::MultiDrawIndirect(IGPUBuffer* indirectBuffer, int indirectOffset, int maxDrawCount, IGPUBuffer* drawCountBuffer, int drawCountBufferOffset)
{
	CWGPUBuffer* indirectBufferImpl = static_cast<CWGPUBuffer*>(indirectBuffer);
	CWGPUBuffer* drawCountBufferImpl = static_cast<CWGPUBuffer*>(drawCountBuffer);
	wgpuRenderPassEncoderMultiDrawIndirect(m_rhiRenderPassEncoder, indirectBufferImpl->GetWGPUBuffer(), indirectOffset, maxDrawCount, drawCountBufferImpl ? drawCountBufferImpl->GetWGPUBuffer() : nullptr, drawCountBufferOffset);

	ShaderAPIStats& stats = CWGPURenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.indirectDrawCount);
}

void CWGPURenderPassRecorder::MultiDrawIndexedIndirect(IGPUBuffer* indirectBuffer, int indirectOffset, int maxDrawCount, IGPUBuffer* drawCountBuffer, int drawCountBufferOffset)
{
	CWGPUBuffer* indirectBufferImpl = static_cast<CWGPUBuffer*>(indirectBuffer);
	CWGPUBuffer* drawCountBufferImpl = static_cast<CWGPUBuffer*>(drawCountBuffer);
	wgpuRenderPassEncoderMultiDrawIndexedIndirect(m_rhiRenderPassEncoder, indirectBufferImpl->GetWGPUBuffer(), indirectOffset, maxDrawCount, drawCountBufferImpl ? drawCountBufferImpl->GetWGPUBuffer() : nullptr, drawCountBufferOffset);

	ShaderAPIStats& stats = CWGPURenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.indirectDrawCount);
}

// TODO:

// CWGPURenderPassRecorder::BeginOcclusionQuery(uint32_t queryIndex);
// CWGPURenderPassRecorder::EndOcclusionQuery();

// CWGPURenderPassRecorder::ExecuteBundles(size_t bundleCount, WGPURenderBundle const* bundles);
// CWGPURenderPassRecorder::PixelLocalStorageBarrier();

// CWGPURenderPassRecorder::InsertDebugMarker(char const* markerLabel);
// CWGPURenderPassRecorder::PopDebugGroup();
// CWGPURenderPassRecorder::PushDebugGroup(char const* groupLabel);

// CWGPURenderPassRecorder::SetBlendConstant(WGPUColor const* color);
// CWGPURenderPassRecorder::SetStencilReference(uint32_t reference);

void CWGPURenderPassRecorder::Complete()
{
	if (!m_rhiRenderPassEncoder)
	{
		ASSERT_FAIL("Render pass recorder was already ended");
		return;
	}
	wgpuRenderPassEncoderEnd(m_rhiRenderPassEncoder);
	wgpuRenderPassEncoderRelease(m_rhiRenderPassEncoder);
	m_rhiRenderPassEncoder = nullptr;
}

IGPUCommandBufferPtr CWGPURenderPassRecorder::End()
{
	Complete();

	if (!m_rhiCommandEncoder)
	{
		ASSERT_FAIL("Render pass recorder was already ended or is owned by GPUCommandRecorder, use Complete in this case");
		return nullptr;
	}

	CRefPtr<CWGPUCommandBuffer> commandBuffer = CWGPUCommandBuffer::Create();

	WGPUCommandBuffer rhiCommandBuffer = wgpuCommandEncoderFinish(m_rhiCommandEncoder, nullptr);
	wgpuCommandEncoderRelease(m_rhiCommandEncoder);

	commandBuffer->m_rhiCommandBuffer = rhiCommandBuffer;
	m_rhiCommandEncoder = nullptr;

	return IGPUCommandBufferPtr(commandBuffer);
}
