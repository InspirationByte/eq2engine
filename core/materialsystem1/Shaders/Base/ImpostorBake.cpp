//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: Impostor atlas baking: albedo and normal + depth of the model (egfMan2)
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "IMaterialSystem.h"
#include "BaseShader.h"

// replaces the model materials while egfMan2 renders the impostor frames, see common/impostor.h
BEGIN_SHADER_CLASS(
	ImpostorBake,
	SHADER_VERTEX_ID(EGFVertex),
)
	SHADER_INIT_PARAMS()
	{
		// back faces of two sided surfaces are baked with flipped normal
		m_flags |= MATERIAL_FLAG_SKINNED | MATERIAL_FLAG_NO_CULL;
	}

	SHADER_INIT_RESOURCES()
	{
		// defaults of the game Skinned shader
		const maVec2 fluffyLight = GetMaterialValue("FluffyLight", maVec2(1.0f, 0.5f));
		m_materialParamsBuffer = MakeParameterUniformBuffer(
			GetTextureTransform(m_baseTextureTransformVar, m_baseTextureScaleVar),
			GetMaterialValue("FluffyScale", 0.85f),
			maSaturate(GetMaterialValue("FluffyNormal", 0.6f)),
			fluffyLight.x,
			fluffyLight.y
		);
		SHADER_PARAM_TEXTURE(BaseTexture, m_baseTexture);
	}

	void BuildPipelineShaderQuery(Array<EqString>& shaderQuery) const override
	{
		if (m_flags & MATERIAL_FLAG_ALPHATESTED)
			shaderQuery.append("ALPHATEST");

		if (GetMaterialValue("FluffyTree", false))
			shaderQuery.append("FLUFFY_TREE");
	}

	IGPUBindGroupPtr GetBindGroup(IShaderAPI* renderAPI, EBindGroupId bindGroupId, const BindGroupSetupParams& setupParams) const override
	{
		if (bindGroupId == BINDGROUP_CONSTANT)
		{
			if (!setupParams.pipelineInfo.bindGroup[bindGroupId])
			{
				const ITexturePtr& baseTexture = m_baseTexture.Get() ? m_baseTexture.Get() : g_matSystem->GetWhiteTexture();
				BindGroupDesc bindGroupDesc = Builder<BindGroupDesc>()
					.Buffer(StringIdConst24("materialParams"), m_materialParamsBuffer)
					.Sampler(StringIdConst24("BaseTextureSampler"), SamplerStateParams(m_texFilter, m_texAddressMode))
					.Texture(StringIdConst24("BaseTexture"), baseTexture)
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
	PooledBufferView			m_materialParamsBuffer;

	MatTextureProxy				m_baseTexture;
END_SHADER_CLASS
