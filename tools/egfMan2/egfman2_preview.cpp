//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - preview package: compiled files in memory for the viewer
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "egfman2_preview.h"

// a read-only stream over a compiled file, keeps the file data while it is read
class CPreviewFileStream : public CMemoryStream
{
public:
	CPreviewFileStream(const CRefPtr<CMemoryStream>& data)
		: CMemoryStream(PP_SL), m_data(data)
	{
		Open(data->GetBasePointer(), data->GetSize());
	}

private:
	CRefPtr<CMemoryStream>	m_data;
};

// the game path of a package file name ("<search path dir>/$preview$/<game path>"), empty if it is
// not a preview path
static EqString PreviewGamePath(const char* filename)
{
	EqString path(filename);
	fnmPathFixSeparators(path);

	const EqStringRef prefix = CPreviewPackageReader::PREFIX;
	const int prefixPos = path.Find(prefix);
	if (prefixPos == -1)
		return EqString::EmptyStr;

	return path.Right(path.Length() - prefixPos - prefix.Length() - 1);
}

EqString PreviewPath(const char* gamePath)
{
	return fnmPathCombine(CPreviewPackageReader::PREFIX, gamePath);
}

CPreviewPackageReader::CPreviewPackageReader()
{
	m_name = PREFIX;
}

void CPreviewPackageReader::SetFiles(ArrayCRef<EGFScriptOutputFile> files)
{
	Threading::CScopedMutex m(m_mutex);
	for (const EGFScriptOutputFile& file : files)
	{
		EGFScriptOutputFile newFile = file;
		fnmPathFixSeparators(newFile.fileName);

		const int fileIdx = arrayFindIndexF(m_files, [&newFile](const EGFScriptOutputFile& other) {
			return !other.fileName.CompareCaseIns(newFile.fileName);
		});

		if (fileIdx != -1)
			m_files[fileIdx] = newFile;
		else
			m_files.append(newFile);
	}
}

void CPreviewPackageReader::Clear()
{
	Threading::CScopedMutex m(m_mutex);
	m_files.clear();
}

bool CPreviewPackageReader::IsEmpty() const
{
	Threading::CScopedMutex m(m_mutex);
	return m_files.isEmpty();
}

int CPreviewPackageReader::GetFileCount() const
{
	Threading::CScopedMutex m(m_mutex);
	return m_files.numElem();
}

int CPreviewPackageReader::FindFileIndex(const char* filename) const
{
	const EqString gamePath = PreviewGamePath(filename);
	if (gamePath.Length() == 0)
		return -1;

	Threading::CScopedMutex m(m_mutex);
	return arrayFindIndexF(m_files, [&gamePath](const EGFScriptOutputFile& file) {
		return !file.fileName.CompareCaseIns(gamePath);
	});
}

IFileStreamPtr CPreviewPackageReader::OpenFile(int fileIndex) const
{
	Threading::CScopedMutex m(m_mutex);
	if (!m_files.inRange(fileIndex))
		return nullptr;

	return IFileStreamPtr(CRefPtr_new(CPreviewFileStream, m_files[fileIndex].data));
}

IFileStreamPtr CPreviewPackageReader::Open(int fileIndex, int openFlags)
{
	if (openFlags != FS_OPEN_READ)
		return nullptr;

	return OpenFile(fileIndex);
}

IFileStreamPtr CPreviewPackageReader::Open(const char* filename, int openFlags)
{
	if (openFlags != FS_OPEN_READ)
		return nullptr;

	const EqString gamePath = PreviewGamePath(filename);
	if (gamePath.Length() == 0)
		return nullptr;

	if (IFileStreamPtr file = OpenFile(FindFileIndex(filename)))
		return file;

	// not compiled: the game file
	return g_fileSystem->Open(gamePath, FS_OPEN_READ);
}

bool CPreviewPackageReader::FileExist(const char* filename) const
{
	const EqString gamePath = PreviewGamePath(filename);
	if (gamePath.Length() == 0)
		return false;

	return FindFileIndex(filename) != -1 || g_fileSystem->FileExist(gamePath);
}
