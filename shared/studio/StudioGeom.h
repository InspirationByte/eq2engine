//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Studio Geometry Form
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "egf/model.h"
#include "StudioVertex.h"
#include "materialsystem1/renderers/IGPUBuffer.h"

class IMaterial;
using IMaterialPtr = CRefPtr<IMaterial>;

class IGPUBuffer;
using IGPUBufferPtr = CRefPtr<IGPUBuffer>;

class IVertexFormat;
class CBaseEqGeomInstancer;
struct MeshInstanceData;
struct RenderDrawCmd;
struct RenderBoneTransform;
struct RenderPassContext;

enum EModelLoadingState
{
	MODEL_LOAD_ERROR = -1,
	MODEL_LOAD_IN_PROGRESS = 0,
	MODEL_LOAD_OK,
};

#define EGF_LOADING_CRITICAL_SECTION(m)	\
	if(m && m->GetLoadingState() == MODEL_LOAD_IN_PROGRESS) { m->GetLoadingFuture().Wait(); }

// streams in studio models used exclusively in interpolation
class CEqStudioGeom : public RefCountedObject<CEqStudioGeom>
{
	friend class CStudioCache;
public:
	struct DrawProps;
	struct HWGeomRef;

	// octahedral impostor from <model>.imp, see GetImpostorLod. Drawn without vertices:
	// the shader builds the quads from the index values (4 per slice) of the range in the index buffer
	struct Impostor
	{
		IMaterialPtr	material;
		float			distance{ 0.0f };
		int				slices{ 1 };
		int				firstIndex{ 0 };
		int				indexCount{ 0 };	// 0 when the model has no impostor
	};

	static void				SetInstanceFormatId(int instanceFormatId);

	CEqStudioGeom();
	~CEqStudioGeom();

	int						GetCacheIdx() const { return m_cacheIdx; }

	int						GetNameHash() const { return m_nameHash; }
	const char*				GetName() const;
	EModelLoadingState		GetLoadingState() const;	// EModelLoadingState
	Future<bool>			GetLoadingFuture() const;

	void					AddMotionPackage(const char* filename);

	const studioHdr_t&		GetStudioHdr() const;
	const StudioPhysData&	GetPhysData() const;
	ArrayCRef<StudioJoint>	GetJoints() const;
	ArrayCRef<int>			GetMotionDataIdxs() const;
	ArrayCRef<HWGeomRef>	GetHwGeomRefs() const { return m_hwGeomRefs; }
	
	const IMaterialPtr&		GetMaterial(int materialIdx, int skinIdx = 0) const;
	ArrayCRef<IMaterialPtr>	GetMaterials(int skinIdx = 0) const;

	int						GetSkinCount() const;
	int						GetSkinIdx(const char* name) const;
	const char*				GetSkinName(int skinIdx) const;		// the name from the .skin file, nullptr for other skins

	void					QueueMaterialsLoading() const;

	// selects a lod. returns index
	int						SelectLod(float distance) const;
	int						FindManualLod(float value) const;

	// impostor is drawn as the LOD after the last EGF LOD, -1 if the model has no impostor
	int						GetImpostorLod() const;
	const Impostor&			GetImpostor() const { return m_impostor; }

	const GPUBufferView&	GetVertexBuffer(EGFHwVertex::VertexStreamId vertStream) const;
	const GPUBufferView&	GetIndexBuffer() const { return m_indexBuffer; }
	int						GetIndexFormat() const { return m_indexFmt; }

	// vertex streams of morphGeom to interpolate the vertices of this model to. The vertices which morphGeom
	// doesn't have (it is usually made without LODs) are taken from this model, both models must be loaded
	void					GetMorphVertexBuffers(const CEqStudioGeom& morphGeom, GPUBufferView& posUvs, GPUBufferView& tbns) const;
	int						ConvertBoneMatricesToQuaternions(const maMat4* boneMatrices, RenderBoneTransform* bquats) const;

	void					Draw(const DrawProps& drawProperties, const MeshInstanceData& instData, const RenderPassContext& passContext) const;

	const maBox&		GetBoundingBox() const;
	float					CheckIntersectionWithRay(const maVec3& rayStart, const maVec3& rayDir, int bodyGroupFlags, int lod = 0, int ignoreMaterialFlags = 0) const;	// meshes with any of the material flags are not hit
private:
	bool					LoadModel(const char* pszPath, bool useJob = true);
	void					DestroyModel();

	bool					LoadSkinDescFile();
	bool					LoadFromFile();
	void					LoadImpostorDesc();
	void					LoadMaterials();
	void					LoadPhysicsData(); // loads physics object data
	void					LoadGenerateVertexBuffer();
	void					LoadMotionPackages();
	void					LoadSetupBones();

	void					LoadMaterials(ArrayCRef<EqStringRef> materialNames, ArrayCRef<EqStringRef> materialSearchPaths);

	//-----------------------------------------------

	using MotionDataList = FixedArray<int, MAX_MOTIONPACKAGES>;

	Future<bool>			m_loadingFuture;

	Array<IMaterialPtr>		m_materials{ PP_SL };	
	Array<EqString>			m_skinNames{ PP_SL };		// per skin index, empty for the skins without a name
	int						m_materialCount{ 0 };

	MotionDataList			m_motionData;

	Array<EqString>			m_additionalMotionPackages{ PP_SL };
	maBox				m_boundingBox; // FIXME: bounding boxes for each groups?
	EqString				m_name;
	int						m_nameHash{ 0 };
	int						m_cacheIdx{ 0 };

	StudioJoint*			m_joints{ nullptr };
	ArrayRef<HWGeomRef>		m_hwGeomRefs{ nullptr };	// hardware representation of models (indices)

	studioHdr_t*			m_studio{ nullptr };
	StudioPhysData			m_physModel;
	Impostor				m_impostor;

	GPUBufferView			m_vertexBuffers[EGFHwVertex::VERT_COUNT];	// parts of one buffer
	GPUBufferView			m_indexBuffer;
	int						m_indexFmt{ -1 };

	volatile int			m_readyState{ 0 };
};

extern ArrayCRef<EGFHwVertex::VertexStreamId> g_defaultVertexStreamMapping;

struct CEqStudioGeom::DrawProps
{
	using SetupDrawFunc = EqFunction<void(RenderDrawCmd& drawCmd)>;
	using BodyGroupFunc = EqFunction<void(RenderDrawCmd& drawCmd, IMaterial* material, int bodyGroup, int meshIndex)>;

	IVertexFormat*			vertexFormat{ nullptr };
	GPUBufferView			boneTransforms; // BSKN uniform buffer

	SetupDrawFunc			setupDrawCmd;	// called once before entire EGF is drawn
	BodyGroupFunc			setupBodyGroup;	// called multiple times before body group is drawn
	
	int						bodyGroupFlags{ -1 };
	int						skinIdx{ 0 };
	int						lod{ 0 };

	int						materialFlags{ -1 };
	bool					excludeMaterialFlags{ false };
	bool					skipMaterials{ false };
};

struct CEqStudioGeom::HWGeomRef
{
	// offset in hw index buffer to this lod, for each geometry group
	struct MeshRef
	{
		int		firstIndex{ 0 };
		int		indexCount{ 0 };
		uint8	primType{ 0 };
		uint8	materialIdx{ 0xff };
		bool	supportsSkinning{ false };
	};
	ArrayRef<MeshRef>	meshRefs{ nullptr };
};