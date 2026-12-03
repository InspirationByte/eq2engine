//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - source models parsed for the reference lists of the Script tab
//////////////////////////////////////////////////////////////////////////////////

#include <sys/stat.h>

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "egf/dsm_loader.h"
#include "egf/dsm_esm_loader.h"
#include "egf/dsm_fbx_loader.h"
#include "egfman2_sources.h"

using namespace SharedModel;

static constexpr double s_sourceCheckInterval = 1.0;

void EGFManAddUniqueName(Array<EqString>& names, const char* name)
{
	if (*name && !EGFManHasName(names, name))
		names.append(name);
}

bool EGFManHasName(const Array<EqString>& names, const char* name)
{
	return arrayFindIndexF(names, [name](const EqString& other) { return !other.CompareCaseIns(name); }) != -1;
}

// 0 when there is no such file
static int64 SourceModifyTime(const char* path)
{
#ifdef _WIN32
	struct _stat64 st;
	if (_stat64(path, &st) != 0)
		return 0;
#else
	struct stat st;
	if (stat(path, &st) != 0)
		return 0;
#endif
	return (int64)st.st_mtime;
}

static void SourceReadModel(EGFManSourceModel& out, const DSModel& model, const DSShapeData* shapeData)
{
	out.name = model.name;
	for (const DSBone& bone : model.bones)
		out.bones.append(bone.name);

	for (const DSMesh* mesh : model.meshes)
		EGFManAddUniqueName(out.materials, mesh->texture);

	if (shapeData)
	{
		for (const DSShapeKey* shapeKey : shapeData->shapes)
			out.shapeKeys.append(shapeKey->name);
	}
}

// loads the file as CEGFGenerator does
static bool SourceLoad(EGFManSourceFile& file, const char* refsDir)
{
	file.models.clear();
	file.animations.clear();

	const EqString ext(fnmPathExtractExt(file.path));
	if (!ext.CompareCaseIns("fbx"))
	{
		Array<DSModelContainer> containers(PP_SL);
		if (!LoadFBX(containers, file.path, &file.animations))
			return false;

		for (const DSModelContainer& container : containers)
			SourceReadModel(file.models.append(), *container.model, container.shapeData);
		return true;
	}

	EqString modelPath = file.path;
	DSShapeDataPtr shapeData;
	if (!ext.CompareCaseIns("esx"))
	{
		// the shape file references the model
		shapeData = CRefPtr_new(DSShapeData);
		if (LoadESXShapes(*shapeData, file.path))
			modelPath = fnmPathCombine(refsDir, shapeData->reference);
		else
			shapeData = nullptr;
	}

	DSModelPtr model = CRefPtr_new(DSModel);
	if (!LoadSharedModel(*model, modelPath))
		return false;

	SourceReadModel(file.models.append(), *model, shapeData);
	return true;
}

EGFManSourceCache::~EGFManSourceCache()
{
	Clear();
}

const EGFManSourceFile* EGFManSourceCache::Get(const char* refsDir, const char* fileName)
{
	if (!fileName || !*fileName)
		return nullptr;

	const EqString path(g_fileSystem->GetAbsoluteFullPath(SP_ROOT, EqString(fnmPathCombine(refsDir, fileName))));
	const int fileIdx = arrayFindIndexF(m_files, [&path](const EGFManSourceFile* file) { return !file->path.CompareCaseIns(path); });

	EGFManSourceFile* file = fileIdx != -1 ? m_files[fileIdx] : nullptr;
	if (!file)
	{
		file = PPNew EGFManSourceFile();
		file->path = path;
		m_files.append(file);
	}

	const double time = m_timer.GetTime();
	if (file->checkTime < 0.0 || time - file->checkTime >= s_sourceCheckInterval)
	{
		file->checkTime = time;
		const int64 modifyTime = SourceModifyTime(path);
		if (modifyTime != file->modifyTime || fileIdx == -1)
		{
			file->modifyTime = modifyTime;
			file->loaded = modifyTime != 0 && SourceLoad(*file, refsDir);
		}
	}

	return file->loaded ? file : nullptr;
}

void EGFManSourceCache::Clear()
{
	for (EGFManSourceFile* file : m_files)
		delete file;
	m_files.clear();
}
