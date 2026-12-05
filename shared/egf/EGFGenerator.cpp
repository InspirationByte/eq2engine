//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Graphics File script compler and generator
//////////////////////////////////////////////////////////////////////////////////

// TODO:	There is a lot of shit coding happening since 2011 with model refs etc
//			and it needs to be sanitized ASAP.

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "utils/KeyValues.h"
#include "EGFGenerator.h"
#include "ScriptBatch.h"

#include "dsm_esm_loader.h"
#include "dsm_loader.h"
#include "egf/dsm_fbx_loader.h"

using namespace SharedModel;

//-------------------------------------------------------
// egfCa script description

// global_scale and global_offset take missing components from the default, as KV_GetVector3D
static bool ParseEGFScriptVector(const KVSection& key, Vector3D& out)
{
	out = KV_GetVector3D(&key, 0, out);
	return true;
}

static void WriteEGFScriptVector(KVSection& key, const Vector3D& in)
{
	KVPairValuesSetter<Vector3D>::Set(key, in);
}

// a model key replaces the whole model ref, also over a base one
static bool ParseEGFModelRef(const KVSection& key, EGFModelRefDesc& out)
{
	EqStringRef refName, modelName, cmdName, shapeName;
	const int argCount = key.GetValues(refName, modelName, cmdName, shapeName);
	if (argCount == 0)
	{
		MsgError("Error - model ref name was not specified in %s\n", key.GetName());
		return false;
	}

	out = EGFModelRefDesc{};
	out.name = refName;
	if (argCount >= 2)
	{
		out.files.append(modelName);
		if (!cmdName.CompareCaseIns("shapeBy"))
			out.shapeBy = shapeName;
	}
	else
	{
		// the files are the keys of the model section
		for (const KVSection& fileKey : key.Keys())
			out.files.append(fileKey.GetName());
	}
	return true;
}

static void WriteEGFModelRef(KVSection& key, const EGFModelRefDesc& in)
{
	key.AddValue(in.name);
	if (in.files.numElem() == 1)
	{
		key.AddValue(in.files[0]);
		if (in.shapeBy.Length())
		{
			key.AddValue("shapeBy");
			key.AddValue(in.shapeBy);
		}
		return;
	}

	for (const EqString& fileName : in.files)
		key.CreateSection(fileName);
}

// FBXSource over a base one with the same file: a model key replaces the base model of that name,
// the other models are appended
static bool ParseEGFFBXSource(const KVSection& key, EGFFBXSourceDesc& out)
{
	out.file = KV_GetValueString(&key);
	const int baseCount = out.models.numElem();
	for (const KVSection& modelKey : key.Keys())
	{
		const int baseIdx = arrayFindIndexF(ArrayCRef<EGFFBXModelDesc>(out.models.ptr(), baseCount), [&modelKey](const EGFFBXModelDesc& model) {
			return !model.name.CompareCaseIns(modelKey.GetName());
		});

		EGFFBXModelDesc& model = baseIdx != -1 ? out.models[baseIdx] : out.models.append();
		model = EGFFBXModelDesc{};
		model.name = modelKey.GetName();
		model.fbxModel = KV_GetValueString(&modelKey);

		// DRVSYN: vertex order for damaged model
		if (modelKey.ValueCount() > 1 && !CString::CompareCaseIns(KV_GetValueString(&modelKey, 1), "shapeBy"))
		{
			model.shapeBy = KV_GetValueString(&modelKey, 2, "");
			if (model.shapeBy.Length() == 0)
				MsgError("Error: shapeBy - no shape key specified for ref %s\n", model.fbxModel.ToCString());
		}
	}
	return true;
}

static void WriteEGFFBXSource(KVSection& key, const EGFFBXSourceDesc& in)
{
	key.AddValue(in.file);
	for (const EGFFBXModelDesc& model : in.models)
	{
		KVSection& modelKey = key.CreateSection(model.name);
		modelKey.AddValue(model.fbxModel);
		if (model.shapeBy.Length())
		{
			modelKey.AddValue("shapeBy");
			modelKey.AddValue(model.shapeBy);
		}
	}
}

// The skins are the keys "skin <name> <material1> ..." and "materialGroup <material1> ..." (named
// skin<index>) in the file order: a section with any of them replaces the skins. A skin with the
// name of its index is written as materialGroup.
static constexpr EqStringRef s_egfSkinKey = "skin";
static constexpr EqStringRef s_egfMaterialGroupKey = "materialGroup";

static EqString EGFDefaultSkinName(int skinIdx)
{
	return EqString::Format("skin%d", skinIdx + 1);
}

static bool ParseEGFSkins(const KVSection& section, const char*, void* outPtr)
{
	Array<EGFSkinDesc>& skins = *reinterpret_cast<Array<EGFSkinDesc>*>(outPtr);

	bool replaced = false;
	for (const KVSection& key : section.Keys(nullptr))
	{
		const bool named = !s_egfSkinKey.CompareCaseIns(key.GetName());
		if (!named && s_egfMaterialGroupKey.CompareCaseIns(key.GetName()))
			continue;

		if (!replaced)
		{
			skins.clear();
			replaced = true;
		}

		EGFSkinDesc& skin = skins.append();
		if (named)
			key.GetValues(skin.name);
		else
			skin.name = EGFDefaultSkinName(skins.numElem() - 1);

		for (int i = named ? 1 : 0; i < key.ValueCount(); ++i)
			skin.materials.append(KV_GetValueString(&key, i));
	}
	return true;
}

static void WriteEGFSkins(KVSection& section, const char*, const void* inPtr)
{
	const Array<EGFSkinDesc>& skins = *reinterpret_cast<const Array<EGFSkinDesc>*>(inPtr);
	for (int i = 0; i < skins.numElem(); ++i)
	{
		const EGFSkinDesc& skin = skins[i];
		const bool named = skin.name.CompareCaseIns(EGFDefaultSkinName(i)) != 0;

		KVSection& key = section.CreateSection(named ? s_egfSkinKey : s_egfMaterialGroupKey);
		if (named)
			key.AddValue(skin.name);

		for (const EqString& materialName : skin.materials)
			key.AddValue(materialName);
	}
}

BEGIN_KEYVALUES_DESC(EGFLodReplaceDesc)
	KV_DESC_VALUE(target, 0)
	KV_DESC_VALUE(replaceBy, 1)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(EGFLodSimplifyDesc)
	KV_DESC_VALUE(target, 0)
	KV_DESC_VALUE(threshold, 1)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(EGFLodDesc)
	KV_DESC_VALUE(distance, 0)
	KV_DESC_VALUE(flag, 1)
	KV_DESC_REPEATED(replace)
	KV_DESC_REPEATED(simplify)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(EGFBodyGroupDesc)
	KV_DESC_VALUE(name, 0)
	KV_DESC_VALUE(model, 1)
	KV_DESC_REPEATED_NAMED(models, "model")
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(EGFAttachmentDesc)
	KV_DESC_VALUE(name, 0)
	KV_DESC_VALUE(bone, 1)
	KV_DESC_VALUE(rotation, 2)
	KV_DESC_VALUE(position, 5)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(EGFIKDampingDesc)
	KV_DESC_VALUE(bone, 0)
	KV_DESC_VALUE(damping, 1)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(EGFIKLimitsDesc)
	KV_DESC_VALUE(bone, 0)
	KV_DESC_VALUE(mins, 1)
	KV_DESC_VALUE(maxs, 4)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(EGFIKChainDesc)
	KV_DESC_VALUE(name, 0)
	KV_DESC_VALUE(effector, 1)
	KV_DESC_REPEATED(damping)
	KV_DESC_REPEATED_NAMED(linkLimits, "link_limits")
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(ModelScriptDesc)
	KV_DESC_FIELD_NAMED(modelFileName, "modelfilename")
	KV_DESC_FIELD_NAMED(sourcePath, "source_path")
	KV_DESC_CUSTOM_NAMED(globalScale, "global_scale", ParseEGFScriptVector, WriteEGFScriptVector)
	KV_DESC_CUSTOM_NAMED(globalOffset, "global_offset", ParseEGFScriptVector, WriteEGFScriptVector)
	KV_DESC_REPEATED_CUSTOM_KEYED(fbxSources, "FBXSource", file, ParseEGFFBXSource, WriteEGFFBXSource)
	KV_DESC_REPEATED_CUSTOM_KEYED(models, "model", name, ParseEGFModelRef, WriteEGFModelRef)
	KV_DESC_REPEATED_NAMED(lods, "lod")
	KV_DESC_REPEATED_KEYED(bodyGroups, "bodygroup", name)
	KVDescFieldInfo(offsetOf(DescType, skins), "skin", &ParseEGFSkins, &WriteEGFSkins),
	KV_DESC_REPEATED_NAMED(materialPaths, "materialPath")
	KV_DESC_REPEATED_NAMED(motionPackages, "addMotionPackage")
	KV_DESC_REPEATED_KEYED(attachments, "attachment", name)
	KV_DESC_REPEATED_KEYED(ikChains, "ikchain", name)
	KV_DESC_REPEATED_KEYED(physics, "physics", name)
	KV_DESC_OPTIONAL(noTextures)
	KV_DESC_OPTIONAL(noMaterials)
END_KEYVALUES_DESC


//------------------------------------------------------------

CEGFGenerator::CEGFGenerator()
{

}

CEGFGenerator::~CEGFGenerator()
{
	Cleanup();
}

//************************************
// Finds bone
//************************************
CEGFGenerator::GenBone* CEGFGenerator::FindBoneByName(const char* pszName) const
{
	for(int i = 0; i < m_bones.numElem(); i++)
	{
		if(!m_bones[i].refBone->name.CompareCaseIns(pszName))
			return (GenBone*)&m_bones[i];
	}
	return nullptr;
}

//************************************
// Finds lod model
//************************************
CEGFGenerator::GenLODList* CEGFGenerator::FindModelLodGroupByName(const char* pszName) const
{
	for(int i = 0; i < m_modelLodLists.numElem(); i++)
	{
		if(!m_modelLodLists[i].name.CompareCaseIns(pszName))
			return (GenLODList*)&m_modelLodLists[i];
	}
	return nullptr;
}

//************************************
// Finds egfCa model
//************************************
int CEGFGenerator::FindModelIndexByName(const char* pszName) const
{
	for (int i = 0; i < m_modelrefs.numElem(); i++)
	{
		if (!m_modelrefs[i].name.CompareCaseIns(pszName))
			return i;
	}
	return -1;
}


CEGFGenerator::GenModel* CEGFGenerator::FindModelByName(const char* pszName) const
{
	const int foundIdx = FindModelIndexByName(pszName);
	if (foundIdx == -1)
		return nullptr;

	return (GenModel*)&m_modelrefs[foundIdx];
}

//************************************
// Finds lod model, returns index
//************************************
int CEGFGenerator::FindModelLodIdGroupByName(const char* pszName) const
{
	for(int i = 0; i < m_modelLodLists.numElem(); i++)
	{
		if(!m_modelLodLists[i].name.CompareCaseIns(pszName))
			return i;
	}
	return -1;
}

//************************************
// Returns material index
//************************************
int CEGFGenerator::GetMaterialIndex(const char* pszName) const
{
	for(int i = 0; i < m_materials.numElem(); i++)
	{
		if(!CString::CompareCaseIns(m_materials[i].materialname, pszName))
			return i;
	}

	return -1;
}

//************************************
// Loads a model
//************************************
bool CEGFGenerator::LoadModel(const char* pszFileName, GenModel& mod)
{
	if (!CString::CompareCaseIns(pszFileName, "_dummy"))
		return false;

	mod.model = CRefPtr_new(DSModel);

	EqString modelPath = fnmPathCombine(m_refsPath, pszFileName);
	EqString ext(fnmPathExtractExt(modelPath));

	if (!ext.CompareCaseIns("fbx"))
	{
		mod.shapeData = CRefPtr_new(DSShapeData);

		Msg("Loading FBX from '%s'\n", modelPath.ToCString());

		DSModelContainer sharedModel;
		if (!LoadFBXShapes(sharedModel, modelPath))
		{
			SAFE_DELETE(mod.shapeData);

			MsgError("Reference model '%s' cannot be loaded!\n", modelPath.ToCString());
			FreeModel(mod);
			return -1;
		}

		mod.model = sharedModel.model;
		mod.shapeData = sharedModel.shapeData;
		mod.transform = sharedModel.transform;
	}
	else if( !ext.CompareCaseIns("esx") ) // Legacy now because I want to drop the Blender ESM/ESX plugin support
	{
		mod.shapeData = CRefPtr_new(DSShapeData);

		Msg("Loading shape file '%s'\n", modelPath.ToCString());

		if( LoadESXShapes( *mod.shapeData, modelPath))
		{
			// use referenced filename by the shape file
			modelPath = fnmPathCombine(m_refsPath, mod.shapeData->reference);
		}
		else
		{
			mod.shapeData = nullptr;
		}

		if (!LoadSharedModel(*mod.model, modelPath))
		{
			MsgError("Reference model '%s' cannot be loaded!\n", modelPath.ToCString());
			FreeModel(mod);
			return false;
		}
	}
	else if(!LoadSharedModel(*mod.model, modelPath))
	{
		MsgError("Reference model '%s' cannot be loaded!\n", modelPath.ToCString());
		FreeModel(mod);
		return false;
	}

	if (!PostProcessDSM(mod))
	{
		FreeModel(mod);
		return false;
	}

	return true;
}

bool CEGFGenerator::PostProcessDSM(GenModel& mod)
{
	const int nVerts = GetTotalVertsOfDSM(*mod.model);
	if ((float)nVerts / 3.0f != nVerts / 3)
	{
		MsgError("Reference model '%s' has invalid triangles (tip: vertex count must be divisible by 3 without remainder)\n", mod.model->name.ToCString());
		return false;
	}

	// assign shape indexes
	if (mod.shapeData)
	{
		AssignShapeKeyVertexIndexes(*mod.model, mod.shapeData);

		for (DSShapeKey* shapeKey : mod.shapeData->shapes)
		{
			// the shape positions are differences from the vertices, they are scaled, not moved
			for (DSShapeVert& shapeVert : shapeKey->verts)
				shapeVert.position *= m_modelScale;
		}
	}

	// scale bones
	for (DSBone& bone : mod.model->bones)
	{
		bone.position *= m_modelScale;

		if (bone.parentIdx == -1)
			bone.position += m_modelOffset;
	}

	// check material list and move/scale verts
	for (DSMesh* mesh : mod.model->meshes)
	{
		// scale vertices
		for (DSVertex& vert : mesh->verts)
		{
			vert.position *= m_modelScale;
			vert.position += m_modelOffset;
		}

		// if material is not found, add new one
		const int found = GetMaterialIndex(mesh->texture);
		if (found == -1)
		{
			if (m_materials.numElem() - 1 == MAX_STUDIOMATERIALS)
			{
				MsgError("Exceeded used material count (MAX_STUDIOMATERIALS = %d)!", MAX_STUDIOMATERIALS);
				break;
			}
			GenMaterialDesc& desc = m_materials.append();
			strcpy(desc.materialname, mesh->texture);
		}
	}

	return true;
}

//************************************
// Frees model ref
//************************************
void CEGFGenerator::FreeModel(GenModel& mod )
{
	mod.model = nullptr;
	mod.shapeData = nullptr;
}

void CEGFGenerator::LoadModelsFromFBX(const EGFFBXSourceDesc& fbxSource)
{
	const EqString modelPath = fnmPathCombine(m_refsPath, fbxSource.file);

	Msg("Using FBX Source '%s'\n", fbxSource.file.ToCString());

	Array<DSModelContainer> fbxModels(PP_SL);
	if (!LoadFBX(fbxModels, modelPath))
		return;

	for (const EGFFBXModelDesc& modelDesc : fbxSource.models)
	{
		const int foundIdx = arrayFindIndexF(fbxModels, [&modelDesc](const DSModelContainer& cont) {
			return !cont.model->name.CompareCaseIns(modelDesc.fbxModel);
		});

		if (foundIdx == -1)
			continue;

		const DSModelContainer& cont = fbxModels[foundIdx];

		GenModel mod;
		mod.name = modelDesc.name;
		mod.model = cont.model;
		mod.shapeData = cont.shapeData;
		mod.transform = cont.transform;

		// DRVSYN: vertex order for damaged model
		if (modelDesc.shapeBy.Length())
		{
			mod.shapeIndex = FindShapeKeyIndex(*mod.shapeData, modelDesc.shapeBy);
			if (mod.shapeIndex == -1)
				MsgError("Error: shapeBy - Can't find shape key %s in model %s (ref %s)\n", modelDesc.shapeBy.ToCString(), mod.model->name.ToCString(), mod.name.ToCString());
		}

		if (!PostProcessDSM(mod))
			return;

		const int newModelIndex = m_modelrefs.append(mod);

		// Start a new LOD. LOD has a name of reference
		GenLODList& lodModel = m_modelLodLists.append();
		lodModel.lodmodels.append(newModelIndex);
		lodModel.name = modelDesc.name;

		const int nVerts = GetTotalVertsOfDSM(*mod.model);

		Msg("Adding reference %s as '%s' with %d triangles (in %d meshes), %d bones\n",
			mod.model->name.ToCString(),
			modelDesc.name.ToCString(),
			nVerts / 3,
			mod.model->meshes.numElem(),
			mod.model->bones.numElem());
	}
}

//************************************
// Loads reference model files, several files are merged into one model
//************************************
int CEGFGenerator::LoadModelRef(const EGFModelRefDesc& modelRef)
{
	if (modelRef.shapeBy.Length())
		Msg("Model shape key is '%s'\n", modelRef.shapeBy.ToCString());

	// load the models
	Array<GenModel> models(PP_SL);
	for (const EqString& fileName : modelRef.files)
	{
		Msg("Loading model '%s'\n", fileName.ToCString());

		GenModel mod;
		if (!LoadModel(fileName, mod))
			continue;

		// set model to as part name
		mod.name = modelRef.name;

		if (modelRef.shapeBy.Length())
		{
			mod.shapeIndex = FindShapeKeyIndex(*mod.shapeData, modelRef.shapeBy);
			if (mod.shapeIndex == -1)
				MsgError("Error: shapeBy - Can't find shape key %s in model %s (ref %s)\n", modelRef.shapeBy.ToCString(), mod.model->name.ToCString(), mod.name.ToCString());
		}

		// add finally
		models.append(mod);
	}

	if (models.isEmpty())
	{
		MsgError("got model definition '%s', but nothing added\n", modelRef.name.ToCString());
		return -1;
	}

	GenModel mref;
	if (models.numElem() > 1)
	{
		// merge the models
		DSModelPtr merged = CRefPtr_new(DSModel);

		// set model to as part name
		merged->name = modelRef.name;

		for (int i = 0; i < models.numElem(); i++)
		{
			DSModel* model = models[i].model;

			if (i == 0)
			{
				merged->bones.append(model->bones);
				model->bones.clear();
			}

			merged->meshes.append(model->meshes);
			model->meshes.clear();

			FreeModel(models[i]);
		}

		mref.model = merged;
		mref.shapeData = nullptr;
		mref.name = merged->name;
	}
	else
	{
		mref = models[0];
	}

	const int modelIdx = m_modelrefs.append(mref);

	GenLODList& lodList = m_modelLodLists.append();
	lodList.lodmodels.append(modelIdx);
	lodList.name = mref.name;

	const int nVerts = GetTotalVertsOfDSM(*mref.model);
	Msg("Adding reference %s as '%s' with %d triangles (in %d meshes), %d bones\n",
		modelRef.files[0].ToCString(),
		mref.name.ToCString(),
		nVerts / 3,
		mref.model->meshes.numElem(),
		mref.model->bones.numElem());

	return modelIdx;
}

//************************************
// Loads reference models
//************************************
bool CEGFGenerator::LoadModels(const ModelScriptDesc& script)
{
	MsgWarning("\nLoading models\n");

	m_modelScale = script.globalScale;
	m_modelOffset = script.globalOffset;

	for (const EGFFBXSourceDesc& fbxSource : script.fbxSources)
		LoadModelsFromFBX(fbxSource);

	for (const EGFModelRefDesc& modelRef : script.models)
		LoadModelRef(modelRef);

	if(m_modelrefs.isEmpty())
	{
		MsgError("Error! Model must have at least one reference!\n");
		MsgWarning("usage: model <part name> <*.esm|*.fbx|*.obj| path>\n");
		return false;
	}

	Msg("Added %d model references\n", m_modelrefs.numElem());

	// Add dummy (used for LODs)
	GenModel mod{ CRefPtr_new(DSModel), nullptr, identity4, "_dummy" };
	mod.model->name = "_dummy";
	const int modelIdx = m_modelrefs.append(mod);

	GenLODList& dummyLodModel = m_modelLodLists.append();
	dummyLodModel.lodmodels.append(modelIdx);
	dummyLodModel.name = mod.name;

	return true;
}

//************************************
// Loads LOD models
//************************************
void CEGFGenerator::LoadLodData(const EGFLodDesc& lodDesc, int lodIdx)
{
	for (const EGFLodReplaceDesc& replace : lodDesc.replace)
	{
		if (replace.target.Length() == 0 || replace.replaceBy.Length() == 0)
		{
			MsgError("replace - insufficient args\n  Example: 'replace target_model replace_to'\n");
			continue;
		}

		GenLODList* lodgroup = FindModelLodGroupByName(replace.target);
		if (!lodgroup)
		{
			MsgError("replace - no such reference named %s\n", replace.target.ToCString());
			continue;
		}

		int replaceByModel = FindModelIndexByName(replace.replaceBy);
		if(replaceByModel == -1)
		{
			// try load from file
			EGFModelRefDesc modelRef;
			modelRef.name = EqString::Format("%s_l%d", replace.target.ToCString(), lodIdx);
			modelRef.files.append(replace.replaceBy);
			replaceByModel = LoadModelRef(modelRef);
		}

		if (replaceByModel == -1)
		{
			MsgError("replace - can't replace '%s' - missing model %s\n", replace.target.ToCString(), replace.replaceBy.ToCString());
			continue;
		}

		lodgroup->lodmodels.append(replaceByModel);
	}

	for (const EGFLodSimplifyDesc& simplify : lodDesc.simplify)
	{
		if (simplify.target.Length() == 0)
		{
			MsgError("simplify - insufficient args\n  Example: 'simplify target_model 0.25'\n");
			continue;
		}

		GenLODList* lodgroup = FindModelLodGroupByName(simplify.target);
		if (!lodgroup)
		{
			MsgError("simplify - no such reference named %s\n", simplify.target.ToCString());
			continue;
		}

		GenModel newModel = m_modelrefs[lodgroup->lodmodels[0]];
		newModel.simplifyThreshold = simplify.threshold;
		newModel.name.AppendFmt("_lod_%g", simplify.threshold * 100);

		const int replaceByModel = m_modelrefs.append(newModel);
		lodgroup->lodmodels.append(replaceByModel);
	}
}

//************************************
// Loads LODs
//************************************
void CEGFGenerator::LoadLods(const ModelScriptDesc& script)
{
	MsgWarning("\nLoading LODs\n");

	// always add first default lod
	studioLodParams_t lod;
	lod.distance = 0.0f;
	lod.flags = 0;
	m_lodparams.append(lod);

	for (const EGFLodDesc& lodDesc : script.lods)
	{
		// lod <distance> without models
		if (lodDesc.replace.isEmpty() && lodDesc.simplify.isEmpty())
			continue;

		if (m_lodparams.numElem() + 1 >= MAX_MODEL_LODS)
		{
			MsgError("Reached max lod count (MAX_MODEL_LODS = %d)!", MAX_MODEL_LODS);
			return;
		}

		const int lodIdx = m_lodparams.numElem();

		studioLodParams_t& newlod = m_lodparams.append();
		newlod.distance = lodDesc.distance;
		newlod.flags = 0;

		if (!lodDesc.flag.CompareCaseIns("manual"))
			newlod.flags |= STUDIO_LOD_FLAG_MANUAL;

		LoadLodData(lodDesc, lodIdx);

		Msg("Added lod %d, distance: %2f\n", lodIdx, lodDesc.distance);
	}
}

//************************************
// Load body groups
//************************************
bool CEGFGenerator::LoadBodyGroups(const ModelScriptDesc& script)
{
	for (const EGFBodyGroupDesc& bodyGroupDesc : script.bodyGroups)
	{
		if (bodyGroupDesc.model.Length())
		{
			const int lodIndex = FindModelLodIdGroupByName(bodyGroupDesc.model);
			if (lodIndex == -1)
			{
				MsgError("reference '%s' not found for bodygroup '%s'\n", bodyGroupDesc.model.ToCString(), bodyGroupDesc.name.ToCString());
				return false;
			}

			studioBodyGroup_t& bodygroup = m_bodygroups.append();
			strcpy(bodygroup.name, bodyGroupDesc.name);
			bodygroup.lodModelIndex = lodIndex;

			++m_modelLodLists[lodIndex].used;

			Msg("Added body group '%s'\n", bodygroup.name);
		}
		else if (bodyGroupDesc.models.numElem())
		{
			MsgError("%s error - Multi-model body groups NOT YET SUPPORTED - tell a programmer!\n", bodyGroupDesc.name.ToCString());
			// TODO: multi-model body groups support
		}
		else
		{
			MsgError("Invalid body group string format\n");
			MsgWarning("usage: bodygroup \"(name)\" \"(reference)\"\n");
			MsgWarning("	or\n");
			MsgWarning("usage: bodygroup \"(name)\" { <references> }\n");
		}
	}

	if(m_bodygroups.isEmpty())
	{
		MsgError("Model must have at least one body group\n");
	}

	return true;
}

//************************************
// Load material groups
//************************************
bool CEGFGenerator::LoadSkins(const ModelScriptDesc& script)
{
	MsgInfo("* Default materialGroup:\n\t");
	for (GenMaterialDesc& gm : m_materials)
		MsgInfo("%s ", gm.materialname);
	MsgInfo("\n");

	for (const EGFSkinDesc& skin : script.skins)
	{
		const Array<EqString>& materialGroup = skin.materials;
		if (skin.name.Length() == 0 || materialGroup.isEmpty())
		{
			MsgError("skin: must have a name and material names as values!\n");
			MsgError("	usage: skin <name> \"<material1>\" \"<material2>\" ... \"<materialN>\"\n");
			return false;
		}

		if (materialGroup.numElem() != m_materials.numElem())
		{
			MsgError("skin %s: must have same material count specified (%d)!\n", skin.name.ToCString(), m_materials.numElem());
			MsgError("	usage: skin <name> \"<material1>\" \"<material2>\" ... \"<materialN>\"\n");
			return false;
		}

		GenSkin* group = PPNew GenSkin();
		group->name = skin.name;
		m_skins.append(group);

		MsgInfo("Added skin %s: ", skin.name.ToCString());

		for (const EqString& materialName : materialGroup)
		{
			// create new material
			GenMaterialDesc& desc = group->materials.append();
			strcpy(desc.materialname, materialName);

			MsgInfo("   %s", desc.materialname);
		}

		MsgInfo("\n");
	}

	return true;
}

//************************************
// returns bone index for availablity in list
//************************************
static int BoneListGetBoneIndex(const char* pszName, const ArrayCRef<DSBone> bones)
{
	return arrayFindIndexF(bones, [&](const DSBone& bone) {
		return bone.name.CompareCaseIns(pszName) == 0;
	});
}

//************************************
// Checks bone for availablity in list
//************************************
static bool BoneListCheckForBone(const char* pszName, const ArrayCRef<DSBone> bones)
{
	return BoneListGetBoneIndex(pszName, bones) != -1;
}


//************************************
// Remaps vertex bone indices new_bones
//************************************
static void BoneRemapDSMGroup(DSMesh& mesh, const ArrayRef<DSBone> oldBones, ArrayCRef<DSBone> newBones)
{
	for(DSVertex& vertex : mesh.verts)
	{
		for(DSWeight& weight : vertex.weights)
		{
			// find bone in new list by bone name in old list
			// and point to bone in new list
			weight.bone = BoneListGetBoneIndex(oldBones[weight.bone].name, newBones);
		}
	}
}

//************************************
// Remaps vertex bone indices and merges skeleton
//************************************
static void BoneMergeRemapDSM(DSModel& model, ArrayCRef<DSBone> newBones)
{
	// remap meshes
	for(DSMesh* mesh : model.meshes)
		BoneRemapDSMGroup(*mesh, model.bones, newBones);

	// copy new skeleton
	model.bones.clear();
	model.bones.append(newBones.ptr(), newBones.numElem());
}

//************************************
// Merges all bones of all models
//************************************
void CEGFGenerator::MergeBones()
{
	if(m_bones.isEmpty())
		return;

	MsgWarning("\nMerging bones\n");

	// dissolve bones that has 0 vertex refs

	// first, load all bones into the single list, as unique
	Array<DSBone> allBones(PP_SL);

	for(const GenModel& gm : m_modelrefs)
	{
		for(DSBone& bone : gm.model->bones)
		{
			// not found in new list? add
			if(!BoneListCheckForBone(bone.name, allBones))
			{
				// copy bone
				const int boneIdx = allBones.numElem();

				DSBone& cloneBone = allBones.append();
				cloneBone = bone;
				cloneBone.boneIdx = boneIdx;
			}
		}
	}

	// relink parent bones
	for(DSBone& bone : allBones)
		bone.parentIdx = BoneListGetBoneIndex(bone.parentName, allBones);

	// All DSM vertices must be remapped now...
	for(GenModel& gm : m_modelrefs)
		BoneMergeRemapDSM(*gm.model, allBones);
}

//************************************
// Builds bone chains
//************************************
void CEGFGenerator::BuildBoneChains()
{
	Msg("Bones:\n");

	// using a first reference since it's already remapped
	DSModel* model = m_modelrefs[0].model;

	// make bone list first
	for(DSBone& bone : model->bones)
	{
		GenBone& cbone = m_bones.append();
		cbone.refBone = &bone;

		Msg(" %s\n", cbone.refBone->name.ToCString());
	}

	Msg("  total bones: %d\n", m_bones.numElem());

	// set parents
	for(int i = 0; i < m_bones.numElem(); i++)
	{
		const int parentIdx = model->bones[i].parentIdx;

		if(parentIdx == -1)
			m_bones[i].parent = nullptr;
		else
			m_bones[i].parent = &m_bones[parentIdx];
	}

	// build child lists
	for(GenBone& gb : m_bones)
	{
		if(gb.parent)
			gb.parent->childs.append(&gb);
	}
}

//************************************
// Loads material pathes to use in engine
//************************************
bool CEGFGenerator::LoadMaterialPaths(const ModelScriptDesc& script)
{
	MsgWarning("\nAdding material paths\n");

	for (const EqString& path : script.materialPaths)
	{
		materialPathDesc_t& desc = m_matPaths.append();

		// NOTE: the separator is always appended
		if (path.Length())
			strcpy(desc.searchPath, EqString::Format("%s/", path.ToCString()).ToCString());
		else
			strcpy(desc.searchPath, path.ToCString());

		Msg("   '%s'\n", desc.searchPath);
	}

	m_notextures = (script.noTextures.set && script.noTextures.value) || (script.noMaterials.set && script.noMaterials.value);

	if(m_matPaths.isEmpty() && m_notextures == false)
	{
		MsgError("Error! Model must have at least one materialpath!\n");
		return false;
	}

	if(m_matPaths.numElem() > 0)
		Msg(" %d material paths total\n", m_matPaths.numElem());

	return true;
}

//************************************
// Loads motion package names
//************************************
bool CEGFGenerator::LoadMotionPackagePaths(const ModelScriptDesc& script)
{
	for (const EqString& packageName : script.motionPackages)
	{
		// FIXME: checks the LOD count instead of the motion package count
		if(m_lodparams.numElem() + 1 >= MAX_MOTIONPACKAGES)
		{
			MsgError("Exceeded motion packages count (MAX_MOTIONPACKAGES = %d)!", MAX_MOTIONPACKAGES);
			return false;
		}

		motionPackageDesc_t& desc = m_motionpacks.append();
		strcpy(desc.packageName, packageName);
	}

	if(m_motionpacks.numElem() > 0)
		Msg("Added %d external motion packages\n", m_motionpacks.numElem());

	return true;
}

//************************************
// Loads IK chain
//************************************
void CEGFGenerator::LoadIKChain(const EGFIKChainDesc& chainDesc)
{
	if (chainDesc.name.Length() == 0 || chainDesc.effector.Length() == 0)
	{
		MsgError("Too few arguments for 'ikchain'\n");
		MsgWarning("usage: ikchain (bone name) (effector bone name)\n");
		return;
	}

	GenBone* effectorBone = FindBoneByName(chainDesc.effector);
	if (!effectorBone)
	{
		MsgError("ikchain: effector bone %s not found\n", chainDesc.effector.ToCString());
		return;
	}

	GenIKChain ikCh;
	strcpy(ikCh.name, chainDesc.name);

	// fill link list
	for (GenBone* bone = effectorBone; bone; bone = bone->parent)
	{
		GenIKLink& link = ikCh.links.append();
		link.damping = 1.0f;
		link.bone = bone;
		link.mins = Vector3D(-360);
		link.maxs = Vector3D(360);
	}

	auto findLink = [&ikCh](const EqString& boneName) -> GenIKLink* {
		for (GenIKLink& link : ikCh.links)
		{
			if (!link.bone->refBone->name.CompareCaseIns(boneName))
				return &link;
		}
		return nullptr;
	};

	for (const EGFIKDampingDesc& damping : chainDesc.damping)
	{
		if (GenIKLink* link = findLink(damping.bone))
			link->damping = damping.damping;
	}

	for (const EGFIKLimitsDesc& limits : chainDesc.linkLimits)
	{
		GenIKLink* link = findLink(limits.bone);
		if (!link)
		{
			MsgError("link_limits: bone '%s' not found\n", limits.bone.ToCString());
			continue;
		}

		link->mins = limits.mins;
		link->maxs = limits.maxs;
	}

	m_ikchains.append(ikCh);
}

//************************************
// Loads ik chains if available
//************************************
void CEGFGenerator::LoadIKChains(const ModelScriptDesc& script)
{
	MsgWarning("\nLoading IK chains\n");

	for (const EGFIKChainDesc& chainDesc : script.ikChains)
	{
		// ikchain <name> <effector> without a section
		if (chainDesc.damping.isEmpty() && chainDesc.linkLimits.isEmpty())
			continue;

		LoadIKChain(chainDesc);
	}

	if(m_ikchains.numElem() > 0)
		Msg("Parsed %d IK chains\n", m_ikchains.numElem());
}

//************************************
// Loads attachments if available
//************************************
void CEGFGenerator::LoadAttachments(const ModelScriptDesc& script)
{
	MsgWarning("\nLoading attachments\n");

	for (const EGFAttachmentDesc& attachDesc : script.attachments)
	{
		if (attachDesc.name.Length() == 0 || attachDesc.bone.Length() == 0)
		{
			MsgError("Invalid attachment definition\n");
			MsgWarning("usage: attachment (name) (boneName or \"none\") (rotation x y z) (position x y z)\n");
			continue;
		}

		const GenBone* pBone = nullptr;
		if (attachDesc.bone.CompareCaseIns("none"))
		{
			pBone = FindBoneByName(attachDesc.bone);
			if (!pBone)
			{
				MsgError("Can't find bone %s for attachment %s\n", attachDesc.bone.ToCString(), attachDesc.name.ToCString());
				continue;
			}
		}

		const int existingTransform = arrayFindIndexF(m_transforms, [&](const studioTransform_t& tr)
		{
			return !attachDesc.name.CompareCaseIns(tr.name);
		});

		if (existingTransform != -1)
		{
			MsgError("Updating transform '%s' with bone attachment '%s'\n", attachDesc.bone.ToCString(), attachDesc.name.ToCString());
			m_transforms[existingTransform].attachBoneIdx = pBone ? pBone->refBone->boneIdx : EGF_INVALID_IDX;
			continue;
		}

		studioTransform_t& attach = m_transforms.append();
		strcpy(attach.name, attachDesc.name);

		attach.transform = identity4;
		attach.transform.setRotation(DEG2RAD(attachDesc.rotation));
		// on a bone the transform is in the bone space, the offset moves only the model space ones (like the root bones)
		attach.transform.setTranslation(m_modelScale * attachDesc.position + (pBone ? vec3_zero : m_modelOffset));
		attach.attachBoneIdx = pBone ? pBone->refBone->boneIdx : EGF_INVALID_IDX;

		MsgInfo("Adding custom transform attachment %s\n", attach.name);
	}

	if(m_transforms.numElem())
		Msg("Total transforms: %d\n", m_transforms.numElem());
}

void CEGFGenerator::GeneratePOD(IFileStream* stream)
{
	MsgWarning("\nWriting physics objects...\n");
	m_physModels.WriteToStream(stream);
}

// CEqStudioGeom::LoadSkinDescFile: the material paths and a key per skin with a material per model
// material, the model materials are the used ones in the EGF order
void CEGFGenerator::GenerateSkins(IFileStream* stream)
{
	MsgWarning("\nWriting skins...\n");

	KVSection section;
	for (const materialPathDesc_t& matPath : m_matPaths)
		section.CreateSection("materialPath", matPath.searchPath);

	for (const GenSkin* skin : m_skins)
	{
		KVSection& skinKey = section.CreateSection(skin->name);
		for (const GenMaterialDesc* usedMaterial : m_usedMaterials)
		{
			const int materialIdx = usedMaterial - m_materials.ptr();
			skinKey.AddValue(EqString(fnmPathStripExt(skin->materials[materialIdx].materialname)));
		}
	}

	KeyValues::WriteText(stream, section);
}

void CEGFGenerator::Cleanup()
{
	for (int i = 0; i < m_skins.numElem(); ++i)
		delete m_skins[i];
	m_skins.clear();

	for (int i = 0; i < m_modelrefs.numElem(); i++)
		FreeModel(m_modelrefs[i]);

	m_modelrefs.clear(true);
	m_modelLodLists.clear(true);
	m_lodparams.clear(true);
	m_motionpacks.clear(true);
	m_matPaths.clear(true);
	m_ikchains.clear(true);
	m_bones.clear(true);
	m_transforms.clear(true);
	m_bodygroups.clear(true);
	m_materials.clear(true);
	m_usedMaterials.clear(true);
}

void CEGFGenerator::SetRefsPath(const char* path)
{
	m_refsPath = path;
}

void CEGFGenerator::SetOutputFilename(const char* filename)
{
	m_outputFilename = filename;
}

bool CEGFGenerator::InitFromKeyValues(const char* filename)
{
	// the script with its base scripts
	ModelScriptDesc script;
	if (!EGFLoadScriptDesc(filename, script))
		return false;

	// strip filename to set reference models path
	SetRefsPath(fnmPathStripName(filename));
	MsgWarning("\nCompiling script \"%s\"\n", filename);

	return InitFromDesc(script);
}

bool CEGFGenerator::InitFromKeyValues(const KVSection& kvs)
{
	ModelScriptDesc script;
	KeyValues::ParseDesc(script, kvs);
	return InitFromDesc(script);
}

void CEGFGenerator::LoadPhysModels(const ModelScriptDesc& script)
{
	for (const PhysObjectDesc& physDesc : script.physics)
	{
		if (physDesc.model.Length() == 0)
		{
			MsgError("*ERROR* no model for physics object '%s' defined\n", physDesc.name.Length() ? physDesc.name.ToCString() : "unnamed");
			continue;
		}

		DSModel* physModel = nullptr;
		if (GenModel* foundRef = FindModelByName(physDesc.model))
		{
			physModel = foundRef->model;
			if (!physModel)
			{
				MsgError("*ERROR* no such model '%s' for physics\n", physDesc.model.ToCString());
				continue;
			}
		}
		else
		{
			// scaling already performed here
			GenModel model;
			if (!LoadModel(physDesc.model, model))
			{
				MsgError("*ERROR* Cannot find model reference '%s'\n", physDesc.model.ToCString());
				continue;
			}

			m_modelrefs.append(model);
			physModel = model.model;
		}

		MsgWarning("\nAdding physics object %s...\n", physDesc.name.ToCString());

		// append object
		m_physModels.GenerateGeometry(physModel, physDesc, false);
	}
}

//************************************
// main function of script compilation
//************************************
bool CEGFGenerator::InitFromDesc(const ModelScriptDesc& script)
{
	// set source path if defined by script
	if (script.sourcePath.Length())
		m_refsPath = fnmPathCombine(m_refsPath, script.sourcePath);

	// get new model filename
	SetOutputFilename(script.modelFileName);

	if(m_outputFilename.Length() == 0)
	{
		MsgError("No output model file name specified in the script ('modelfilename')\n");
		return false;
	}

	// try load models
	if (!LoadModels(script))
		return false;

	// load lod/replacement data
	LoadLods(script);

	// parse body groups
	if (!LoadBodyGroups(script))
		return false;

	if (!LoadSkins(script))
		return false;

	// merge bones first
	MergeBones();

	// build bone chain after loading models
	BuildBoneChains();

	// load material paths - needed for material system.
	if (!LoadMaterialPaths(script))
		return false;

	// external motion packages
	LoadMotionPackagePaths(script);

	// load attachments if available
	LoadAttachments(script);

	// load ik chains if available
	LoadIKChains(script);

	// load and pre-generate physics models as final operation
	LoadPhysModels(script);

	return true;
}