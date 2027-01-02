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
static int64 sourceModifyTime(const char* path)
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

static void sourceReadModel(EGFManSourceModel& out, const DSModel& model, const DSShapeData* shapeData)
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

// loads the file as CEGFGenerator does, from loadPath (the path in the received package)
static bool sourceLoad(EGFManSourceFile& file, const char* loadPath, const char* refsDir)
{
	file.models.clear();
	file.animations.clear();

	const EqString ext(fnmPathExtractExt(file.path));
	if (!ext.CompareCaseIns("fbx"))
	{
		Array<DSModelContainer> containers(PP_SL);
		if (!LoadFBX(containers, loadPath, &file.animations))
			return false;

		for (const DSModelContainer& container : containers)
			sourceReadModel(file.models.append(), *container.model, container.shapeData);
		return true;
	}

	EqString modelPath = loadPath;
	DSShapeDataPtr shapeData;
	if (!ext.CompareCaseIns("esx"))
	{
		// the shape file references the model
		shapeData = CRefPtr_new(DSShapeData);
		if (LoadESXShapes(*shapeData, loadPath))
			modelPath = fnmPathCombine(refsDir, shapeData->reference);
		else
			shapeData = nullptr;
	}

	DSModelPtr model = CRefPtr_new(DSModel);
	if (!LoadSharedModel(*model, modelPath))
		return false;

	sourceReadModel(file.models.append(), *model, shapeData);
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

	const CRefPtr<CMemoryStream> receivedData = m_received ? m_received->GetFile(path) : nullptr;
	const double time = m_timer.GetTime();
	if (receivedData != file->receivedData || file->checkTime < 0.0 || time - file->checkTime >= s_sourceCheckInterval)
	{
		file->checkTime = time;
		const int64 modifyTime = sourceModifyTime(path);
		if (receivedData != file->receivedData || (!receivedData && modifyTime != file->modifyTime) || fileIdx == -1)
		{
			file->modifyTime = modifyTime;
			file->receivedData = receivedData;
			if (!receivedData && modifyTime == 0)
				file->loaded = false;
			else if (m_received)
			{
				// through the received package: the model an .esx references may be received too
				const EqString absRefsDir(g_fileSystem->GetAbsoluteFullPath(SP_ROOT, refsDir));
				file->loaded = sourceLoad(*file, m_received->GetPath(path), m_received->GetPath(absRefsDir));
			}
			else
				file->loaded = sourceLoad(*file, path, refsDir);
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
