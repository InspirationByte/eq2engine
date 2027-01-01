# GRIM overview — `shared/grim`

**GRIM — GPU-driven Rendering and Instance Manager** (`grimLib`). It keeps per-instance data in GPU
buffers and renders large numbers of instanced meshes. Filtering, visibility culling, LOD selection
and the building of indirect draw commands all run in compute shaders. The CPU only uploads
changed data and records indirect draws: one multi-draw per run of mesh batches when the RHI
supports it, otherwise one `DrawIndexedIndirect` per batch.

| File | Contents |
|---|---|
| `GrimDefs.h` | Handle types (`GRIMArchetype`, `GRIMInstanceRef`), limits, `GRIMArchetypeDesc` |
| `GrimInstanceAllocator.h/.cpp` | `GRIMBaseInstanceAllocator`, `GRIMInstanceAllocator<Components...>` — instances and their components |
| `GrimSpatialGrid.h/.cpp` | `GRIMSpatialGrid` — loose XZ grid of instances in GPU instance blocks, owned by the allocator |
| `GrimComponentPool.h` | Component pools and the component definition macros |
| `GrimSynchronizedPool.h/.cpp` | `GRIMSyncrhronizedPool<T>` — CPU array mirrored to a GPU buffer or texture |
| `GrimBaseRenderer.h/.cpp` | `GRIMBaseRenderer` — archetypes, compute passes, drawing; `GRIMInstanceDebug` ImGui UI |

`grimLib` uses `renderUtilLib` and ImGui. Usage example: `samples/GPUDriven` (see
[below](#example--samplesgpudriven)). GRIM works through the RHI (`IShaderAPI`) and the material
system (see [public_rendering_overview.md](public_rendering_overview.md)).

## Concepts

| Term | Meaning |
|---|---|
| **Archetype** | What to draw: vertex and index buffers, a vertex format with an instance stream, and up to `GRIM_MAX_INSTANCE_LODS` (8) LODs. Each LOD is a list of batches (index range + material + topology). An EGF model with a set of body groups and a skin becomes one archetype. |
| **Instance** | One object to draw: an archetype id, a group mask and a *root* — indices of its components. |
| **Component** | A piece of per-instance data (transform, scale, ...) stored in its own pool, so instances only allocate what they use. Up to `GRIM_INSTANCE_MAX_COMPONENTS` (8) component types. |
| **Render state** (`GRIMRenderState`) | Per view: buffers with the visible instance ids and indirect draw commands. One for each camera or pass that culls on its own. |

On the GPU side:

```
instance i ──► archetypeIds[i], groupMasks[i]
          └──► instRoots[i].components[COMPONENT_ID] ──► inst<Component>s[idx]

archetype a ──► drawLodsList[a].firstLodInfo ──► GPULodInfo (distance, firstBatch, next)
                                                 └──► GPUIndexedBatch (firstIndex, indexCount, cmdIdx, next)
```

## Components and the instance allocator

A component is a plain struct with a definition macro. The matching shader struct must have the
same layout.

```cpp
// header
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

using MyInstanceAllocator = GRIMInstanceAllocator<InstTransform, InstScale>;

// source file: component update shader (see "Shaders")
INIT_GPU_INSTANCE_COMPONENT(InstTransform, "InstanceUtils")
INIT_GPU_INSTANCE_COMPONENT(InstScale, "InstanceUtils")
```

| Macro | Pool | Storage |
|---|---|---|
| `DEFINE_GPU_BUFFER_INSTANCE_COMPONENT(ID, Name)` | `GRIMBufferComponentPool` | Storage buffer synced to the GPU |
| `DEFINE_GPU_TEXTURE_INSTANCE_COMPONENT(ID, Name, Format, SizeX, SizeY)` | `GRIMTextureComponentPool` | Texture array (one layer per item), storage or sampled |
| `DEFINE_INSTANCE_COMPONENT(ID, Name)` | `GRIMComponentPool` | CPU only, not synced |
| `INIT_GPU_INSTANCE_COMPONENT[_EX](Name, UpdateShaderName[, initial, extend])` | | Defines the pool size (default 3072 / 1024) and creates the update compute pipeline from shader `UpdateShaderName`, variant `Name` |
| `INIT_INSTANCE_COMPONENT[_EX](Name[, initial, extend])` | | The same for CPU-only components |

Allocator API (`GRIMInstanceAllocator<...>`):

- `Initialize(instanceShaderName, instancesReserve)` / `Shutdown()`. The shader name is the
  update shader for roots and `int` arrays (variants `InstRoot`, `InstInt`).
- `AddInstance<TComps...>(archetype)` — allocates an instance and the listed components; returns
  the instance id. `AddTempInstance` — the same, but the instance is freed by the next
  `SyncInstances` (at most 128 at a time).
- `Set(instanceId, values...)` — writes component values; unchanged values (compared with
  `memcmp`) are not uploaded again. Components the instance does not have are skipped.
- `Add<TComp>(id)`, `Remove<TComp>(id)`, `Has<TComp>(id)`.
- `SetArchetype(id, archetype)` (body group changes etc.), `SetGroupMask(id, mask)`,
  `FreeInstance(id)`, `FreeInstances(ids)` (many at once under one lock, all ids must be valid),
  `FreeAll(dealloc, reserve)`.
- `SyncInstances(cmdRecorder)` — uploads changes: grows GPU buffers when needed and runs the
  update pipelines for the changed items, updates the [spatial grid](#spatial-grid). Call it once
  per frame before drawing.
- `GetGrid()` — the `GRIMSpatialGrid` of the instances, see [Spatial grid](#spatial-grid).
- GPU buffers: `GetRootBuffer()`, `GetInstanceArchetypesBuffer()`, `GetInstanceGroupMaskBuffer()`,
  `GetComponentPool<T>().GetBuffer()` / `.GetTexture()`. They are re-created when they grow, so
  rebuild bind groups when `GetBufferUpdateToken()` changes.

Reserved values:

- Instance 0 and item 0 of every pool are defaults created at construction. An instance without a
  component points to item 0 and reads its default value (`TComp{}`).
- `COM_UINT_MAX` marks the components of a freed instance; a freed instance has archetype
  `GRIM_INVALID_ARCHETYPE` and is skipped by the filter pass.
- Group mask `0` means "always drawn"; the default mask is `COM_UINT_MAX`.

The allocator and the pools guard their data with read-write locks, so instances can be added and
updated from worker threads, also while `SyncInstances` runs: a pool holds its write lock for its
entire `Sync`, a change made after that is uploaded by the next one. `SyncInstances` itself runs in
one thread at a time, temporary instances must not be added while it runs.
Every pool marks its changes and its `Sync` with `MT_WRITE`
([framework_multithreading.md](framework_multithreading.md)): using a pool from two threads without
a lock asserts.

## Spatial grid

The allocator can sort instances into a 2D grid on the XZ plane, so that the filter pass of a view
runs only over instances of the visible cells instead of all instance slots. The grid is the
`GRIMSpatialGrid` class (`allocator.GetGrid()`); it knows only instance ids and gets their state
and bounds from the callback passed to `GRIMSpatialGrid::Sync` (`INSTANCE_FREE`,
`INSTANCE_UNBOUNDED`, `INSTANCE_BOUNDED`). It keeps the cell, block and slot of every instance itself.
The renderer synchronizes the grid in `SyncArchetypes` with `allocator.SyncGrid`, which runs
`Sync` under the allocator read lock with a callback that frees instance 0 and freed instances and
takes the bounds from the renderer.

- `GetGrid().SetCellSize(size)` turns the grid on (`size > 0`) or off; the change is applied by the
  next `SyncGrid`, which then puts all instances into the grid again. It is off by default.
- The bounds come from the virtual `GRIMBaseRenderer::GetInstanceGridBounds(instanceId, bounds)`
  of the renderer implementation, which knows its components (for example the same bounds as its
  cull). An instance without bounds (default: `false`) goes to cell 0, which is never culled.
  The components these bounds are read from declare `INSTANCE_COMPONENT_UPDATES_GRID` after their
  `DEFINE_*_INSTANCE_COMPONENT` (`UPDATES_GRID`, checked by `GRIMComponentUpdatesGrid<T>`).
- The cell is chosen by the center of the instance bounds; the cell bounds are the union of the
  bounds of its instances (a loose grid, an instance is in one cell only). Cell bounds only grow
  while the cell has instances.
- The grid is unbounded (open world): cells live in a `GRIMSyncrhronizedPool<GRIMSpatialGrid::Cell>`
  (`GetCells`, `GetCellsBuffer`, the `GRIMGridCell` variant of `InstancePreparePools`) and a map from
  the packed cell coordinates to the cell slot. A cell is created by its first instance and freed
  with its last one (cell 0 stays); free cell slots and instance blocks are reused. A freed cell is
  uploaded empty, so the GPU can walk all cell slots.
- Each cell keeps its instances in a linked list of instance blocks of
  `GRIM_GRID_INSTANCE_SLOT_COUNT` (64) instance ids (`Cell::firstBlock`, `InstanceBlock::next`).
  The first block of the list is the one being filled, all others are full. The blocks are items of
  a `GRIMSyncrhronizedPool<GRIMSpatialGrid::InstanceBlock>` (`GetInstanceBlocks`,
  `GetInstanceBlocksBuffer`): a block is taken from the pool and put first when the first block is
  full, and returned when it is empty; changed blocks are uploaded by the pool with the
  `GRIMGridInstanceBlock` variant of `InstancePreparePools`. Removing an instance moves the last
  instance of the cell (in the first block) into its slot, so a change of the cell changes one or
  two blocks.
- A `Set` that changes a value of an `UPDATES_GRID` component, `Add` and `Remove` of such a
  component, `AllocInstance` and `FreeInstance` mark the instance with
  `GRIMSpatialGrid::MarkUpdated` (under the grid mutex: marks only write, they come from many
  threads, `Set` runs under the allocator read lock). The `AllocInstance` mark places instances that
  keep default values or have no grid components. `SyncGrid` takes the marks at once and
  recomputes the cells of the marked instances only. Grid data (`GetCells`, `GetInstanceBlocks`) is
  valid between `SyncGrid` calls.
  `FindCell(GetCellCoord(pos))` finds a cell by position; `GetMaxHalfExtent` is the
  largest XZ half size of the instance bounds (until the grid is reset), so cell bounds leave the cell
  square by at most this distance.

During `PrepareDraw` the filter pass first calls the virtual `CullGridCells_Compute`. It appends the
instance blocks of the visible cells (block index, instance count) to
`GRIMRenderState::visibleGridBlocksBuffer` and counts them in
`GRIMRenderState::gridBlocksCountBuffer` (`GRIMGridBlocksCount`: the number of blocks with dispatch
y and z set to 1, then tested cells, visible cells and their instances; the renderer zeroes it before
the call). The filter pass runs the `FilterGrid` variant with one work group per block, dispatched
indirectly from the count. The application replaces the pass with a GPU one (the world renderer of
the game: the `InstancesCullGridCells` shader); the default `CullGridCells_Compute` and software mode
select the cells on the CPU with `CollectGridBlocks`, which uploads the same buffers. The GPU pass
receives the cell count of the pool slots and walks all of them; it must give the same result as
the CPU selection below.

`CollectGridBlocks`: when
`GetGridView(renderState, viewPos, maxDistance)` returns true (default: false), the cells are walked
as a spiral around the view cell (`SpiralIterator`), looked up by their coordinates. The walk ends at the ring that is farther than `maxDistance` plus
`GetMaxHalfExtent`; when the rings hold more cells than the grid has, all cells are walked
instead. A cell whose bounds are farther than `maxDistance` from `viewPos` is skipped. The other
cells are tested with `IsGridCellVisible(renderState, bounds)` (default: always visible; the
application overrides it with its frustum and occluder tests). Cell 0 (instances without grid
bounds) is always taken. The cell test must be conservative: a cell is rejected only if every
instance in it would be rejected by the cull pass.

The cull and `FillInstanceIds` passes are dispatched indirectly: the `CalcWorkGroups` variant
(`CalcIndirectWorkGroups`) turns the count of the filter result and of the cull result into the
work groups in separate buffers, `GRIMRenderState::cullDispatchArgsBuffer` (the application cull
pass dispatches from it) and `fillDispatchArgsBuffer`. A pass reads its count, so the count buffer
can not be its indirect arguments: NVRHI keeps one state of a buffer in a dispatch. The grid counts are
copied to the head of the draw invocations readback for the debug UI.

The filter result count is a buffer of its own (`filteredInstancesCountBuffer`), next to the instance
infos of `filteredInstancesBuffer`: the filter writes both, and D3D11 (WebGPU) can not bind one buffer
to two UAV slots of a pass. The cull pass reads the count from it directly, as a uniform buffer: Dawn
allows 10 storage buffers per shader stage and the cull pass uses all of them. The instance infos are not
cleared, every pass after the filter reads only the instances below the count.

The bind groups of the per view buffers are kept between frames in `GRIMRenderState::bindGroups`
(`GRIMCachedBindGroup`): a group is created again only when its pipeline or one of its buffer views
changes, because creating a bind group allocates the descriptors of the RHI binding set. A cached
group keeps references to its buffers, so a released buffer pointer is never taken for a new buffer.

## Archetypes

```cpp
// from an EGF model: body groups as a bit mask (must not be 0), skin index
GRIMArchetype arch = renderer.CreateStudioDrawArchetype(geom, instVertexFormat, bodyGroupFlags, skinIdx);

// from own buffers (GPUBufferView, can be parts of one buffer)
GRIMArchetypeDesc desc;
desc.name = "grass";
desc.vertexBuffers[0] = posUvBuffer;	// one per non-instance stream of the format
desc.indexBuffer = indexBuffer;
desc.indexFormat = INDEXFMT_UINT16;
desc.meshInstanceFormat = instVertexFormat;
desc.batches.append({ material, PRIM_TRIANGLES, firstIndex, indexCount });
desc.lods.append({ 0, 1, 0.0f });		// firstBatch, batchCount, switch distance
GRIMArchetype arch2 = renderer.CreateDrawArchetype(desc);
```

- The vertex format must contain a layout with `VERTEX_STEPMODE_INSTANCE`: during drawing that
  stream is bound to the visible instance ids buffer. For EGF models, streams are matched by the
  EGF stream ids in the layout `userId`; models with bone weights are marked as supporting
  skinning.
- Creation, `UpdateDrawArchetype` and `DestroyDrawArchetype` are thread-safe and deferred: the id
  is returned at once, the data is built in `SyncArchetypes(cmdRecorder)`.
- `DestroyDrawArchetype` also drops the data that is not built yet, so the EGF model can be deleted
  right after it if `SyncArchetypes` is not running at that moment.
- Materials with `MATERIAL_FLAG_INVISIBLE` are skipped for EGF archetypes.
- An EGF model with an impostor (`CEqStudioGeom::GetImpostorLod`, see
  [rendering_egf_overview.md](rendering_egf_overview.md#impostor-lod)) gets one more LOD after its
  EGF LODs: one batch of the impostor index range with the impostor material, switch distance
  `impostor.distance`. It draws without vertex data because indirect draws use base vertex `0`.
  GRIM LOD distances are not scaled by `r_egf_LodScale`.
- LOD selection: LOD `i` is used from its `distance` up to the next LOD's distance; the last LOD
  has no far limit. Give the first LOD distance `0`: the compute cull shader drops instances closer
  than the first LOD distance.

## Renderer

`GRIMBaseRenderer` is abstract. The application derives from it because the visibility test needs
the application's own components (positions, bounds):

```cpp
class MyGRIMRenderer : public GRIMBaseRenderer
{
public:
	MyGRIMRenderer(MyInstanceAllocator& alloc) : GRIMBaseRenderer(alloc) {}
	void Init();	// create m_cullInstancesBindingLayout, then GRIMBaseRenderer::Init()

	// IShaderMeshInstanceProvider: instance data for material shaders
	void FillBindGroupLayoutDesc(BindGroupLayoutDesc& bindGroupLayout) const override;
	void GetInstancesBindGroup(int bindGroupIdx, IGPUBindingLayout* pipelineLayout, IGPUBindGroupPtr& outBindGroup, uint& lastUpdateToken) const override;

	void VisibilityCullInstances_Compute(IntermediateState& intermediate) override;
	void VisibilityCullInstances_Software(IntermediateState& intermediate) override;
};
```

- `Init()` creates the compute pipelines; the cull pipeline (`InstancesCull`) uses
  `m_cullInstancesBindingLayout`, which the derived class creates first.
- `IShaderMeshInstanceProvider` — material shaders call `GetInstancesBindGroup` for
  `BINDGROUP_INSTANCES` to bind the instance roots and component buffers in vertex shaders.
- `VisibilityCullInstances_Compute` dispatches the application's cull shader over the filtered
  instances. It writes the visible instances with their selected LOD and counts instances per
  `(archetype, LOD)` bound. `VisibilityCullInstances_Software` does the same on the CPU. Other
  threads add instances and archetypes meanwhile and can reallocate `m_instances`, the component pools
  and `m_drawLodsList`: read them inside `GRIMBaseInstanceAllocator::ReadInPortions`, it takes the read
  lock for 64 items at a time, so that a writer does not wait for the whole cull. Do not keep
  references to this data between the portions, and skip the instances freed after the filter (their
  archetype is `GRIM_INVALID_ARCHETYPE`, they have no components).
- Extend `GRIMRenderState` with view data (frustum, camera position, parameter buffers) and cast
  it in the cull functions. Bind groups of buffers that are dispatched every frame go through a
  `GRIMCachedBindGroup` of the state instead of `CreateBindGroup`.

### Frame

```cpp
// once per frame, before any PrepareDraw
allocator.SyncInstances(cmdRecorder);
renderer.SyncArchetypes(cmdRecorder);

// per view
renderer.PrepareDraw(cmdRecorder, renderState, maxObjects);
submit(cmdRecorder);
// after the GPU finished the commands
renderer.PostPrepareDraw(renderState);

// in a render pass
renderer.Draw(renderState, RenderPassContext(rendPassRecorder, nullptr), "Opaque");
```

`GRIMRenderState::dbgName` and the last `Draw` argument only label the view and the pass in the
debug UI.

`PrepareDraw` records the compute passes:

| Step | Shader (variant) | Result |
|---|---|---|
| Grid cells | `CullGridCells_Compute` (application, or the CPU) | Instance blocks of the visible grid cells, the indirect dispatch of `FilterGrid` (see [Spatial grid](#spatial-grid)) |
| Filter | `InstanceFilter` (`Filter`, `FilterGrid`, `CalcWorkGroups`) | Valid instances that pass the group masks, with the forced LOD (`overrideLodIdx`), plus the indirect dispatch of the cull pass. `FilterGrid` reads only the instance blocks of the visible grid cells |
| Cull | `InstancesCull` (application) | Visible instances with their LOD; instance counts per bound |
| Bounds | `InstanceCalcBounds` (`InitBounds`, `FillInstanceIds`) | Start offset of each `(archetype, LOD)` range; instance ids sorted into the ranges (`FillInstanceIds` dispatched indirectly from the cull count) |
| Indirect | `InstancePrepareDrawIndirect` | `GPUDrawIndexedIndirectCmd` for every batch: index range from the batch, instance range from the bound |

- `PostPrepareDraw` maps the copy of the indirect commands back to the CPU and marks the draw
  invocations with `instanceCount > 0`. Until then every invocation is drawn; `Draw` waits for the
  readback if it is still in flight, `PrepareDraw` too if the state was not drawn. The render worker executes other
  work while the GPU has not finished the copy.
- `Draw` skips inactive invocations, hidden archetypes and archetypes with no instances. It groups
  the rest by material, vertex format and topology, sets up each material pipeline once and draws
  the batches of the group (see [Multi-draw](#multi-draw)). The groups are drawn in the order of their
  pipeline (`IMaterial::GetPipelineKey` and the vertex format), a pipeline change costs more than several draws.
  Alpha tested groups are drawn after the opaque ones, so opaque geometry hides their pixels first. Transparent
  groups are the last, a pass may draw decals together with the opaque geometry.
  `RenderPassContext::beforeMaterialSetup` may replace or drop
  materials (e.g. for a depth pass); `GRIMRenderState::drawCallMaterialGroupByFlags` selects whether
  grouping uses the original or the replaced material.
- Commands with materials that are still loading are skipped. When the result is kept for several frames
  (a cached shadow map), set `GRIMRenderState::notLoadedMaterials`: `Draw` adds the skipped materials to
  it, so the owner can redraw once they are loaded.
- Group masks: an instance is drawn when `(mask & include) != 0` and `(mask & exclude) == 0`, with
  `include = renderState.groupMaskInclude & settings.groupMaskInclude` and exclude combined with OR.

### Multi-draw

The indirect command index of a batch (`GPUIndexedBatch::cmdIdx`) is the index of its draw info.
The draw infos of an archetype are allocated as one contiguous range
(`AllocDrawInfoRange` / `FreeDrawInfoRange`), sorted by material, topology and LOD. Batches of an
archetype with the same material therefore have adjacent commands.

`Draw` walks the commands of each material group in ascending order and binds the vertex and index
buffers once per archetype. Adjacent commands of the same archetype form a run that is drawn with
one `MultiDrawIndexedIndirect` (without a draw count buffer). A run may also cover commands of
other groups that lie between, but only if the readback (`PostPrepareDraw`) confirmed that they have
`instanceCount == 0`, so they draw nothing. Without readback results (software mode, failed
readback), runs contain only commands of the group.

- Multi-draw is used when `ShaderAPICapabilities::multiDrawIndexedIndirectSupport` is set: D3D12,
  Vulkan with the `multiDrawIndirect` and `drawIndirectFirstInstance` device features, WebGPU with
  the `multi-draw-indirect` feature. D3D11 always draws commands one by one.
- `grim_dbgMultiDrawOff 1` draws every command separately.
- Archetypes have their own vertex and index buffers, so a multi-draw never crosses archetypes.
- Commands of archetypes created after `PrepareDraw` are not in the indirect buffer of that render
  state and are not drawn until the next `PrepareDraw`.

### Draw settings and software mode

`GRIMDrawSettings` (`Get/SetDrawSettings`): group masks, `overrideLodIdx` (`-1` — by distance),
`waitForMaterials` (load materials synchronously), `forceSoftware`. `skipOcclusionCulling` and
`dbgDrawIndices` are not read by the base renderer; they are for derived renderers (the debug UI
only toggles `dbgDrawIndices`).

Software mode (`forceSoftware` or `grim_softwareMode 1`, archived) runs filtering, culling, bounds and
indirect command generation on the CPU, uploads the results and marks the draw invocations that have
instances. There is no readback, so `Draw` does not wait for the GPU. It suits GPU limited devices where
the wait leaves the GPU idle (Steam Frame), the CPU cost grows with the number of instances. It is also
useful to debug the compute path. `GRIMRenderState::forceSoftware` turns it on for one view: it suits a small view with few
instances near it, as the shadow of a lamp, while the other views stay on the GPU.

Software mode is always on when `ShaderAPICapabilities::indirectFirstInstanceSupport` is not set (WebGPU on
D3D11): an indirect command can not tell where its instance ids start, so `Draw` records `DrawIndexed` with the
commands kept in `GRIMRenderState::drawCommands`.

## Shaders

The shader sources live in the game data, not in this repository. They are compiled by
`ShaderCooker` (see [tools_overview.md](tools_overview.md)). In the E2DevMain workspace:

**Engine base** — `build/E2Base/shadersSRC`:

| File | Shader | Purpose |
|---|---|---|
| `GRIMRenderer.def` | `InstanceFilter`, `InstanceCalcBounds`, `InstancePrepareDrawIndirect`, `InstancePreparePools` | GRIM compute shaders; `InstancePreparePools` updates the archetype buffers (`GPULodList`, `GPULodInfo`, `GPUIndexedBatch`), the grid cells (`GRIMGridCell`) and instance blocks (`GRIMGridInstanceBlock`) |
| `source_ComputeInstanceFilter.fx` | `InstanceFilter` | Filter pass |
| `source_ComputeInstanceCalcBounds.fx` | `InstanceCalcBounds` | Bounds and instance id sorting |
| `source_ComputeInstancePrepareDrawIndirect.fx` | `InstancePrepareDrawIndirect` | Indirect commands |
| `source_ComputeInstanceUtils.fx` | — | Generic update kernel: `destData[sourceInfo[i]] = sourceData[i]`; included with `InstanceType` defined |
| `common/instance_defs.h` | — | GPU structs, LOD / archetype packing, `instance_CalcLodIdx` (with `ENABLE_LOD_INFO`) |
| `common/instances.h` | — | `InstRoot` |

**Application** — `build/GpuDriven/shadersSRC` (the sample; a game provides its own):

| File | Purpose |
|---|---|
| `ComputeInstanceRendering.def` | `InstanceUtils` — update shader with variants `InstRoot`, `InstInt` (required) and one per component (`InstTransform`, `InstScale`); `InstancesCull`; `InstancesCullGridCells` (optional, the GPU grid cell pass of the application) |
| `source_ComputeCullInstances.fx` | Frustum culling by bounding sphere and LOD selection |
| `game/instances.h` | Component ids and shader structs, instance buffer bindings in `BINDGROUP_INSTANCES`, `InstTransformVertex`, `InstRotateVector[Inv]` |
| `game/instance_occlusion.h` | View parameters (`SViewParams`), `frustum_IsSphereInside` |
| `VertexLayouts/EGFVertexGameObj.h` | EGF vertex layout plus the `Instance` stream (`IInstanceIndex`) |
| `BaseShadersExt.def` | Adds the `EGFVertexGameObj` layout to `BaseUnlit` as `BaseUnlitGame` |

- Compute shader variants are selected by layout name: the C++ side passes
  `ShaderLayoutId(StringIdConst24("Filter"))`, the shader checks `CURRENT_VERTEX_ID == VID_Filter`.
- Material vertex shaders read the instance id from the instance stream and fetch the data through
  the root: `InstTransformVertex(instRoots[_in_instance.instanceId], pos)` (see
  `source_BaseUnlit.fx`). `INST_COMPONENT_<Name>` defines enable the buffers of each component.

Keep these in sync between C++ and shaders:

- `GPUIndexedBatch`, `GPULodInfo`, `GPULodList`, `GPUInstanceBound`, `GPUInstanceInfo`
  (`GrimBaseRenderer.h` ↔ `common/instance_defs.h`), `GRIMSpatialGrid::Cell` ↔ `GRIMGridCell`
  and `GRIMSpatialGrid::InstanceBlock` (`GrimSpatialGrid.h`) ↔ `GRIMGridInstanceBlock`;
  `GRIM_GRID_BLOCKS_COUNT_SIZE` (`GrimBaseRenderer.cpp`) ↔ `GRIMGridBlocksCount`;
- the work group sizes (`GPUVIS_*`), `GPUVIS_GRID_INSTANCE_SLOT_COUNT` = `GRIM_GRID_INSTANCE_SLOT_COUNT`,
  `ARCHETYPE_BITS` / `LOD_BITS`, `MAX_INSTANCE_LODS`, `GPUINST_MAX_COMPONENTS`;
- component ids and struct layouts (application header ↔ `game/instances.h`);
- the binding layouts created in C++ ↔ `vk_binding` indices in the shaders.

## Example — `samples/GPUDriven`

The sample draws up to `inst_count` (10000 by default) random EGF models.

| File | Contents |
|---|---|
| `instancer.h/.cpp` | `InstTransform`, `InstScale` components; `DemoGRIMInstanceAllocator`; `DemoGRIMRenderer` with compute and software culling; `DemoRenderState` (frustum, view position); instance id vertex layout `GetGPUInstanceVertexLayout()` |
| `gpudriven_main.cpp` | `CState_GpuDrivenDemo` — setup, instance placement, per-frame sync / prepare / draw |
| `shader_baseunlit.cpp` | `BaseUnlitGame` material shader — binds `BINDGROUP_INSTANCES` through the instance provider |
| `states.cpp` | Shader overrides (`g_matSystem->RegisterShaderOverride`): `BaseUnlit` materials use `BaseUnlitGame` with the `EGFVertexGameObj` format; `Skinned` and `DrvSynVehicle` always use `BaseUnlitGame` |

Flow:

1. Create vertex format `EGFVertexGameObj` = EGF position/UV stream + instance id stream.
2. For each model in `models/`: `CreateStudioDrawArchetype(geom, format, 3)` (body groups 0 and 1).
3. `Initialize("InstanceUtils", reserve)` on the allocator, `Init()` on the renderer.
4. `AddInstance<InstTransform>(archetype)` + `Set(id, transform)` for each object. `InstScale` is
   not allocated, so the instances use the default scale item.
5. Each frame: `SyncInstances`, `SyncArchetypes`, `PrepareDraw`; submit and wait;
   `PostPrepareDraw`; then `Draw` in the backbuffer render pass. With `inst_update_once 1`,
   culling runs once and later frames reuse the stored render state.

Debug UI: "ENGINE/RENDER/INSTANCE MANAGER DEBUG UI" menu (`DemoInstManagerDebugDrawUI` →
`GRIMInstanceDebug::DrawUI`).

## Debugging

- `GRIMInstanceDebug::DrawUI(renderer)` — ImGui window: statistics (archetypes, instances, draw
  calls of the last frame, memory of every pool, grid cells and instance blocks), the "Draws" table, software
  mode switch, "Invalidate all data", the archetype list
  with per-archetype visibility, highlighting and details (LODs, batches, materials, vertex
  buffers). Available when `GRIM_INSTANCES_DEBUG_ENABLED` (not in `Profile` / `Retail`).
- The "Draws" table lists every `Draw` of the last frame (between two `SyncArchetypes`) in call
  order: view (`dbgName`, `(SW)` in software mode) and pass name, then the `PrepareDraw` result of
  the view — instances, visible / tested / all grid cells, visible instance blocks, the filter bound, drawn
  instances (lods × batches, after the readback) — and the pass result: accepted draw commands,
  commands dropped by `beforeMaterialSetup`, material groups, draw calls and archetypes with accepted
  commands. The view columns are shown once for consecutive draws of the same view. A selected row
  limits "Show drawn" of the archetype list to the archetypes of that call; without a selection it
  shows the archetypes drawn by any call of the last frame. `Draw` collects these statistics only
  while the window of the renderer is shown (`DrawUI` called in the previous frame,
  `DbgIsDrawStatsEnabled`), so a closed window takes no renderer mutex in `Draw`.
- Cheat ConVars: `grim_dbgOnlyMaterial <name>` (draw only one material),
  `grim_dbgLogArchetypes`, `grim_dbgValidate`, `grim_dbgMultiDrawOff`.
- `grim_dbgValidate` checks every `PrepareDraw` that archetypes have batches and commands, that
  instances reference live archetypes, and that every batch of every LOD owns its indirect command
  (the draw info of `cmdIdx` has this archetype and batch, no command is used twice). A shared
  command is overwritten by the other archetype while that one is visible, so a part of a model
  disappears depending on the view. Command errors are printed (up to 16) and turn the check off.
- With device validation enabled, every indirect draw gets a debug marker with the archetype,
  material, first LOD, number of commands and instance count.

## Limits

- 8 LODs per archetype, 8 component types, 2^24 archetypes (`ARCHETYPE_BITS`).
- Draw invocations are linked with `uint16` indices in `GRIMRenderState::drawInfoLinkList`, so at
  most 65535 draw infos (batches of all archetypes and LODs).
- Instance buffers are re-created and copied when they grow; reserve enough instances up front.
