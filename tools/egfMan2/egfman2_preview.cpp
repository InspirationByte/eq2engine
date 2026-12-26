//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - files in memory over the files on disk
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "egfman2_preview.h"

// a read-only stream over a file in memory, keeps the file data while it is read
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

CPreviewPackageReader::CPreviewPackageReader(const char* prefix)
	: m_prefix(prefix)
{
	m_name = prefix;
}

EqString CPreviewPackageReader::GetPath(const char* path) const
{
	return fnmPathCombine(m_prefix, path);
}

EqString CPreviewPackageReader::GetPreviewPath(const char* gamePath)
{
	return fnmPathCombine(PREVIEW_PREFIX, gamePath);
}

void CPreviewPackageReader::SetCaseRoot(const char* dir)
{
	Threading::CScopedMutex m(m_mutex);
	m_caseRoot = dir;
	fnmPathFixSeparators(m_caseRoot);
}

EqString CPreviewPackageReader::ExtractPath(const char* filename) const
{
	EqString path(filename);
	fnmPathFixSeparators(path);
	const int prefixPos = path.Find(m_prefix);
	if (prefixPos == -1)
		return EqString::EmptyStr;

	return path.Right(path.Length() - prefixPos - m_prefix.Length() - 1);
}

EqString CPreviewPackageReader::DiskPath(const EqString& path) const
{
	Threading::CScopedMutex m(m_mutex);
	if (m_caseRoot.Length() && path.Length() >= m_caseRoot.Length() && !path.Left(m_caseRoot.Length()).CompareCaseIns(m_caseRoot))
		return m_caseRoot + path.Right(path.Length() - m_caseRoot.Length());

	return path;
}

int CPreviewPackageReader::FindPathIndex(const EqString& path) const
{
	return arrayFindIndexF(m_files, [&path](const EGFScriptOutputFile& file) {
		return !file.fileName.CompareCaseIns(path);
	});
}

void CPreviewPackageReader::SetFiles(ArrayCRef<EGFScriptOutputFile> files)
{
	for (const EGFScriptOutputFile& file : files)
		SetFile(file.fileName, file.data);
}

void CPreviewPackageReader::SetFile(const char* path, const CRefPtr<CMemoryStream>& data)
{
	EGFScriptOutputFile newFile{ path, data };
	fnmPathFixSeparators(newFile.fileName);

	Threading::CScopedMutex m(m_mutex);
	const int fileIdx = FindPathIndex(newFile.fileName);
	if (fileIdx != -1)
		m_files[fileIdx] = newFile;
	else
		m_files.append(newFile);
}

void CPreviewPackageReader::RemoveFile(const char* path)
{
	EqString fixedPath(path);
	fnmPathFixSeparators(fixedPath);

	Threading::CScopedMutex m(m_mutex);
	const int fileIdx = FindPathIndex(fixedPath);
	if (fileIdx != -1)
		m_files.removeIndex(fileIdx);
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

CRefPtr<CMemoryStream> CPreviewPackageReader::GetFile(const char* path) const
{
	EqString fixedPath(path);
	fnmPathFixSeparators(fixedPath);

	Threading::CScopedMutex m(m_mutex);
	const int fileIdx = FindPathIndex(fixedPath);
	return fileIdx != -1 ? m_files[fileIdx].data : nullptr;
}

void CPreviewPackageReader::GetFiles(Array<EGFScriptOutputFile>& files) const
{
	Threading::CScopedMutex m(m_mutex);
	files.append(m_files);
}

int CPreviewPackageReader::GetFileCount() const
{
	Threading::CScopedMutex m(m_mutex);
	return m_files.numElem();
}

int CPreviewPackageReader::FindFileIndex(const char* filename) const
{
	const EqString path = ExtractPath(filename);
	if (path.Length() == 0)
		return -1;

	Threading::CScopedMutex m(m_mutex);
	return FindPathIndex(path);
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

	const EqString path = ExtractPath(filename);
	if (path.Length() == 0)
		return nullptr;

	if (IFileStreamPtr file = OpenFile(FindFileIndex(filename)))
		return file;

	// not in memory: the file on disk
	return g_fileSystem->Open(DiskPath(path), FS_OPEN_READ);
}

bool CPreviewPackageReader::FileExist(const char* filename) const
{
	const EqString path = ExtractPath(filename);
	if (path.Length() == 0)
		return false;

	return FindFileIndex(filename) != -1 || g_fileSystem->FileExist(DiskPath(path));
}
