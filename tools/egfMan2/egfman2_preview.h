//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - preview package: compiled files in memory for the viewer
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "dpk/BasePackageFileReader.h"
#include "egf/ScriptBatch.h"

// Files compiled into memory, added to the file system (SP_MOD) for the whole run. A game path under
// "$preview$/" opens the compiled file, or the game file when no compile made it, so a model opened
// as "$preview$/<model>" finds its compiled physics and motion packages and its other files on disk.
// The prefix is not a directory on disk, the file system looks the paths up in the packages.
class CPreviewPackageReader : public CBasePackageReader
{
public:
	static constexpr const char* PREFIX = "$preview$";

	CPreviewPackageReader();

	// replaces the files with the same game paths, keeps the others
	void			SetFiles(ArrayCRef<EGFScriptOutputFile> files);
	void			Clear();
	bool			IsEmpty() const;

	EPackageType	GetType() const override { return PACKAGE_READER_FLAT; }
	bool			InitPackage(const char* filename, const char* name, const char* mountPath) override { return true; }

	int				GetFileCount() const override;
	IFileStreamPtr	Open(const char* filename, int openFlags) override;
	IFileStreamPtr	Open(int fileIndex, int openFlags) override;
	bool			FileExist(const char* filename) const override;
	int				FindFileIndex(const char* filename) const override;

private:
	IFileStreamPtr	OpenFile(int fileIndex) const;

	mutable Threading::CEqMutex	m_mutex;
	Array<EGFScriptOutputFile>	m_files{ PP_SL };
};

using CPreviewPackageReaderPtr = CRefPtr<CPreviewPackageReader>;

// the game path of a file in the preview package
EqString PreviewPath(const char* gamePath);
