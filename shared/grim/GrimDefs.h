#pragma once
#include "materialsystem1/renderers/ShaderAPICaps.h"
#include "materialsystem1/RenderDefs.h"

#if !defined(_PROFILE) && !defined(_RETAIL)
#define GRIM_INSTANCES_DEBUG_ENABLED
#endif

class IMaterial;
using IMaterialPtr = CRefPtr<IMaterial>;

class IGPUBuffer;
using IGPUBufferPtr = CRefPtr<IGPUBuffer>;

enum EPrimTopology : uint8;
enum EIndexFormat : uint8;

using GRIMArchetype = int;
using GRIMInstanceRef = int;

static constexpr GRIMArchetype	GRIM_INVALID_ARCHETYPE = -1;
static constexpr int			GRIM_MAX_INSTANCE_LODS = 8;
static constexpr int			GRIM_INSTANCE_MAX_VERTEX_STREAMS = MAX_VERTEXSTREAM - 1;
static constexpr int			GRIM_INSTANCE_MAX_COMPONENTS = 8;
static constexpr int			GRIM_GRID_INSTANCE_SLOT_COUNT = 64;	// instance slots in a block of a grid cell, the grid filter work group size

// updates GRIM pools: archetype buffers of the renderer, grid instance blocks of the allocator
static constexpr char			GRIM_SHADERNAME_PREPARE_INSTANCE_POOLS[] = "InstancePreparePools";

struct GRIMArchetypeDesc
{
	struct Batch
	{
		IMaterialPtr	material;
		EPrimTopology	primTopology{};
		int			firstIndex{ 0 };
		int			indexCount{ 0 };
		
	};

	struct LodInfo
	{
		int			firstBatch{ 0 };
		int			batchCount{ 0 };
		float		distance{ 0.0f };
	};

	GPUBufferView			vertexBuffers[GRIM_INSTANCE_MAX_VERTEX_STREAMS];
	GPUBufferView			indexBuffer;
	MeshInstanceFormatRef	meshInstanceFormat;
	Array<Batch>			batches{ PP_SL };
	Array<LodInfo>			lods{ PP_SL };
	EqString				name;

	EIndexFormat			indexFormat;
};