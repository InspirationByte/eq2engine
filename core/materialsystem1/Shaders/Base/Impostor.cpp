//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Octahedral impostor of EGF models, unlit (tools)
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "IMaterialSystem.h"
#include "BaseShader.h"

// see build/E2Base/shadersSRC/common/impostor.h and CEqStudioGeom::Impostor
BEGIN_SHADER_CLASS(
	Impostor,
	SHADER_VERTEX_ID(EGFVertex),
	SHADER_VERTEX_ID(EGFVertexSkinned),
)
	SHADER_INIT_PARAMS()
	{
		// quads face the camera, the shader discards by the atlas coverage
		m_flags |= MATERIAL_FLAG_SKINNED | MATERIAL_FLAG_NO_CULL | MATERIAL_FLAG_ALPHATESTED;
	}

	SHADER_INIT_RESOURCES()
	{
		m_paramsBuffer = MakeParameterUniformBuffer("impostorParams", BUFFERUSAGE_UNIFORM,
			Vector4D(GetMaterialValue("ImpostorCenter", vec3_zero), GetMaterialValue("ImpostorRadius", 1.0f)),
			static_cast<float>(GetMaterialValue("ImpostorFrames", 2)),
			GetMaterialValue("ImpostorHemi", false) ? 1.0f : 0.0f,
			static_cast<float>(GetMaterialValue("ImpostorSlices", 1)),
			0.0f
		);
		SHADER_PARAM_TEXTURE(BaseTexture, m_baseTexture);
		SHADER_PARAM_TEXTURE(NormalTexture, m_normalTexture);
		SHADER_PARAM_TEXTURE(SliceTexture, m_sliceTexture);
	}

	void BuildPipelineShaderQuery(Array<EqString>& shaderQuery) const override
	{
		if (GetMaterialValue("NoFog", false) == false)
			shaderQuery.append("DOFOG");

		// slice quads overlay, see egfMan2
		if (m_flags & MATERIAL_FLAG_WIREFRAME)
			shaderQuery.append("WIREFRAME");
	}

	IGPUBindGroupPtr GetBindGroup(IShaderAPI* renderAPI, EBindGroupId bindGroupId, const BindGroupSetupParams& setupParams) const override
	{
		if (bindGroupId == BINDGROUP_CONSTANT)
		{
			if (!setupParams.pipelineInfo.bindGroup[bindGroupId])
			{
				const ITexturePtr& errorTexture = g_matSystem->GetErrorCheckerboardTexture();
				BindGroupDesc bindGroupDesc = Builder<BindGroupDesc>()
					.Buffer(StringIdConst24("impostor"), m_paramsBuffer)
					.Sampler(StringIdConst24("BaseTextureSampler"), SamplerStateParams(m_texFilter, m_texAddressMode))
					.Texture(StringIdConst24("BaseTexture"), m_baseTexture.Get() ? m_baseTexture.Get() : errorTexture)
					.Texture(StringIdConst24("NormalTexture"), m_normalTexture.Get() ? m_normalTexture.Get() : errorTexture)
					.Texture(StringIdConst24("SliceTexture"), m_sliceTexture.Get() ? m_sliceTexture.Get() : errorTexture)
					.End();
				CreatePersistentBindGroup(bindGroupDesc, bindGroupId, renderAPI, setupParams.pipelineInfo);
			}
			return setupParams.pipelineInfo.bindGroup[bindGroupId];
		}
		else if (bindGroupId == BINDGROUP_RENDERPASS)
		{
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

			BindGroupDesc bindGroupDesc = Builder<BindGroupDesc>()
				.Buffer(StringIdConst24("camera"), cameraParamsBuffer)
				.End();
			return CreateBindGroup(bindGroupDesc, bindGroupId, renderAPI, setupParams.pipelineInfo);
		}
		return setupParams.pipelineInfo.bindGroup[bindGroupId];
	}

	const ITexturePtr& GetBaseTexture(int stage) const override
	{
		return m_baseTexture.Get();
	}

	mutable GPUBufferView		m_currentCameraBuffer;
	mutable int					m_currentCameraId{ -1 };
	IGPUBufferPtr				m_paramsBuffer;

	MatTextureProxy				m_baseTexture;
	MatTextureProxy				m_normalTexture;
	MatTextureProxy				m_sliceTexture;
END_SHADER_CLASS
