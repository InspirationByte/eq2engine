#pragma once

#include "grim/GrimInstanceAllocator.h"
#include "grim/GrimBaseRenderer.h"

enum EGPUInstanceComponentId : int
{
	GPUINST_PROP_ID_TRANSFORM = 0,
	GPUINST_PROP_ID_SCALE,
};

struct InstTransform
{
	DEFINE_GPU_BUFFER_INSTANCE_COMPONENT(GPUINST_PROP_ID_TRANSFORM, InstTransform);

	maQuat	orientation{ qidentity };
	maVec3	position{ vec3_zero };
	float		boundingSphere{ 1.0f };
};

struct InstScale
{
	DEFINE_GPU_BUFFER_INSTANCE_COMPONENT(GPUINST_PROP_ID_SCALE, InstScale);
	maVec3	scale{ 1.0f };
	float		pad{ 0.0f };
};

struct DemoRenderState : public GRIMRenderState
{
	maVec3		viewPos;
	maVolume			frustum;
	IGPUBufferPtr	viewParamsBuffer;
};

using DemoGRIMInstanceAllocator = GRIMInstanceAllocator<InstTransform, InstScale>;

class DemoGRIMRenderer : public GRIMBaseRenderer
{
public:
	DemoGRIMRenderer(DemoGRIMInstanceAllocator& instAlloc);
	void	Init();

	void	FillBindGroupLayoutDesc(BindGroupLayoutDesc& bindGroupLayout) const;
	void	GetInstancesBindGroup(int bindGroupIdx, IGPUBindingLayout* pipelineLayout, IGPUBindGroupPtr& outBindGroup, uint& lastUpdateToken) const;

	void	VisibilityCullInstances_Compute(IntermediateState& intermediate);
	void	VisibilityCullInstances_Software(IntermediateState& intermediate);

	bool	CullInstance_Software(const GRIMRenderState& renderState, const GPUInstanceInfo& instInfo, float& outViewDistanceSqr) const;

	static DemoGRIMInstanceAllocator&	GetAllocator();
	static DemoGRIMRenderer&			Get();
};

const VertexLayoutDesc& GetGPUInstanceVertexLayout();

void DemoInstManagerDebugDrawUI(bool& open);

