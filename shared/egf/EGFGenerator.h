//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Graphics File script compler and generator
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "EGFPhysicsGenerator.h"

namespace SharedModel
{
	struct DSModel;
	using DSModelPtr = CRefPtr<DSModel>;

	struct DSBone;
	struct DSMesh;
	struct DSVertex;
	struct DSWeight;

	struct DSShapeData;
	struct DSShapeKey;
	using DSShapeDataPtr = CRefPtr<DSShapeData>;
};

class IFileStream;

//-------------------------------------------------------
// egfCa script (.esc) description

// model <name> <file> [shapeBy <shape key>]; or model <name> { <file>; <file>; } merged into one model
struct EGFModelRefDesc
{
	EqString		name;
	Array<EqString>	files{ PP_SL };
	EqString		shapeBy;			// shape key of the vertex order (damaged models)
};

// <name> <FBX model name> [shapeBy <shape key>];
struct EGFFBXModelDesc
{
	EqString		name;
	EqString		fbxModel;
	EqString		shapeBy;
};

// FBXSource <file> { <models> }
struct EGFFBXSourceDesc
{
	EqString				file;
	Array<EGFFBXModelDesc>	models{ PP_SL };
};

// replace <model name> <model name or file>;
struct EGFLodReplaceDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString		target;
	EqString		replaceBy;
};

// simplify <model name> <threshold>;
struct EGFLodSimplifyDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString		target;
	float			threshold{ 0.0f };
};

// lod <distance> [manual] { replace ...; simplify ...; }
struct EGFLodDesc
{
	DEFINE_KEYVALUES_DESC();
	float						distance{ 1.0f };
	EqString					flag;			// manual
	Array<EGFLodReplaceDesc>	replace{ PP_SL };
	Array<EGFLodSimplifyDesc>	simplify{ PP_SL };
};

// bodygroup <name> <model name>;
struct EGFBodyGroupDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString		name;
	EqString		model;
	Array<EqString>	models{ PP_SL };		// bodygroup <name> { model ...; }, not supported yet
};

// skin <name> <material1> ... <materialN>; or materialGroup <material1> ... <materialN>; named skin<index>
// (the skin index of the model, the default skin is 0); one material per model material
struct EGFSkinDesc
{
	EqString		name;
	Array<EqString>	materials{ PP_SL };
};

// attachment <name> <bone or none> <rotation x y z> <position x y z>;
struct EGFAttachmentDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString		name;
	EqString		bone;
	Vector3D		rotation{ vec3_zero };
	Vector3D		position{ vec3_zero };
};

// damping <bone> <damping>;
struct EGFIKDampingDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString		bone;
	float			damping{ 1.0f };
};

// link_limits <bone> <mins x y z> <maxs x y z>;
struct EGFIKLimitsDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString		bone;
	Vector3D		mins{ vec3_zero };
	Vector3D		maxs{ vec3_zero };
};

// ikchain <name> <effector bone> { damping ...; link_limits ...; }
struct EGFIKChainDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString				name;
	EqString				effector;
	Array<EGFIKDampingDesc>	damping{ PP_SL };
	Array<EGFIKLimitsDesc>	linkLimits{ PP_SL };
};

struct ModelScriptDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString					modelFileName;		// output .egf
	EqString					sourcePath;			// source files directory relative to the script
	Vector3D					globalScale{ 1.0f };
	Vector3D					globalOffset{ vec3_zero };
	Array<EGFFBXSourceDesc>		fbxSources{ PP_SL };	// loaded before the models
	Array<EGFModelRefDesc>		models{ PP_SL };
	Array<EGFLodDesc>			lods{ PP_SL };
	Array<EGFBodyGroupDesc>		bodyGroups{ PP_SL };
	Array<EGFSkinDesc>			skins{ PP_SL };				// written into the .skin file of the model
	Array<EqString>				materialPaths{ PP_SL };
	Array<EqString>				motionPackages{ PP_SL };
	Array<EGFAttachmentDesc>	attachments{ PP_SL };
	Array<EGFIKChainDesc>		ikChains{ PP_SL };
	Array<PhysObjectDesc>		physics{ PP_SL };
	KVOptional<bool>			noTextures;
	KVOptional<bool>			noMaterials;
};

//
// EGF model generator (EDITOR-friendly)
//
class CEGFGenerator
{
public:

	CEGFGenerator();
	virtual ~CEGFGenerator();

	// loads the script file with its base scripts (EGFScriptChain)
	bool		InitFromKeyValues(const char* filename);
	bool		InitFromKeyValues(const KVSection& kvs);

	// loads the sources of the script, the files are looked up in the refs path
	bool		InitFromDesc(const ModelScriptDesc& script);
	void		Cleanup();

	void		SetRefsPath(const char* path);
	void		SetOutputFilename(const char* filename);
	const char*	GetOutputFilename() const { return m_outputFilename; }

	// writes the model into the stream
	bool		GenerateEGF(IFileStream* stream);

	// physics objects of the model (.pod), written into the stream
	bool		HasPhysics() const { return m_physModels.HasObjects(); }
	void		GeneratePOD(IFileStream* stream);

	// skins of the model (.skin key values the model loads with it), written after GenerateEGF
	bool		HasSkins() const { return m_skins.numElem() > 0; }
	void		GenerateSkins(IFileStream* stream);

protected:
	struct GenLODList;
	struct GenModel;
	struct GenIKChain;
	struct GenIKLink;
	struct GenBone;
	struct GenMaterialDesc;
	struct GenSkin;

	// helper functions
	GenBone*				FindBoneByName(const char* pszName) const;
	GenLODList*				FindModelLodGroupByName(const char* pszName) const;
	int						FindModelIndexByName(const char* pszName) const;
	GenModel*				FindModelByName(const char* pszName) const;

	int						FindModelLodIdGroupByName(const char* pszName) const;
	int						GetMaterialIndex(const char* pszName) const;

	// loader functions
	bool					LoadModel(const char* pszFileName, GenModel& mod);
	void					FreeModel(GenModel& mod );
	bool					PostProcessDSM(GenModel& mod );

	void					LoadModelsFromFBX(const EGFFBXSourceDesc& fbxSource);
	int						LoadModelRef(const EGFModelRefDesc& modelRef);

	bool					LoadModels(const ModelScriptDesc& script);
	void					LoadLodData(const EGFLodDesc& lodDesc, int lodIdx, int scriptIdx);
	void					LoadLods(const ModelScriptDesc& script);
	bool					LoadBodyGroups(const ModelScriptDesc& script);
	bool					LoadSkins(const ModelScriptDesc& script);
	bool					LoadMaterialPaths(const ModelScriptDesc& script);
	bool					LoadMotionPackagePaths(const ModelScriptDesc& script);
	void					LoadIKChain(const EGFIKChainDesc& chainDesc);
	void					LoadIKChains(const ModelScriptDesc& script);
	void					LoadAttachments(const ModelScriptDesc& script);
	void					LoadPhysModels(const ModelScriptDesc& script);

	// preprocessing
	void					MergeBones();
	void					BuildBoneChains();

	int						UsedMaterialIndex(const char* pszName);

	// writing to stream	
	void					WriteGroup(studioHdr_t* header, IFileStream* stream, const SharedModel::DSMesh& srcGroup, const SharedModel::DSShapeKey* modShapeKey, float simplifyThreshold, studioMeshDesc_t* dstGroup);

	void					WriteModels(studioHdr_t* header, IFileStream* stream);
	void					WriteLods(studioHdr_t* header, IFileStream* stream);
	void					WriteBodyGroups(studioHdr_t* header, IFileStream* stream);
	void					WriteAttachments(studioHdr_t* header, IFileStream* stream);
	void					WriteIkChains(studioHdr_t* header, IFileStream* stream);
	void					WriteMaterialDescs(studioHdr_t* header, IFileStream* stream);
	void					WriteMaterialPaths(studioHdr_t* header, IFileStream* stream);
	void					WriteMotionPackageList(studioHdr_t* header, IFileStream* stream);
	void					WriteBones(studioHdr_t* header, IFileStream* stream);

	void					Validate(studioHdr_t* header, const char* stage);

	// data
	Array<GenModel>				m_modelrefs{ PP_SL };		// all loaded model references

	Array<GenLODList>			m_modelLodLists{ PP_SL };	// all LOD reference models including main LOD
	Array<studioLodParams_t>	m_lodparams{ PP_SL };		// lod parameters
	Array<motionPackageDesc_t>	m_motionpacks{ PP_SL };		// motion packages
	Array<materialPathDesc_t>	m_matPaths{ PP_SL };		// material paths
	Array<GenIKChain>			m_ikchains{ PP_SL };		// ik chain list
	Array<GenBone>				m_bones{ PP_SL };			// bone list
	Array<studioTransform_t>	m_transforms{ PP_SL };		// attachment list
	Array<studioBodyGroup_t>	m_bodygroups{ PP_SL };		// body group list
	Array<GenMaterialDesc>		m_materials{ PP_SL };		// materials that referenced by models

	// only participates in write
	Array<GenMaterialDesc*>		m_usedMaterials{ PP_SL };	// materials that used by models referenced by body groups
	Array<GenSkin*>	m_skins{ PP_SL };		// material groups

	// settings
	Vector3D					m_modelScale{ 1.0f };
	Vector3D					m_modelOffset{ 0.0f };
	bool						m_notextures{ false };

	EqString					m_refsPath;
	EqString					m_outputFilename;

	CEGFPhysicsGenerator		m_physModels;
};

struct CEGFGenerator::GenBone
{
	SharedModel::DSBone* refBone{ nullptr };

	Array<GenBone*>	childs{ PP_SL };
	GenBone* parent{ nullptr };
};

struct CEGFGenerator::GenIKLink
{
	Vector3D	mins;
	Vector3D	maxs;

	CEGFGenerator::GenBone* bone;

	float		damping;
};

struct CEGFGenerator::GenIKChain
{
	char		name[44]{ 0 };
	Array<GenIKLink> links{ PP_SL };
};

struct CEGFGenerator::GenModel
{
	SharedModel::DSModelPtr		model{ nullptr };
	SharedModel::DSShapeDataPtr	shapeData{ nullptr };
	Matrix4x4	transform{ identity4 };
	EqString	name;
	int			shapeIndex{ -1 };
	int			meshGroupIdx{ -1 };				// model indices are remapped during write as not every modelref is used
	float		simplifyThreshold{ 0.0f };
};

struct CEGFGenerator::GenLODList
{
	FixedArray<int, MAX_MODEL_LODS>	lodmodels;
	EqString	name;
	int			used{ 0 };
	int			writeIdx{ -1 };
};

struct CEGFGenerator::GenMaterialDesc
{
	char		materialname[32]{ 0 };
	int			used{ 0 };
};

struct CEGFGenerator::GenSkin
{
	EqString				name;
	Array<GenMaterialDesc>	materials{ PP_SL };		// one per m_materials element
};