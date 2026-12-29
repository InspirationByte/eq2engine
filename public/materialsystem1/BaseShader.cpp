//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Base shader public code
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ConVar.h"
#include "core/IConsoleCommands.h"
#include "core/IEqParallelJobs.h"
#include "utils/TextureAtlas.h"

#include "IMaterialSystem.h"
#include "BaseShader.h"
#include "materialsystem1/ITextureLoader.h"

struct FilterTypeString
{
	EqStringRef		name;
	ETexFilterMode	type;
};

constexpr FilterTypeString s_textureFilterTypes[] = {
	{ "nearest",	TEXFILTER_NEAREST },
	{ "linear",		TEXFILTER_LINEAR },
	{ "bilinear",	TEXFILTER_BILINEAR },
	{ "trilinear",	TEXFILTER_TRILINEAR },
	{ "aniso",		TEXFILTER_TRILINEAR_ANISO },
};

static ETexFilterMode ResolveFilterType(const char* string)
{
	for(const FilterTypeString& ft: s_textureFilterTypes)
	{
		if(!ft.name.CompareCaseIns(string))
			return ft.type;
	}
	return TEXFILTER_TRILINEAR_ANISO;
}

static ETexAddressMode ResolveAddressType(const char* string)
{
	if(!CString::CompareCaseIns(string, "wrap"))
		return TEXADDRESS_WRAP;
	else if (!CString::CompareCaseIns(string, "mirror"))
		return TEXADDRESS_MIRROR;

	return TEXADDRESS_CLAMP;
}

CBaseShader::CBaseShader(IMaterial* material)
	: m_material(material)
{
}

void CBaseShader::Init(IShaderAPI* renderAPI)
{
	// required
	m_baseTextureTransformVar = GetMaterialVar("BaseTextureTransform", "[0 0]");
	m_baseTextureScaleVar = GetMaterialVar("BaseTextureScale", "[1 1]");
	m_baseTextureFrame = GetMaterialVar("BaseTextureFrame", "0");

	// resolve address type and filtering mode
	MatStringProxy addressMode = m_material->FindMaterialVar("Address");
	if(addressMode.IsValid()) m_texAddressMode = ResolveAddressType(addressMode.Get());

	MatStringProxy texFilter = m_material->FindMaterialVar("Filtering");
	if(texFilter.IsValid()) m_texFilter = ResolveFilterType(texFilter.Get());

#define MATERIAL_FLAG_PARAM(Name, Flag, DefVal, ...) if (GetMaterialValue(Name, DefVal) __VA_ARGS__) materialFlags |= Flag

	int materialFlags = 0;
	MATERIAL_FLAG_PARAM("NoDraw", MATERIAL_FLAG_INVISIBLE, false);
	MATERIAL_FLAG_PARAM("ReceiveShadows", MATERIAL_FLAG_RECEIVESHADOWS, true);
	MATERIAL_FLAG_PARAM("CastShadows", MATERIAL_FLAG_CASTSHADOWS, true);
	MATERIAL_FLAG_PARAM("Wireframe", MATERIAL_FLAG_WIREFRAME, false);
	MATERIAL_FLAG_PARAM("Decal", MATERIAL_FLAG_DECAL, false);
	MATERIAL_FLAG_PARAM("NoCull", MATERIAL_FLAG_NO_CULL, false);
	MATERIAL_FLAG_PARAM("ReverseCull", MATERIAL_FLAG_REVERSE_CULL, false);
	MATERIAL_FLAG_PARAM("AlphaTest", MATERIAL_FLAG_ALPHATESTED, false);
	MATERIAL_FLAG_PARAM("ZOnly", MATERIAL_FLAG_ONLY_Z, false);
	MATERIAL_FLAG_PARAM("ZTest", MATERIAL_FLAG_NO_Z_TEST, true, == false);
	MATERIAL_FLAG_PARAM("ZWrite", MATERIAL_FLAG_NO_Z_WRITE, true, == false);

#undef MATERIAL_FLAG_PARAM

	EShaderBlendMode blendMode = SHADER_BLEND_NONE;

	if (GetMaterialValue("Translucent", false))
		blendMode = SHADER_BLEND_TRANSLUCENT;
	else if (GetMaterialValue("Additive", false))
		blendMode = SHADER_BLEND_ADDITIVE;
	else if (GetMaterialValue("Modulate", false))
		blendMode = SHADER_BLEND_MODULATE;

	if (blendMode != SHADER_BLEND_NONE)
	{
		materialFlags |= MATERIAL_FLAG_TRANSPARENT;

		// the surface under the decal is already in the depth
		if (materialFlags & MATERIAL_FLAG_DECAL)
			materialFlags |= MATERIAL_FLAG_NO_Z_WRITE;
	}

	m_flags = materialFlags;
	m_blendMode = blendMode;
}

static const char* s_bindGroupNames[] = {
	"Constant",
	"RenderPass",
	"Transient",
	"Instances"
};


IGPUBindGroupPtr CBaseShader::CreateSharedBindGroup(BindGroupDesc& bindGroupDesc, EBindGroupId bindGroupId, uint version, IShaderAPI* renderAPI, const PipelineInfo& pipelineInfo) const
{
	bindGroupDesc.groupIdx = bindGroupId;
	IGPUBindGroupPtr bindGroup = renderAPI->CreateSharedBindGroup(pipelineInfo.layout, bindGroupDesc);
	SetSharedBindGroup(bindGroupId, bindGroup, version);
	return bindGroup;
}

IGPUBindGroupPtr CBaseShader::CreatePersistentBindGroup(BindGroupDesc& bindGroupDesc, EBindGroupId bindGroupId, IShaderAPI* renderAPI, const PipelineInfo& pipelineInfo) const
{
	bindGroupDesc.groupIdx = bindGroupId;
	if (pipelineInfo.layout)
	{
		//bindGroupDesc.name = EqString::Format("%s-%s-ShaderLayout", GetName(), s_bindGroupNames[bindGroupId]);
		pipelineInfo.bindGroup[bindGroupId] = renderAPI->CreateSharedBindGroup(pipelineInfo.layout, bindGroupDesc);
	}
	else
	{
		//bindGroupDesc.name = EqString::Format("%s-%s-BindingLayout", GetName(), s_bindGroupNames[bindGroupId]);
		pipelineInfo.bindGroup[bindGroupId] = renderAPI->CreateBindGroup(pipelineInfo.pipeline, bindGroupDesc);
	}

	return pipelineInfo.bindGroup[bindGroupId];
}

IGPUBindGroupPtr CBaseShader::CreateBindGroup(BindGroupDesc& bindGroupDesc, EBindGroupId bindGroupId, IShaderAPI* renderAPI, const PipelineInfo& pipelineInfo) const
{
	bindGroupDesc.groupIdx = bindGroupId;
	if(pipelineInfo.layout)
	{
		//bindGroupDesc.name = EqString::Format("%s-%s-ShaderLayout", GetName(), s_bindGroupNames[bindGroupId]);
		return renderAPI->CreateSharedBindGroup(pipelineInfo.layout, bindGroupDesc);
	}
	else
	{
		//bindGroupDesc.name = EqString::Format("%s-%s-BindingLayout", GetName(), s_bindGroupNames[bindGroupId]);
		return renderAPI->CreateBindGroup(pipelineInfo.pipeline, bindGroupDesc);
	}
}

IGPUBindGroupPtr CBaseShader::GetEmptyBindGroup(IShaderAPI* renderAPI, EBindGroupId bindGroupId, const PipelineInfo& pipelineInfo) const
{
	if (!pipelineInfo.layout)
		return nullptr;

	// create empty bind group
	if (!pipelineInfo.bindGroup[bindGroupId])
	{
		BindGroupDesc emptyBindGroupDesc;
		emptyBindGroupDesc.groupIdx = bindGroupId;
		pipelineInfo.bindGroup[bindGroupId] = renderAPI->CreateSharedBindGroup(pipelineInfo.layout, emptyBindGroupDesc);
	}
	return pipelineInfo.bindGroup[bindGroupId];
}

uint CBaseShader::GetRenderPipelineId(const PipelineInputParams& inputParams) const
{
	const int flags = m_flags;
	const bool translucentZWrite = !inputParams.depthReadOnly && ((flags & MATERIAL_FLAG_TRANSPARENT) ? inputParams.colorTargetFormat.numElem() > 0 : true);

	ECullMode cullMode = (flags & MATERIAL_FLAG_NO_CULL) ? CULL_NONE : inputParams.cullMode;
	if ((flags & MATERIAL_FLAG_REVERSE_CULL) && inputParams.cullMode != CULL_NONE)
		cullMode = inputParams.cullMode == CULL_FRONT ? CULL_BACK : CULL_FRONT;

	const bool onlyZ = inputParams.skipFragmentPipeline || (flags & MATERIAL_FLAG_ONLY_Z);
	const bool depthTestEnable = (flags & MATERIAL_FLAG_NO_Z_TEST) == 0;
	const bool depthWriteEnable = translucentZWrite && (flags & MATERIAL_FLAG_NO_Z_WRITE) == 0;
	const bool polyOffsetEnable = (flags & MATERIAL_FLAG_DECAL);
	const bool wireframe = (flags & MATERIAL_FLAG_WIREFRAME) || g_matSystem->GetConfiguration().wireframeMode;

	const uint pipelineFlags =
		  static_cast<uint>(cullMode)
		| (static_cast<uint>(depthTestEnable) << 2)
		| (static_cast<uint>(depthWriteEnable) << 3)
		| (static_cast<uint>(polyOffsetEnable) << 4)
		| (static_cast<uint>(onlyZ) << 5)
		| (static_cast<uint>(inputParams.primitiveTopology) << 7)
		| (m_blendMode << 10)
		| (static_cast<uint>(wireframe) << 12);

	uint hash = m_shaderQueryId;
	hash *= 31;
	hash += inputParams.meshInstFormat.formatId | (inputParams.meshInstFormat.usedLayoutBits << 24);
	hash *= 31;
	hash += pipelineFlags;
	hash *= 31;
	// the binding layout and the kept bind group belong to the instance provider
	hash += static_cast<uint>(reinterpret_cast<uintptr_t>(inputParams.meshInstProvider) >> 4);
	hash *= 31;
	hash += (inputParams.multiSampleCount & 15) | (static_cast<uint>(inputParams.multiSampleAlphaToCoverage) << 5) | (inputParams.multiSampleMask << 16);
	for (int i = 0; i < inputParams.colorTargetFormat.numElem(); ++i)
	{
		const ETextureFormat format = inputParams.colorTargetFormat[i];
		if (format == FORMAT_NONE)
			break;
		hash *= 31;
		hash += static_cast<uint>(i) | static_cast<uint>(format) << 8;
	}
	hash *= 31;
	hash += static_cast<uint>(inputParams.depthTargetFormat);
	return hash;
}

void CBaseShader::FillRenderPipelineDesc(const PipelineInputParams& inputParams, RenderPipelineDesc& renderPipelineDesc) const
{
	const int flags = m_flags;
	const bool translucentZWrite = !inputParams.depthReadOnly && ((flags & MATERIAL_FLAG_TRANSPARENT) ? inputParams.colorTargetFormat.numElem() > 0 : true);

	ECullMode cullMode = (flags & MATERIAL_FLAG_NO_CULL) ? CULL_NONE : inputParams.cullMode;
	if ((flags & MATERIAL_FLAG_REVERSE_CULL) && inputParams.cullMode != CULL_NONE)
		cullMode = inputParams.cullMode == CULL_FRONT ? CULL_BACK : CULL_FRONT;

	const bool onlyZ = inputParams.skipFragmentPipeline || (flags & MATERIAL_FLAG_ONLY_Z);
	const bool depthTestEnable = (flags & MATERIAL_FLAG_NO_Z_TEST) == 0;
	const bool depthWriteEnable = translucentZWrite && (flags & MATERIAL_FLAG_NO_Z_WRITE) == 0;
	const bool polyOffsetEnable = (flags & MATERIAL_FLAG_DECAL);
	const bool wireframe = (flags & MATERIAL_FLAG_WIREFRAME) || g_matSystem->GetConfiguration().wireframeMode;

	// TODO: variant
	const bool isStripIdx = inputParams.primitiveTopology == PRIM_TRIANGLE_STRIP || inputParams.primitiveTopology == PRIM_LINE_STRIP;

	Builder<RenderPipelineDesc>(renderPipelineDesc)
		.ShaderName(GetName())
		.ShaderQuery(m_shaderQuery)
		.PrimitiveState(Builder<PrimitiveDesc>()
			.Topology(inputParams.primitiveTopology)
			.Cull(cullMode)
			.StripIndex(isStripIdx ? STRIPINDEX_UINT16 : STRIPINDEX_NONE)
			.Wireframe(wireframe)
			.End())
		.End();

	if (inputParams.meshInstFormat.layout.numElem())
	{
		renderPipelineDesc.shaderVertexLayoutId = inputParams.meshInstFormat.formatId;

		Builder<VertexPipelineDesc> vertexPipelineBuilder(renderPipelineDesc.vertex);
		ArrayCRef<VertexLayoutDesc> vertexLayouts = inputParams.meshInstFormat.layout;
		for (int i = 0; i < vertexLayouts.numElem(); ++i)
		{
			const VertexLayoutDesc& layoutDesc = vertexLayouts[i];
			if (layoutDesc.stepMode == VERTEX_STEPMODE_INSTANCE)
			{
				ASSERT_MSG(inputParams.meshInstFormat.usedLayoutBits & (1 << i), "Instance buffer must be bound");
			}

			if (inputParams.meshInstFormat.usedLayoutBits & (1 << i))
				vertexPipelineBuilder.VertexLayout(layoutDesc);
		}
	}

	// setup render & shadowing parameters
	if (inputParams.depthTargetFormat != FORMAT_NONE)
	{
		if (polyOffsetEnable)
			g_matSystem->GetPolyOffsetSettings(renderPipelineDesc.depthStencil.depthBias, renderPipelineDesc.depthStencil.depthBiasSlopeScale);

		Builder<DepthStencilStateParams>(renderPipelineDesc.depthStencil)
			.DepthTestOn(depthTestEnable)
			.DepthWriteOn(depthWriteEnable)
			.DepthFormat(inputParams.depthTargetFormat);
	}

	{
		MultiSampleState& multiSample = renderPipelineDesc.multiSample;
		multiSample.count = inputParams.multiSampleCount;
		multiSample.mask = inputParams.multiSampleMask;
		multiSample.alphaToCoverage = inputParams.multiSampleAlphaToCoverage;
	}

	Builder<FragmentPipelineDesc> pipelineBuilder(renderPipelineDesc.fragment);
	if (onlyZ)
	{
		// leave empty entry point to disable fragment pipeline
		pipelineBuilder.ShaderEntry("");
	}
	else
	{
		BlendStateParams colorBlend;
		BlendStateParams alphaBlend;
		switch (m_blendMode)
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

		for (int i = 0; i < inputParams.colorTargetFormat.numElem(); ++i)
		{
			const ETextureFormat format = inputParams.colorTargetFormat[i];
			if (format == FORMAT_NONE)
				break;

			if(m_blendMode != SHADER_BLEND_NONE)
				pipelineBuilder.ColorTarget("CT", format, colorBlend, alphaBlend);
			else
				pipelineBuilder.ColorTarget("CT", format);
		}
	}
	pipelineBuilder.End();
}

// Creates render pipeline on a worker thread.
// It owns everything it uses, so the material and shader that requested it may be freed meanwhile.
class CBaseShader::PipelineCreatorJob : public IParallelJob
{
public:
	PipelineCreatorJob(IShaderAPI* renderAPI, const RenderPipelineDesc& pipelineDesc, const IGPUBindingLayoutPtr& layout)
		: IParallelJob(EqString::Format("PipelineCreator_%s", pipelineDesc.shaderName.ToCString()))
		, m_renderAPI(renderAPI)
		, m_pipelineDesc(pipelineDesc)
		, m_layout(layout)
	{}

	void Execute() override;

	Promise<IGPURenderPipelinePtr>	m_pipelinePromise;

protected:
	RenderPipelineDesc				m_pipelineDesc;
	IGPUBindingLayoutPtr			m_layout;
	IShaderAPI*						m_renderAPI;
};

void CBaseShader::PipelineCreatorJob::Execute()
{
	IGPURenderPipelinePtr renderPipeline = m_renderAPI->CreateRenderPipeline(m_pipelineDesc, m_layout);
	if (!renderPipeline)
	{
		m_pipelinePromise.SetError(-1, EqString::Format("%s cannot create render pipeline", GetName()));
		return;
	}
	m_pipelinePromise.SetResult(std::move(renderPipeline));
}

MatSysShaderPipelineCache& CBaseShader::GetPipelineCache() const
{
	if (MatSysShaderPipelineCache* cache = m_pipelineCache)
		return *cache;

	// shader holds one user of the cache until Unload
	Threading::CScopedWriteLocker lock(m_renderPipelinesLock);
	if (!m_pipelineCache)
		m_pipelineCache = &g_matSystem->AcquireRenderPipelineCache(GetNameHash());
	return *m_pipelineCache;
}

IGPUBindGroupPtr CBaseShader::GetSharedBindGroup(EBindGroupId bindGroupId, uint version) const
{
	MatSysShaderPipelineCache& cache = GetPipelineCache();

	Threading::CScopedReadLocker lock(cache.rwLock);
	const MatSysShaderPipelineCache::SharedBindGroup& shared = cache.sharedBindGroups[bindGroupId];
	if (version != COM_UINT_MAX && version != shared.version)
		return nullptr;
	return shared.bindGroup;
}

void CBaseShader::SetSharedBindGroup(EBindGroupId bindGroupId, IGPUBindGroup* bindGroup, uint version) const
{
	MatSysShaderPipelineCache& cache = GetPipelineCache();

	Threading::CScopedWriteLocker lock(cache.rwLock);
	MatSysShaderPipelineCache::SharedBindGroup& shared = cache.sharedBindGroups[bindGroupId];
	shared.bindGroup = IGPUBindGroupPtr(bindGroup);
	shared.version = version;
}

// Takes the result of asynchronous pipeline creation.
// Shader polls the future instead of being called back, so nothing references the shader from a job.
void CBaseShader::ResolvePendingPipeline(PipelineInfo& pipelineInfo)
{
	if (!pipelineInfo.pipelinePending)
		return;

	Threading::CScopedWriteLocker lock(m_renderPipelinesLock);
	if (!pipelineInfo.pipelinePending || !pipelineInfo.pipelineFuture.HasResult())
		return;

	if (!pipelineInfo.pipelineFuture.HasErrors())
		pipelineInfo.pipeline = pipelineInfo.pipelineFuture.GetResult();

	pipelineInfo.pipelineFuture = nullptr;
	pipelineInfo.pipelinePending = false;
}

const CBaseShader::PipelineInfo& CBaseShader::EnsureRenderPipeline(IShaderAPI* renderAPI, const PipelineInputParams& inputParams, uint pipelineId, bool onInit)
{
	using namespace Threading;

	PipelineInfo* lastPipelineInfo = Atomic::Load(m_lastPipelineInfo);
	if (lastPipelineInfo && lastPipelineInfo->pipelineId == pipelineId)
	{
		ResolvePendingPipeline(*lastPipelineInfo);
		return *lastPipelineInfo;
	}

	HOOK_TO_CVAR(r_showPipelineCacheMisses);
	HOOK_TO_CVAR(r_pipelineCacheDisable);

	PipelineInfoMap::Iterator it;

	{
		CScopedReadLocker lock(m_renderPipelinesLock);
		it = m_renderPipelines.find(pipelineId);
	}
	if (it)
	{
		PipelineInfo& foundPipelineInfo = *it;
		ResolvePendingPipeline(foundPipelineInfo);

		Atomic::Store(m_lastPipelineInfo, &foundPipelineInfo);
		return foundPipelineInfo;
	}

	{
		CScopedWriteLocker lock(m_renderPipelinesLock);
		it = m_renderPipelines.insert(pipelineId);
	}

	PipelineInfo& newPipelineInfo = *it;
	newPipelineInfo.pipelineId = pipelineId;
	newPipelineInfo.vertexLayoutId = inputParams.meshInstFormat.formatId;

	const bool usePipelineCache = r_pipelineCacheDisable->GetBool() == false;

	if (usePipelineCache)
	{
		MatSysShaderPipelineCache& pipelineCache = GetPipelineCache();

		MatSysShaderPipelineCache::Pipeline cachedPipeline;
		bool foundInCache = false;
		{
			CScopedReadLocker lock(pipelineCache.rwLock);
			auto cacheIt = pipelineCache.pipelines.find(pipelineId);
			if (cacheIt)
			{
				cachedPipeline = *cacheIt;
				foundInCache = true;
			}
		}

		if (foundInCache)
		{
			newPipelineInfo.pipeline = cachedPipeline.pipeline;
			newPipelineInfo.layout = cachedPipeline.layout;
			if (!newPipelineInfo.pipeline && cachedPipeline.future)
			{
				newPipelineInfo.pipelineFuture = cachedPipeline.future;
				newPipelineInfo.pipelinePending = true;
				ResolvePendingPipeline(newPipelineInfo);
			}

			Atomic::Store(m_lastPipelineInfo, &newPipelineInfo);
			return newPipelineInfo;
		}
	}

	// Create pipeline layout
	{
		// MatSystem shader by default defines three bind groups, which differ by the lifetime:
		//
		//	BINDGROUP_CONSTANT
		//		- Bind group data is never going to be changed during the life time of the material
		//	BINDGROUP_RENDERPASS
		//		- Bind group persists across single render pass
		//	BINDGROUP_TRANSIENT
		//		- Bind group is unique for each draw call

		BindingLayoutDesc bindingLayoutDesc;
		bindingLayoutDesc.name = GetName();

		FillBindGroupLayout_Constant(inputParams.meshInstFormat, bindingLayoutDesc.bindGroups.append());
		FillBindGroupLayout_RenderPass(inputParams.meshInstFormat, bindingLayoutDesc.bindGroups.append());
		FillBindGroupLayout_Transient(inputParams.meshInstFormat, bindingLayoutDesc.bindGroups.append());

		if (inputParams.meshInstProvider)
			inputParams.meshInstProvider->FillBindGroupLayoutDesc(bindingLayoutDesc.bindGroups.append());

		int shaderLayoutBindGroup = 0;
		int piplineLayoutIdx = 0;
		for (const BindGroupLayoutDesc& layout : bindingLayoutDesc.bindGroups)
 		{
			if (layout.entries.numElem() > 0)
				shaderLayoutBindGroup |= (1 << piplineLayoutIdx);
			++piplineLayoutIdx;
 		}

		if (shaderLayoutBindGroup)
			newPipelineInfo.layout = renderAPI->CreateBindingLayout(bindingLayoutDesc);
	}

	RenderPipelineDesc renderPipelineDesc;
	FillRenderPipelineDesc(inputParams, renderPipelineDesc);

	// create pipeline
	if (onInit || renderAPI->IsDeviceValidationActive())
	{
		newPipelineInfo.pipeline = renderAPI->CreateRenderPipeline(renderPipelineDesc, newPipelineInfo.layout);
		if (!newPipelineInfo.pipeline)
		{
			MsgError("Material %s produced error:\nShader %s cannot create render pipeline\n", this->m_material->GetName(), GetName());

			Atomic::Store(m_lastPipelineInfo, &newPipelineInfo);
			return newPipelineInfo;
		}

		if (usePipelineCache)
		{
			MatSysShaderPipelineCache& pipelineCache = GetPipelineCache();
			CScopedWriteLocker lock(pipelineCache.rwLock);

			MatSysShaderPipelineCache::Pipeline cachePipeline;
			cachePipeline.layout = newPipelineInfo.layout;
			cachePipeline.pipeline = newPipelineInfo.pipeline;
			pipelineCache.pipelines.insert(pipelineId, cachePipeline);
		}
	}
	else
	{
		PipelineCreatorJob* pipelineJob = PPNew PipelineCreatorJob(renderAPI, renderPipelineDesc, newPipelineInfo.layout);
		pipelineJob->InitJob();
		pipelineJob->DeleteOnFinish();

		Future<IGPURenderPipelinePtr> pipelineFuture = pipelineJob->m_pipelinePromise.CreateFuture();
		newPipelineInfo.pipelineFuture = pipelineFuture;
		newPipelineInfo.pipelinePending = true;

		if (usePipelineCache)
		{
			MatSysShaderPipelineCache& pipelineCache = GetPipelineCache();

			MatSysShaderPipelineCache::Pipeline cachePipeline;
			cachePipeline.layout = newPipelineInfo.layout;
			cachePipeline.future = pipelineFuture;

			CScopedWriteLocker lock(pipelineCache.rwLock);
			pipelineCache.pipelines.insert(pipelineId, cachePipeline);
		}

		// The callback only reports the result. It captures values, not the shader or material,
		// which may be freed before the job completes.
		EqString pipelineName;
#ifndef _RETAIL

#define BYTE_TO_BINARY_PATTERN "%c%c%c%c%c%c%c%c"
#define BYTE_TO_BINARY(byte)  \
((byte) & 0x80 ? '1' : '0'), \
((byte) & 0x40 ? '1' : '0'), \
((byte) & 0x20 ? '1' : '0'), \
((byte) & 0x10 ? '1' : '0'), \
((byte) & 0x08 ? '1' : '0'), \
((byte) & 0x04 ? '1' : '0'), \
((byte) & 0x02 ? '1' : '0'), \
((byte) & 0x01 ? '1' : '0')

		if (r_showPipelineCacheMisses->GetBool())
		{
			const int colorTargetFormat = inputParams.colorTargetFormat.numElem() ? inputParams.colorTargetFormat[0] : FORMAT_NONE;
			pipelineName = EqString::Format("%s-%s_" BYTE_TO_BINARY_PATTERN "-PT%d-DF%d-CF%d",
				GetName(), inputParams.meshInstFormat.name,
				BYTE_TO_BINARY(inputParams.meshInstFormat.usedLayoutBits),
				inputParams.primitiveTopology, inputParams.depthTargetFormat, colorTargetFormat);
		}
#undef BYTE_TO_BINARY_PATTERN
#undef BYTE_TO_BINARY
#endif // !_RETAIL

		pipelineFuture.AddCallback([materialName = EqString(m_material->GetName()), pipelineName, onInit](const FutureResult<IGPURenderPipelinePtr>& result) {
			if (result.IsError())
			{
				MsgError("Material %s produced error:\n%s\n", materialName.ToCString(), result.GetErrorMessage());
				return;
			}

			if (pipelineName.Length())
			{
				if (onInit)
					MsgInfo("Pre-create pipeline %s\n", pipelineName.ToCString());
				else
					MsgWarning("Render pipeline %s was not pre-created\n", pipelineName.ToCString());
			}
		});
		g_parallelJobs->GetJobMng(JOBMNG_BACKGROUND)->StartJob(pipelineJob);
	}

	Atomic::Store(m_lastPipelineInfo, &newPipelineInfo);
	return newPipelineInfo;
}

bool CBaseShader::SetupRenderPass(IShaderAPI* renderAPI, const PipelineInputParams& pipelineParams, ArrayCRef<RenderBufferInfo> uniformBuffers, const RenderPassContext& passContext, IMaterial* originalMaterial)
{
	const uint pipelineId = GetRenderPipelineId(pipelineParams);
	const PipelineInfo& pipelineInfo = EnsureRenderPipeline(renderAPI, pipelineParams, pipelineId, passContext.waitForPipelines);
	if (!pipelineInfo.pipeline)
		return false;

	const BindGroupSetupParams setupParams {
		uniformBuffers,
		pipelineInfo,
		passContext,
		originalMaterial,
		pipelineParams.meshInstProvider,
		pipelineId
	};

	passContext.recorder->SetPipeline(pipelineInfo.pipeline);

	for (int i = 0; i < BINDGROUP_COUNT; ++i)
	{
		const EBindGroupId bindGroupId = static_cast<EBindGroupId>(i);

		IGPUBindGroupPtr bindGroup = GetBindGroup(renderAPI, bindGroupId, setupParams);
		passContext.recorder->SetBindGroup(bindGroupId, bindGroup);
	}
	return true;
}

void CBaseShader::FillBindGroupLayout_Constant_Samplers(BindGroupLayoutDesc& bindGroupLayout) const
{
	Builder<BindGroupLayoutDesc>(bindGroupLayout)
		.Sampler(StringIdConst24("MaterialSampler"), 0, SHADERKIND_VERTEX | SHADERKIND_FRAGMENT, SAMPLERBIND_FILTERING);
}

void CBaseShader::FillBindGroup_Constant_Samplers(BindGroupDesc& bindGroupDesc) const
{
	Builder<BindGroupDesc>(bindGroupDesc)
		.Sampler(StringIdConst24("MaterialSampler"), SamplerStateParams(m_texFilter, m_texAddressMode));
}

IGPUBufferPtr CBaseShader::CreateAtlasBuffer(IShaderAPI* renderAPI) const
{
	struct {
		int entryCount{ 0 };
		int _pad[3];
		maVec4 entries[64]{ 0 };
	} atlasBufferData;

	// add default atlas entry
	atlasBufferData.entries[0] = maVec4(1.0f, 1.0f, 0.0f, 0.0f);

	const CTextureAtlas* atlas = m_material->GetAtlas();
	if (atlas)
	{
		for (const AtlasEntry& entry : atlas->GetEntries())
		{
			if (atlasBufferData.entryCount + 1 >= 64)
				break;
			atlasBufferData.entries[1 + atlasBufferData.entryCount++] = maVec4(entry.rect.GetSize(), entry.rect.leftTop);
		}
	}
	return renderAPI->CreateBuffer(BufferInfo(reinterpret_cast<ubyte*>(&atlasBufferData), sizeof(int) * 4 + sizeof(maVec4) * (1 + atlasBufferData.entryCount)), BUFFERUSAGE_STORAGE, "atlasRects");
}

void CBaseShader::InitShader(IShaderAPI* renderAPI)
{
	if (m_isInit)
		return;

	m_isInit = true;

	BuildPipelineShaderQuery(m_shaderQuery);
	
	EqString queryStr;
	for (const EqString& define : m_shaderQuery)
	{
		if (queryStr.Length())
			queryStr.Append("|");
		queryStr.Append(define);
	}
	m_shaderQueryId = StringId24(queryStr, true);

	// cache shader modules
	renderAPI->LoadShaderModules(GetName(), m_shaderQuery, "main");

#if 0 // Dawn allows PSO caching and it is quite fast. This entire code needed for first time init anyway.
	// TODO: more RT format variants
	ETextureFormat rtFormat = FORMAT_RGBA8;
	ETextureFormat depthFormat = g_matSystem->GetDefaultDepthBuffer()->GetFormat();

	// cache pipeline state objects
	ArrayCRef<int> supportedLayoutIds = GetSupportedVertexLayoutIds();
	for (const int layoutId : supportedLayoutIds)
	{
		const IVertexFormat* vertFormat = renderAPI->FindVertexFormatById(layoutId);
		if (!vertFormat)
			continue;

		MeshInstanceFormatRef instFormat;
		instFormat.name = vertFormat->GetName();
		instFormat.formatId = vertFormat->GetNameHash();
		instFormat.layout = vertFormat->GetFormatDesc();

		uint layoutMask = 0;
		for (int i = 0; i < instFormat.layout.numElem(); ++i)
			layoutMask |= (1 << i);

		// TODO: different variants of instFormat.usedLayoutBits
		instFormat.usedLayoutBits &= layoutMask;

		{
			PipelineInputParams pipelineInputParams(ArrayCRef(&rtFormat, 1), depthFormat, instFormat, PRIM_TRIANGLES, false);
			EnsureRenderPipeline(renderAPI, pipelineInputParams, true);
		}

		{
			PipelineInputParams pipelineInputParams(ArrayCRef(&rtFormat, 1), depthFormat, instFormat, PRIM_TRIANGLE_STRIP, false);
			EnsureRenderPipeline(renderAPI, pipelineInputParams, true);
		}

		{
			PipelineInputParams pipelineInputParams(ArrayCRef(&rtFormat, 1), depthFormat, instFormat, PRIM_TRIANGLES, true);
			EnsureRenderPipeline(renderAPI, pipelineInputParams, true);
		}

		{
			PipelineInputParams pipelineInputParams(ArrayCRef(&rtFormat, 1), depthFormat, instFormat, PRIM_TRIANGLE_STRIP, true);
			EnsureRenderPipeline(renderAPI, pipelineInputParams, true);
		}
	}
#endif
}

// Unload shaders, textures
void CBaseShader::Unload()
{
	if (m_pipelineCache)
		g_matSystem->ReleaseRenderPipelineCache(GetNameHash());
	m_pipelineCache = nullptr;
	m_lastPipelineInfo = nullptr;
	for (int i = 0; i < m_usedTextures.numElem(); ++i)
	{
		MatTextureProxy& texProxy = m_usedTextures[i];
		m_unloadedTextures.append(texProxy.Get());
		texProxy.Set(nullptr);
	}
	m_usedTextures.clear(true);
}

MatVarProxyUnk CBaseShader::GetMaterialVar(const char* paramName, const char* defaultValue) const
{
	return m_material->GetMaterialVar(paramName, defaultValue);
}

MatVarProxyUnk CBaseShader::FindMaterialVar(const char* paramName, bool allowGlobals) const
{
	MatStringProxy mv;

	// editor parameters are separate prefixed ones
	// this allows to have values of parameters that are represented in the game while alter rendering in editor.
	if (g_matSystem->GetConfiguration().editormode)
		mv = m_material->FindMaterialVar(_Es("editor.") + paramName);

	if (!mv.IsValid())
		mv = m_material->FindMaterialVar(paramName);

	// check if we want to use material system global var under that name
	// NOTE: they have to be valid always in order to link proxies
	if (allowGlobals && mv.IsValid() && *mv.Get() == '$')
		mv = g_matSystem->GetGlobalMaterialVarByName(((const char*)mv.Get())+1);

	return mv;
}

MatTextureProxy CBaseShader::FindTextureByVar(const char* paramName, bool errorTextureIfNoVar, int texFlags)
{
	MatStringProxy mv = FindMaterialVar(paramName);
	if(mv.IsValid()) 
	{
		ITexturePtr texture = g_matSystem->GetShaderAPI()->FindTexture(mv.Get());
		if (texture)
		{
			ASSERT_MSG((texture->GetFlags() & texFlags) == texFlags, "MatVar '%s' texture '%s' doesn't match required flags", paramName, texture->GetName());
		}
		AddManagedTexture(mv, texture);
	}
	else if(errorTextureIfNoVar)
		AddManagedTexture(mv, g_matSystem->GetErrorCheckerboardTexture((texFlags & TEXFLAG_CUBEMAP) ? TEXDIMENSION_CUBE : TEXDIMENSION_2D));

	return mv;
}

MatTextureProxy CBaseShader::LoadTextureByVar(const char* paramName, bool errorTextureIfNoVar, int texFlags)
{
	MatStringProxy mv = FindMaterialVar(paramName);

	if(mv.IsValid())
	{
		if (mv.Get().Length())
		{
			const int loadFlags = texFlags | TEXFLAG_LOAD_NULL_ON_ERROR;
			ITexturePtr texture = g_texLoader->LoadTextureFromFileSync(mv.Get(), SamplerStateParams(m_texFilter, m_texAddressMode), loadFlags, EqString::Format("Material %s var '%s'", m_material->GetName(), paramName));
			if (texture)
			{
				ASSERT_MSG((texture->GetFlags() & texFlags) == texFlags, "MatVar '%s' texture '%s' doesn't match required flags (%d != %d)", paramName, texture->GetName(), texture->GetFlags(), texFlags);
				AddManagedTexture(MatTextureProxy(mv), texture);
			}
		}
	}
	else if(errorTextureIfNoVar)
		AddManagedTexture(MatTextureProxy(mv), g_matSystem->GetErrorCheckerboardTexture((texFlags & TEXFLAG_CUBEMAP) ? TEXDIMENSION_CUBE : TEXDIMENSION_2D));

	return mv;
}

// get texture transformation from vars
maVec4 CBaseShader::GetTextureTransform(const MatVec2Proxy& transformVar, const MatVec2Proxy& scaleVar) const
{
	if (transformVar.IsValid() && scaleVar.IsValid())
		return maVec4(scaleVar.Get(), transformVar.Get());

	return maVec4(1, 1, 0, 0);
}

void CBaseShader::AddManagedTexture(MatTextureProxy var, const ITexturePtr& tex)
{
	if (!tex)
		return;

	var.Set(tex);
	m_usedTextures.append(var);
}

/*
template class MatVarProxy<GPUBufferView>;
template class MatVarProxy<ITexturePtr>;
template class MatVarProxy<EqString>;
template class MatVarProxy<int>;
template class MatVarProxy<float>;
template class MatVarProxy<Vector2D>;
template class MatVarProxy<Vector3D>;
template class MatVarProxy<Vector4D>;
template class MatVarProxy<Matrix3x3>;
template class MatVarProxy<Matrix4x4>;
*/