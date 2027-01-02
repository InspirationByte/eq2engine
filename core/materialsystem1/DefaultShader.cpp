//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Default MatSystem shader
//				free of states, textures. Just uses matrix and fog setup
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/BaseShader.h"

static uint GenDefaultPipelineId(ArrayCRef<ETextureFormat> colorTargetFormat, ETextureFormat depthTargetFormat, const MatSysDefaultRenderPass& renderPassInfo, EPrimTopology primitiveTopology)
{
	const uint pipelineFlags =
		static_cast<uint>(renderPassInfo.cullMode)
		| (renderPassInfo.depthTest << 2)
		| (renderPassInfo.depthWrite << 3)
		| (renderPassInfo.depthFunc << 4)
		| (static_cast<uint>(primitiveTopology) << 7)
		| (renderPassInfo.blendMode << 10)
		| (renderPassInfo.wireframe << 13);

	uint hash = pipelineFlags;
	hash *= 31;
	hash += pipelineFlags;
	for (int i = 0; i < colorTargetFormat.numElem(); ++i)
	{
		const ETextureFormat format = colorTargetFormat[i];
		if (format == FORMAT_NONE)
			break;
		hash *= 31;
		hash += static_cast<uint>(i);
		hash *= 31;
		hash += static_cast<uint>(format);
	}
	hash *= 31;
	hash += static_cast<uint>(depthTargetFormat);
	return hash;
}

//------------------------------------------------------------

BEGIN_SHADER_CLASS(
	Default,
	SHADER_VERTEX_ID(DynMeshVertex)
)
	SHADER_INIT_PARAMS()
	{
	}

	SHADER_INIT_RESOURCES()
	{
		SHADER_PARAM_TEXTURE_FIND(BaseTexture, m_baseTexture);
	}

	bool SetupRenderPass(IShaderAPI* renderAPI, const PipelineInputParams& pipelineParams, ArrayCRef<RenderBufferInfo> uniformBuffers, const RenderPassContext& passContext, IMaterial* originalMaterial) override
	{
		const MatSysDefaultRenderPass* rendPassInfo = static_cast<const MatSysDefaultRenderPass*>(passContext.data);
		if (!rendPassInfo)
		{
			ASSERT_FAIL("No render pass data specified");
			return false;
		}

		ASSERT_MSG(rendPassInfo->type == RENDERPASS_DEFAULT, "Must specify MatSysDefaultRenderPass in userData when drawing with default material");
		const uint pipelineId = GenDefaultPipelineId(passContext.recorder->GetRenderTargetFormats(), passContext.recorder->GetDepthTargetFormat(), *rendPassInfo, pipelineParams.primitiveTopology);

		auto it = m_renderPipelines.find(pipelineId);
		if (it.atEnd())
		{
			// prepare basic pipeline descriptor
			RenderPipelineDesc renderPipelineDesc = Builder<RenderPipelineDesc>()
				.ShaderName(GetName())
				.ShaderVertexLayoutId(pipelineParams.meshInstFormat.formatId)
				.End();

			for (const VertexLayoutDesc& layoutDesc : pipelineParams.meshInstFormat.layout)
				renderPipelineDesc.vertex.vertexLayout.append(layoutDesc);

			const ETextureFormat depthTargetFormat = passContext.recorder->GetDepthTargetFormat();
			if (depthTargetFormat != FORMAT_NONE)
			{
				if (m_flags & MATERIAL_FLAG_DECAL)
					g_matSystem->GetPolyOffsetSettings(renderPipelineDesc.depthStencil.depthBias, renderPipelineDesc.depthStencil.depthBiasSlopeScale);

				// TODO: must be selective whenever Z test is on
				Builder<DepthStencilStateParams>(renderPipelineDesc.depthStencil)
					.DepthTestOn(rendPassInfo->depthTest)
					.DepthFunction(rendPassInfo->depthFunc)
					.DepthWriteOn(rendPassInfo->depthWrite && (m_flags & MATERIAL_FLAG_NO_Z_WRITE) == 0)
					.DepthFormat(depthTargetFormat);
			}

			{
				BlendStateParams colorBlend;
				BlendStateParams alphaBlend;
				switch (rendPassInfo->blendMode)
				{
				case SHADER_BLEND_TRANSLUCENT:
					colorBlend = BlendStateTranslucent;
					alphaBlend = BlendStateTranslucentAlpha;
					break;
				case SHADER_BLEND_ADDITIVE:
					colorBlend = BlendStateAdditive;
					alphaBlend = BlendStateAdditive;
					break;
				case SHADER_BLEND_MODULATE:
					colorBlend = BlendStateModulate;
					alphaBlend = BlendStateModulateAlpha;
					break;
				}

				Builder<FragmentPipelineDesc> pipelineBuilder(renderPipelineDesc.fragment);
				for (int i = 0; i < MAX_RENDERTARGETS; ++i)
				{
					const ETextureFormat format = passContext.recorder->GetRenderTargetFormats()[i];
					if (format == FORMAT_NONE)
						break;
					if (rendPassInfo->blendMode != SHADER_BLEND_NONE)
						pipelineBuilder.ColorTarget("CT", format, colorBlend, alphaBlend);
					else
						pipelineBuilder.ColorTarget("CT", format);
				}
				pipelineBuilder.End();
			}

			const bool isStripIdx = pipelineParams.primitiveTopology == PRIM_TRIANGLE_STRIP || pipelineParams.primitiveTopology == PRIM_LINE_STRIP;

			Builder<PrimitiveDesc>(renderPipelineDesc.primitive)
				.Topology(pipelineParams.primitiveTopology)
				.Cull(rendPassInfo->cullMode)
				.Wireframe(rendPassInfo->wireframe)
				.StripIndex(isStripIdx ? STRIPINDEX_UINT16 : STRIPINDEX_NONE)
				.End();

			it = m_renderPipelines.insert(pipelineId);
			PipelineInfo& newPipelineInfo = *it;
			newPipelineInfo.vertexLayoutId = pipelineParams.meshInstFormat.formatId;

			newPipelineInfo.pipeline = renderAPI->CreateRenderPipeline(renderPipelineDesc);
		}

		const PipelineInfo& pipelineInfo = *it;

		if (!pipelineInfo.pipeline)
			return false;

		const BindGroupSetupParams setupParams{
			uniformBuffers,
			pipelineInfo,
			passContext,
			originalMaterial,
			nullptr,
			pipelineId
		};

		passContext.recorder->SetPipeline(pipelineInfo.pipeline);
		passContext.recorder->SetBindGroup(BINDGROUP_CONSTANT, GetBindGroup(renderAPI, BINDGROUP_CONSTANT, setupParams));
		return true;
	}

	// this function returns material group.
	// Default material has transient all transient resources 
	// as it's used for immediate drawing
	IGPUBindGroupPtr GetBindGroup(IShaderAPI* renderAPI, EBindGroupId bindGroupId, const BindGroupSetupParams& setupParams) const override
	{
		if (bindGroupId == BINDGROUP_CONSTANT)
		{
			const MatSysDefaultRenderPass* rendPassInfo = static_cast<const MatSysDefaultRenderPass*>(setupParams.passContext.data);
			ASSERT_MSG(rendPassInfo, "Must specify MatSysDefaultRenderPass in userData when drawing with default material");

			TextureView whiteTexView = g_matSystem->GetWhiteTexture();
			const TextureView& baseTexture = rendPassInfo->texture ? rendPassInfo->texture : whiteTexView;

			// can use either fixed array or CMemoryStream with on-stack storage
			FixedArray<maVec4, 4> bufferData;
			bufferData.append(rendPassInfo->drawColor);
			bufferData.append(GetTextureTransform(m_baseTextureTransformVar, m_baseTextureScaleVar));
			AppendMaterialParams(bufferData, setupParams);

			GPUBufferView cameraParamsBuffer;
			for (const RenderBufferInfo& rendBuffer : setupParams.uniformBuffers)
			{
				if (rendBuffer.signature == s_matSysCameraBufferId)
					cameraParamsBuffer = rendBuffer.bufferView;
			}

			if (!cameraParamsBuffer)
			{
				cameraParamsBuffer = m_currentCameraBuffer;

				MatSysCamera cameraParams;
				const int cameraChangeId = g_matSystem->GetCameraParams(cameraParams);
				if (m_currentCameraId != cameraChangeId)
				{
					m_currentCameraId = cameraChangeId;
					m_currentCameraBuffer = g_matSystem->GetTransientUniformBuffer(&cameraParams, sizeof(cameraParams));
					cameraParamsBuffer = m_currentCameraBuffer;
				}
			}

			GPUBufferView materialParamsBuffer = g_matSystem->GetTransientUniformBuffer(bufferData.ptr(), sizeof(bufferData[0]) * bufferData.numElem());

			BindGroupDesc bindGroupDesc = Builder<BindGroupDesc>()
				.Buffer(StringIdConst24("camera"), cameraParamsBuffer)
				.Buffer(StringIdConst24("materialParams"), materialParamsBuffer)
				.Sampler(StringIdConst24("BaseTextureSampler"), baseTexture.texture->GetSamplerState())
				.Texture(StringIdConst24("BaseTexture"), baseTexture)
				.End();

			return CreateBindGroup(bindGroupDesc, bindGroupId, renderAPI, setupParams.pipelineInfo);
		}
		return setupParams.pipelineInfo.bindGroup[bindGroupId];
	}

	// the parameters of the derived shaders after the color and the texture transform
	virtual void AppendMaterialParams(FixedArray<maVec4, 4>& bufferData, const BindGroupSetupParams& setupParams) const {}

	MatTextureProxy		m_baseTexture;
	mutable GPUBufferView	m_currentCameraBuffer;
	mutable int				m_currentCameraId{ -1 };

END_SHADER_CLASS

//------------------------------------------------------------
// Debug overlay shader: the Default pipelines and bindings, the GPU shader draws
// the dash and pattern effects from the vertex data (see DebugOverlay.cpp)

namespace CDebugDrawShaderLocalNamespace {
static const char ThisClassNameStr[] = "DebugDraw";
static ArrayCRef<int> GetSupportedVertexLayoutIds()
{
	static const int supportedFormats[] = { 0, SHADER_VERTEX_ID(DynMeshVertex) };
	return ArrayCRef(supportedFormats);
}

class CDebugDrawShader : public CDefaultShaderLocalNamespace::CDefaultShader
{
public:
	CDebugDrawShader(IMaterial* material) : CDefaultShader(material) {}

	ArrayCRef<int>	GetSupportedVertexLayoutIds() const override { return CDebugDrawShaderLocalNamespace::GetSupportedVertexLayoutIds(); }
	const char*		GetName() const override { return ThisClassNameStr; }
	int				GetNameHash() const override { return StringIdConst24("DebugDraw"); }

	// the viewport size for the lines in pixels and the camera position for Lit
	void AppendMaterialParams(FixedArray<maVec4, 4>& bufferData, const BindGroupSetupParams& setupParams) const override
	{
		const maIntVec2 targetSize = setupParams.passContext.recorder->GetRenderTargetDimensions();
		const float width = static_cast<float>(maMax(targetSize.x, 1));
		const float height = static_cast<float>(maMax(targetSize.y, 1));
		bufferData.append(maVec4(width, height, 1.0f / width, 1.0f / height));

		maMat4 view;
		g_matSystem->GetMatrix(MATRIXMODE_VIEW, view);
		bufferData.append(maVec4(maInverse(view).getTranslationComponentTransposed(), 0.0f));
	}
};
DEFINE_SHADER(ThisClassNameStr, CDebugDrawShader)
}
