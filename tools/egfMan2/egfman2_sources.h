//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - source models parsed for the reference lists of the Script tab
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "core/platform/eqtimer.h"
#include "egf/dsm_fbx_loader.h"
#include "egfman2_preview.h"

// the names a source model (DSM) has
struct EGFManSourceModel
{
	EqString		name;					// the model name, the FBX model of an FBX source
	Array<EqString>	shapeKeys{ PP_SL };
	Array<EqString>	bones{ PP_SL };
	Array<EqString>	materials{ PP_SL };		// mesh materials
};

// a source file loaded like the compiler loads it: an FBX has a model per FBX model, the other
// formats (an .esx with the model it references) one model
struct EGFManSourceFile
{
	EqString					path;		// the absolute path
	int64						modifyTime{ 0 };
	double						checkTime{ -1.0 };
	CRefPtr<CMemoryStream>		receivedData;	// the received file it was loaded from, nullptr: the file on disk
	bool						loaded{ false };
	Array<EGFManSourceModel>	models{ PP_SL };
	Array<SharedModel::FBXAnimationInfo>	animations{ PP_SL };	// the animations of an FBX file
};

// Source files are loaded when they are first asked for and loaded again when their modification
// time changes; it is checked once a second. A file received from Blender (the received package)
// is loaded instead of the file on disk, at once when another one is received.
class EGFManSourceCache
{
public:
	~EGFManSourceCache();

	// fileName is relative to refsDir (the script directory with its source_path); nullptr when the
	// file can't be loaded
	const EGFManSourceFile*		Get(const char* refsDir, const char* fileName);
	void						Clear();

	void						SetReceived(const CPreviewPackageReaderPtr& received) { m_received = received; }

private:
	Array<EGFManSourceFile*>	m_files{ PP_SL };
	CPreviewPackageReaderPtr		m_received;
	CEqTimer					m_timer;
};

// adds the name when the list has no such name (case-insensitive, as the compiler finds the names)
void	EGFManAddUniqueName(Array<EqString>& names, const char* name);
bool	EGFManHasName(const Array<EqString>& names, const char* name);
