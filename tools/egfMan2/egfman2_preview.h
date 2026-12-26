//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - files in memory over the files on disk
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "dpk/BasePackageFileReader.h"
#include "egf/ScriptBatch.h"

// Files in memory, added to the file system (SP_MOD) for the whole run. A path under "<prefix>/" opens
// the file in memory, or the file at the path after the prefix when there is none in memory. The
// prefix is not a directory on disk, so the file system looks such paths up in the packages; the
// path after it is a game path or an absolute one.
//   "$preview$/<game path>": the files compiled from the edited script, so a model opened from it
//   finds its compiled physics and motion packages and its other files on disk.
//   "$blink$/<absolute path>": the source files received from Blender, the script is compiled from
//   them instead of the files on disk.
class CPreviewPackageReader : public CBasePackageReader
{
public:
	static constexpr const char* PREVIEW_PREFIX = "$preview$";
	static constexpr const char* BLINK_PREFIX = "$blink$";

	CPreviewPackageReader(const char* prefix);

	// "<prefix>/<path>"
	EqString		GetPath(const char* path) const;

	// "$preview$/<game path>"
	static EqString	GetPreviewPath(const char* gamePath);

	// The file system gives the paths lowercased; a path under caseRoot gets its case back when the
	// file is opened from disk (the case matters on Linux).
	void			SetCaseRoot(const char* dir);

	// replaces the files with the same paths, keeps the others
	void			SetFiles(ArrayCRef<EGFScriptOutputFile> files);
	void			SetFile(const char* path, const CRefPtr<CMemoryStream>& data);
	void			RemoveFile(const char* path);
	void			Clear();

	bool			IsEmpty() const;

	// the data of the file, nullptr when it is not in memory
	CRefPtr<CMemoryStream>	GetFile(const char* path) const;

	// the files with their paths as they were set
	void			GetFiles(Array<EGFScriptOutputFile>& files) const;

	EPackageType	GetType() const override { return PACKAGE_READER_FLAT; }
	bool			InitPackage(const char* filename, const char* name, const char* mountPath) override { return true; }

	int				GetFileCount() const override;
	IFileStreamPtr	Open(const char* filename, int openFlags) override;
	IFileStreamPtr	Open(int fileIndex, int openFlags) override;
	bool			FileExist(const char* filename) const override;
	int				FindFileIndex(const char* filename) const override;

private:
	// the path after the prefix of a package file name ("<search path dir>/<prefix>/<path>"), empty
	// if the name has no prefix
	EqString		ExtractPath(const char* filename) const;
	EqString		DiskPath(const EqString& path) const;
	int				FindPathIndex(const EqString& path) const;
	IFileStreamPtr	OpenFile(int fileIndex) const;

	mutable Threading::CEqMutex	m_mutex;
	Array<EGFScriptOutputFile>	m_files{ PP_SL };
	EqString					m_prefix;
	EqString					m_caseRoot;
};

using CPreviewPackageReaderPtr = CRefPtr<CPreviewPackageReader>;
