#include <nvrhi/nvrhi.h>
#include "core/core_common.h"

#include "NVRHIStates.h"
#include "NVRHIBuffer.h"
#include "NVRHIRenderAPI.h"
#include "../RenderWorker.h"
#include "NVRHIBackend.h"

void nvrhiFillSamplerDesc(const SamplerStateParams& samplerParams, nvrhi::SamplerDesc& rhiSamplerDesc)
{
	ASSERT(samplerParams.maxAnisotropy > 0);

	rhiSamplerDesc
		// comparison is disabled for a standard sampler, but the compare op must still be a valid enum
		.setComparisonFunc(samplerParams.compareFunc == COMPFUNC_NONE ? nvrhi::ComparisonFunc::Never : g_nvrhiCompareFunc[samplerParams.compareFunc])
		.setReductionType(samplerParams.compareFunc == COMPFUNC_NONE ? nvrhi::SamplerReductionType::Standard : nvrhi::SamplerReductionType::Comparison)
		.setAddressU(g_nvrhiAddressMode[samplerParams.addressU])
		.setAddressV(g_nvrhiAddressMode[samplerParams.addressV])
		.setAddressW(g_nvrhiAddressMode[samplerParams.addressW])
		.setMinFilter(samplerParams.minFilter != TEXFILTER_NEAREST)
		.setMagFilter(samplerParams.magFilter != TEXFILTER_NEAREST)
		.setMipFilter(samplerParams.mipmapFilter != TEXFILTER_NEAREST)
		.setMaxAnisotropy(rhiSamplerDesc.minFilter == TEXFILTER_NEAREST ? 1 : samplerParams.maxAnisotropy);
}

// D3D12 takes the element size of a structured buffer from the view: with a raw view AMD reads the element 0 for all indices.
// Vulkan views have no element size
static bool nvrhiIsStructuredBinding(const ShaderInfo::Binding& binding)
{
	return binding.structStride > 0 && CNVRHIRenderAPI::Instance.GetBackendType() == NVRHI_BACKEND_D3D12;
}

void nvrhiFillBindingDesc(const BindGroupDesc::Entry& bindGroupEntry, const ShaderInfo::Binding& binding, nvrhi::BindingSetDesc& rhiBindingSetDesc)
{
	nvrhi::IDevice* rhiDevice = CNVRHIRenderAPI::Instance.GetNVRHIDevice();

	const int bindingIndex = (CNVRHIRenderAPI::Instance.GetBackendType() == NVRHI_BACKEND_VULKAN) ? binding.index : binding.registerIdx;

	switch (bindGroupEntry.type)
	{
	case BINDENTRY_BUFFER:
	{
		ASSERT(binding.type == bindGroupEntry.type);
		// TODO: check buffer usage

		CNVRHIBuffer* buffer = static_cast<CNVRHIBuffer*>(bindGroupEntry.buffer.ptr);
		ASSERT_MSG(buffer, "NULL buffer for binding %d", bindGroupEntry.binding);

		nvrhi::IBuffer* rhiBuffer = buffer->GetNVRHIBufferHandle();
		ASSERT_MSG(rhiBuffer, "NULL buffer for binding %d (internal failure)", bindGroupEntry.binding);

		const int64 minAligment = binding.rangeType == BINDING_RANGE_CBV ?
			CNVRHIRenderAPI::Instance.GetCaps().minUniformBufferOffsetAlignment :
			CNVRHIRenderAPI::Instance.GetCaps().minStorageBufferOffsetAlignment;

		const int64 alignedSize = maMin(ALIGN(bindGroupEntry.buffer.size, minAligment), buffer->GetSize() - bindGroupEntry.buffer.offset);
		nvrhi::BufferRange bufferRange = bindGroupEntry.buffer.size < 0 ? nvrhi::EntireBuffer : nvrhi::BufferRange(bindGroupEntry.buffer.offset, alignedSize);

		const bool isStructured = nvrhiIsStructuredBinding(binding);
		ASSERT_MSG(!isStructured || bindGroupEntry.buffer.offset % binding.structStride == 0, "Offset %d of buffer %s is not a multiple of the shader structure size %d", (int)bindGroupEntry.buffer.offset, buffer->GetDbgName(), binding.structStride);

		auto rhiBindingSetItemDesc = nvrhi::BindingSetItem();
		switch (binding.rangeType)
		{
		case BINDING_RANGE_CBV:
			rhiBindingSetItemDesc = nvrhi::BindingSetItem::ConstantBuffer(bindingIndex, rhiBuffer, bufferRange);
			break;
		case BINDING_RANGE_SRV:
			rhiBindingSetItemDesc = isStructured ?
				nvrhi::BindingSetItem::StructuredBuffer_SRV(bindingIndex, rhiBuffer, nvrhi::Format::UNKNOWN, bufferRange, binding.structStride) :
				nvrhi::BindingSetItem::RawBuffer_SRV(bindingIndex, rhiBuffer, bufferRange);
			break;
		case BINDING_RANGE_UAV:
			rhiBindingSetItemDesc = isStructured ?
				nvrhi::BindingSetItem::StructuredBuffer_UAV(bindingIndex, rhiBuffer, nvrhi::Format::UNKNOWN, bufferRange, binding.structStride) :
				nvrhi::BindingSetItem::RawBuffer_UAV(bindingIndex, rhiBuffer, bufferRange);
			break;
		default:
			ASSERT_FAIL("Unsupported binding range %d", binding.rangeType);
		}
		rhiBindingSetDesc.addItem(rhiBindingSetItemDesc);
		break;
	}
	case BINDENTRY_SAMPLER:
	{
		ASSERT(binding.type == bindGroupEntry.type);
		ASSERT(binding.rangeType == BINDING_RANGE_SAMPLER);

		auto rhiSamplerDesc = nvrhi::SamplerDesc();
		nvrhiFillSamplerDesc(bindGroupEntry.sampler, rhiSamplerDesc);

		nvrhi::SamplerHandle rhiSampler = CNVRHIRenderAPI::Instance.GetRHISampler(bindGroupEntry.sampler);
		rhiBindingSetDesc.addItem(
			nvrhi::BindingSetItem()
			.Sampler(bindingIndex, rhiSampler)
		);
		break;
	}
	case BINDENTRY_STORAGETEXTURE:
	case BINDENTRY_TEXTURE:
	{
		// TODO: check texture usage
		
		CNVRHITexture* texture = static_cast<CNVRHITexture*>(bindGroupEntry.texture.ptr);
		ASSERT_MSG(texture, "NULL texture for binding %d", bindGroupEntry.binding);
		ASSERT_MSG(texture->GetNVRHITextureViewCount(), "Texture '%s' has no views", texture->GetName());

		const nvrhi::TextureSubresourceSet rhiSubResource = texture->GetNVRHITextureView(bindGroupEntry.texture.arraySlice);
		nvrhi::TextureDimension rhiDimension = bindGroupEntry.texture.arraySlice > 0 ? texture->GetNVRHIDimension() : nvrhi::TextureDimension::Unknown;

		if (rhiDimension == nvrhi::TextureDimension::TextureCube || rhiDimension == nvrhi::TextureDimension::TextureCubeArray)
			rhiDimension = nvrhi::TextureDimension::Texture2DArray;

		switch (binding.rangeType)
		{
		case BINDING_RANGE_SRV:
			rhiBindingSetDesc.addItem(
				nvrhi::BindingSetItem()
				.Texture_SRV(bindingIndex, texture->GetNVRHITextureHandle(), nvrhi::Format::UNKNOWN, rhiSubResource, rhiDimension)
			);
			break;
		case BINDING_RANGE_UAV:
			rhiBindingSetDesc.addItem(
				nvrhi::BindingSetItem()
				.Texture_UAV(bindingIndex, texture->GetNVRHITextureHandle(), nvrhi::Format::UNKNOWN, rhiSubResource, rhiDimension)
			);
			break;
		}
		break;
	}
	default:
		ASSERT_FAIL("Unsupported binding type %d", bindGroupEntry.type);
	}
}

void nvrhiFillBindingSetDesc(const BindGroupDesc& bindGroupDesc, const ShaderInfo& shaderInfo, ArrayCRef<int> shaderModuleIdxs, nvrhi::BindingSetDesc& rhiBindingSetDesc)
{
	int bindingsToResolve = 0;

	using BindingToEntry = std::pair<short, short>;
	FixedArray<BindingToEntry, 128> usedShaderBindingIdxs;
	uint usedShaderBindings[bitArray2Dword(2048)] {0};

	for (const int moduleIdx : shaderModuleIdxs)
	{
		if (moduleIdx < 0)
			continue;

		const ShaderInfo::Module& shaderModule = shaderInfo.modules[moduleIdx];
		ArrayCRef<int> bindingIds = shaderInfo.GetBindingIds(shaderModule);
		for (int i = 0; i < bindingIds.numElem(); ++i)
		{
			if (!shaderModule.usedBindings[i])
				continue;

			const int bindingIdx = bindingIds[i];
			if (BitArrayImpl::isTrue(usedShaderBindings, 2048, bindingIdx))
				continue;

			const ShaderInfo::Binding& binding = shaderInfo.bindings[bindingIdx];
			if (binding.descriptorSetIdx != bindGroupDesc.groupIdx)
				continue;

			++bindingsToResolve;

			const int entryIdx = arrayFindIndexF(bindGroupDesc.entries, [&](const BindGroupDesc::Entry& bindGroupEntry) {
				return bindGroupEntry.binding == binding.nameId;
			});

			if (entryIdx == -1)
				continue;

			BitArrayImpl::setTrue(usedShaderBindings, 2048, bindingIdx);
			usedShaderBindingIdxs.append(std::make_pair(bindingIdx, entryIdx));
		}
	}

	ASSERT(rhiBindingSetDesc.bindings.empty());
	rhiBindingSetDesc.bindings.reserve(usedShaderBindingIdxs.numElem());
	for (BindingToEntry bindingEntry : usedShaderBindingIdxs)
	{
		const ShaderInfo::Binding& binding = shaderInfo.bindings[bindingEntry.first];
		nvrhiFillBindingDesc(bindGroupDesc.entries[bindingEntry.second], binding, rhiBindingSetDesc);
	}

	ASSERT_MSG(bindGroupDesc.entries.numElem() >= bindingsToResolve, "Bad binding entry count: %d, expected %d", bindGroupDesc.entries.numElem(), bindingsToResolve);
	ASSERT_MSG(usedShaderBindingIdxs.numElem() == bindingsToResolve, "Incorrect binding ids, resolved: %d, expected %d", usedShaderBindingIdxs.numElem(), bindingsToResolve);
}

void CNVRHIBindingLayout::FillBindingSetDescByLayoutMap(const BindGroupDesc& bindGroupDesc, const ShaderInfo& shaderInfo, ArrayCRef<int> shaderModuleIdxs, nvrhi::BindingSetDesc& rhiBindingSetDesc) const
{
	int bindingsToResolve = 0;
	uint usedShaderBindings[bitArray2Dword(2048)]{ 0 };

	ASSERT(rhiBindingSetDesc.bindings.empty());
	rhiBindingSetDesc.bindings.reserve(bindGroupDesc.entries.numElem());

	const BindGroupLayoutOrder& layoutOrder = m_layoutOrder[bindGroupDesc.groupIdx];

	// find binding in shader module
	for (const int moduleIdx : shaderModuleIdxs)
	{
		if (moduleIdx < 0)
			continue;

		const ShaderInfo::Module& shaderModule = shaderInfo.modules[moduleIdx];

		ArrayCRef<int> bindingIds = shaderInfo.GetBindingIds(shaderModule);
		for (int i = 0; i < bindingIds.numElem(); ++i)
		{
			if (!shaderModule.usedBindings[i])
				continue;

			const int bindingIdx = bindingIds[i];
			if (BitArrayImpl::isTrue(usedShaderBindings, 2048, bindingIdx))
				continue;

			const ShaderInfo::Binding& binding = shaderInfo.bindings[bindingIdx];
			if (binding.descriptorSetIdx != bindGroupDesc.groupIdx)
				continue;

			const int layoutBindingIdx = arrayFindIndexF(layoutOrder, [&](const CNVRHIBindingLayout::EntryId& entryId) {
				return binding.nameId == entryId.nameId;
			});

			if (layoutBindingIdx == -1)
				continue;

			++bindingsToResolve;

			if ((layoutOrder[layoutBindingIdx].visibility & shaderModule.kind) == 0)
				continue;

			const int entryIdx = arrayFindIndexF(bindGroupDesc.entries, [&](const BindGroupDesc::Entry& entry) {
				return entry.binding == binding.nameId;
			});

			if (entryIdx == -1)
				continue;

			BitArrayImpl::setTrue(usedShaderBindings, 2048, bindingIdx);
			nvrhiFillBindingDesc(bindGroupDesc.entries[entryIdx], shaderInfo.bindings[bindingIdx], rhiBindingSetDesc);
		}
	}

	ASSERT_MSG(bindGroupDesc.entries.numElem() >= bindingsToResolve, "Bad binding entry count: %d, expected %d", bindGroupDesc.entries.numElem(), bindingsToResolve);
	ASSERT_MSG(BitArrayImpl::numTrue(usedShaderBindings, 2048) == bindingsToResolve, "Incorrect binding ids, resolved: %d, expected %d", BitArrayImpl::numTrue(usedShaderBindings, 2048), bindingsToResolve);
}

static void nvrhiAddBindingToLayout(nvrhi::BindingLayoutDesc& layoutDesc, const ShaderInfo::Binding& binding)
{
	const int bindingIndex = (CNVRHIRenderAPI::Instance.GetBackendType() == NVRHI_BACKEND_VULKAN) ? binding.index : binding.registerIdx;

	switch (binding.type)
	{
	case BINDENTRY_BUFFER:
		switch (binding.rangeType)
		{
		case BINDING_RANGE_CBV:
			layoutDesc.addItem(nvrhi::BindingLayoutItem::ConstantBuffer(bindingIndex));
			break;
		case BINDING_RANGE_SRV:
			layoutDesc.addItem(nvrhiIsStructuredBinding(binding) ? nvrhi::BindingLayoutItem::StructuredBuffer_SRV(bindingIndex) : nvrhi::BindingLayoutItem::RawBuffer_SRV(bindingIndex));
			break;
		case BINDING_RANGE_UAV:
			layoutDesc.addItem(nvrhiIsStructuredBinding(binding) ? nvrhi::BindingLayoutItem::StructuredBuffer_UAV(bindingIndex) : nvrhi::BindingLayoutItem::RawBuffer_UAV(bindingIndex));
			break;
		}
		break;
	case BINDENTRY_SAMPLER:
		layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(bindingIndex));
		break;
	case BINDENTRY_TEXTURE:
		layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(bindingIndex));
		break;
	case BINDENTRY_STORAGETEXTURE:
		if (binding.rangeType == BINDING_RANGE_SRV)
			layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(bindingIndex));
		else
			layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(bindingIndex));
		break;
	}
}

void nvrhiCreateBindingLayouts(const ShaderInfo& shaderInfo, const CNVRHIBindingLayout* bindingLayout, ArrayCRef<int> shaderModuleIdxs, nvrhi::ShaderType rhiShaderType, NVRHIBindingLayoutList& rhiBindingLayouts)
{
	uint usedShaderBindings[bitArray2Dword(2048)] {0};
	FixedArray<short, 128> usedShaderBindingIdxs;

	static thread_local Map<int, int> bindingNamesToIdx{ PP_SL };
	bindingNamesToIdx.clear();

#ifdef USE_ASSERTS
	// used ranges and registers
	static thread_local Set<uint> usedRegisters{ PP_SL };
	usedRegisters.clear();
#endif

	// create shader binding layouts
	int maxBindGroupIdx = -1;
	{
		for (const int moduleIdx : shaderModuleIdxs)
		{
			if (moduleIdx < 0)
				continue;

			const ShaderInfo::Module& shaderModule = shaderInfo.modules[moduleIdx];
			ArrayCRef<int> bindingIds = shaderInfo.GetBindingIds(shaderModule);
			for (int i = 0; i < bindingIds.numElem(); ++i)
			{
				if (!shaderModule.usedBindings[i])
					continue;

				const int bindingIdx = bindingIds[i];
				if (BitArrayImpl::isTrue(usedShaderBindings, 2048, bindingIdx))
					continue;

				const ShaderInfo::Binding& binding = shaderInfo.bindings[bindingIdx];
				maxBindGroupIdx = maMax(maxBindGroupIdx, binding.descriptorSetIdx);

#ifdef USE_ASSERTS
				const int registerId = binding.rangeType | (binding.registerIdx << 2);
				if (usedRegisters.find(registerId))
				{
#ifdef DEBUG_SHADER_BINDINGS
					ASSERT_FAIL("Pipeline %s has binding %s registers overlapping between Vertex & Fragment stages, please merge shader bindings in one file\n", shaderInfo.shaderName.ToCString(), binding.name.ToCString());
#else
					ASSERT_FAIL("Pipeline %s has binding registers overlapping between Vertex & Fragment stages, please merge shader bindings in one file\n", shaderInfo.shaderName.ToCString());
#endif
					break;
				}
				usedRegisters.insert(registerId);
#endif

				BitArrayImpl::setTrue(usedShaderBindings, 2048, bindingIdx);
				usedShaderBindingIdxs.append(bindingIdx);
				bindingNamesToIdx.insert(binding.nameId, bindingIdx);
			}
		}
	}

	if (maxBindGroupIdx >= 0)
	{
		FixedArray<nvrhi::BindingLayoutDesc, nvrhi::c_MaxBindingLayouts> rhiBindingLayoutDescList;
		rhiBindingLayoutDescList.setNum(maxBindGroupIdx + 1);

		if (CNVRHIRenderAPI::Instance.GetBackendType() == NVRHI_BACKEND_VULKAN)
		{
			static const nvrhi::VulkanBindingOffsets zeroOffsets = { 0, 0, 0, 0 };
			int bindGroupIdx = 0;
			for (nvrhi::BindingLayoutDesc& rhiDesc : rhiBindingLayoutDescList)
			{
				rhiDesc
					.setRegisterSpaceAndDescriptorSet(bindGroupIdx)
					.setBindingOffsets(zeroOffsets);
				bindGroupIdx++;
			}
		}

		if (bindingLayout)
		{
			// validate provided binding layout and order bindings in it's way
			for (ArrayCRef<CNVRHIBindingLayout::EntryId> layoutOrder : bindingLayout->m_layoutOrder)
			{
				for (const CNVRHIBindingLayout::EntryId entryId : layoutOrder)
				{
					auto it = bindingNamesToIdx.find(entryId.nameId);
					if (!it)
						continue;

					const ShaderInfo::Binding& binding = shaderInfo.bindings[*it];
					nvrhiAddBindingToLayout(rhiBindingLayoutDescList[binding.descriptorSetIdx], binding);
				}
			}
		}
		else
		{
			for (short bindingIdx : usedShaderBindingIdxs)
			{
				const ShaderInfo::Binding& binding = shaderInfo.bindings[bindingIdx];
				nvrhiAddBindingToLayout(rhiBindingLayoutDescList[binding.descriptorSetIdx], binding);
			}
		}

		for (nvrhi::BindingLayoutDesc& rhiDesc : rhiBindingLayoutDescList)
		{
			rhiDesc.setVisibility(rhiShaderType);
			rhiBindingLayouts.append(CNVRHIRenderAPI::Instance.GetRHIBindingLayout(rhiDesc));
		}
	}
}

void nvrhiFillBindingSets(const ShaderInfo& shaderInfo, ArrayCRef<int> shaderModuleIdxs, ArrayCRef<CNVRHIBindGroupPtr> bindings, const uint pipelineId, ArrayCRef<nvrhi::BindingLayoutHandle> rhiBindingLayouts, nvrhi::BindingSetVector& rhiBindingSets)
{
	nvrhi::IDevice* nvrhiDevice = CNVRHIRenderAPI::Instance.GetNVRHIDevice();
	for (CNVRHIBindGroup* bindGroup : bindings)
	{
		if (!bindGroup)
			continue;

		auto bindingSetIt = bindGroup->m_rhiBindingSets.begin();
		if (bindGroup->m_bindingLayout)
		{
			bindingSetIt = bindGroup->m_rhiBindingSets.find(pipelineId);
			if (!bindingSetIt)
			{
				const BindGroupDesc& bindGroupDesc = bindGroup->m_bindGroupDesc;
				nvrhi::IBindingLayout* rhiBindingLayout = rhiBindingLayouts[bindGroupDesc.groupIdx];

				// we need to create binding set for this shader using provided layout
				auto rhiBindingSetDesc = nvrhi::BindingSetDesc();
				bindGroup->m_bindingLayout->FillBindingSetDescByLayoutMap(bindGroupDesc, shaderInfo, shaderModuleIdxs, rhiBindingSetDesc);

				// pipelines with the same layout and bindings (e.g. instanced and non-instanced permutations) share the binding set
				nvrhi::BindingSetHandle rhiBindSet;
				for (auto it = bindGroup->m_rhiBindingSets.begin(); !it.atEnd(); ++it)
				{
					nvrhi::IBindingSet* rhiExistingSet = *it;
					if (rhiExistingSet->getLayout() == rhiBindingLayout && *rhiExistingSet->getDesc() == rhiBindingSetDesc)
					{
						rhiBindSet = rhiExistingSet;
						break;
					}
				}

				if (!rhiBindSet)
					rhiBindSet = nvrhiDevice->createBindingSet(rhiBindingSetDesc, rhiBindingLayout);

				if (!rhiBindSet)
				{
					ASSERT_FAIL("Failed to create binding set for shared bind group %s\n", bindGroupDesc.name.ToCString());
					continue;
				}
				bindingSetIt = bindGroup->m_rhiBindingSets.insert(pipelineId, rhiBindSet);
			}
		}

		rhiBindingSets.push_back(*bindingSetIt);
	}
}

CNVRHIRenderPipeline::~CNVRHIRenderPipeline()
{
	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Decrement(stats.pipelines);
}

CNVRHIRenderPipeline::CNVRHIRenderPipeline()
{
	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.pipelines);
}

CNVRHIComputePipeline::~CNVRHIComputePipeline()
{
	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Decrement(stats.pipelines);
}

CNVRHIComputePipeline::CNVRHIComputePipeline()
{
	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.pipelines);
}

CNVRHIBindGroup::~CNVRHIBindGroup()
{
	for (const BindGroupDesc::Entry& entry : m_bindGroupDesc.entries)
	{
		switch (entry.type)
		{
		case BINDENTRY_BUFFER:
			entry.buffer.ptr->Ref_Drop();
			break;
		case BINDENTRY_STORAGETEXTURE:
		case BINDENTRY_TEXTURE:
			entry.texture.ptr->Ref_Drop();
			break;
		}
	}

	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Decrement(stats.bindGroups);
}

CNVRHIBindGroup::CNVRHIBindGroup()
{
	ShaderAPIStats& stats = CNVRHIRenderAPI::Instance.GetStatsMutable();
	Atomic::Increment(stats.bindGroups);
}

void CNVRHIBindGroup::MakeResourceRefs(const BindGroupDesc& sourceDesc)
{
	m_bindGroupDesc.name = sourceDesc.name;
	m_bindGroupDesc.groupIdx = sourceDesc.groupIdx;
	m_bindGroupDesc.entries.reserve(sourceDesc.entries.numElem());
	for (const BindGroupDesc::Entry& entry : sourceDesc.entries)
	{
		switch (entry.type)
		{
		case BINDENTRY_BUFFER:
			entry.buffer.ptr->Ref_Grab();
			break;
		case BINDENTRY_STORAGETEXTURE:
		case BINDENTRY_TEXTURE:
			entry.texture.ptr->Ref_Grab();
			break;
		}
		m_bindGroupDesc.entries.append(entry);
	}
}