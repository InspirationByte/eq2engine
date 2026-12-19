//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Atlas packer - main code
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "core/platform/eqjobmanager.h"
#include "imaging/ImageLoader.h"
#include "imaging/PixWriter.h"
#include "utils/KeyValues.h"
#include "utils/CRC32.h"
#include "texcooker_defs.h"

#ifdef _WIN32
#define popen	_popen
#define pclose	_pclose
#endif

/*

// Configuration structure

// batching configuration
BatchConfig
{
	// application to run
	application "RwgTex.exe";

	// %ARGS% - additional arguments applied by usage aliases
	// %INPUT_FILENAME% - input file name
	// %OUTPUT_FILEPATH% - output file path
	arguments "%ARGS%";

	compression "<CompressionName>"
	{
		application "otherConverter.exe";
		arguments "-etcpack %INPUT_FILENAME% %OUTPUT_FILEPATH%";

		usage default
		{
			sourcepath 	"./0_materials_src/";	// soruce folder
			sourceext	"tga";
			arguments "-etc1";
		}

		usage <UsageName>		// in material: basetexture "texturepath" "usage:<UsageName>"
		{
			sourcepath 	"./0_materials_src/";	// soruce folder
			sourceext	"tga";
			arguments "-etc1";
		}
	}
}

//--------------------------------------------------------------
// Targets down below

Targets
{
	"<TargetName>"
	{
		compression		"<CompressionName>";
		output			"./materials_pc";		// target output folder
	}
}
*/

constexpr EqStringRef s_textureValueIdentifier = "usage:";

enum ETexConvStatus
{
	INIT_STATE = 0,
	CRC_LOADED,
	CONVERTED,
	SKIPPED
};

struct UsageProperties
{
	EqString usageName;

	EqString applicationName;
	EqString applicationArguments;
};

struct BatchConfig
{
	EqString		applicationName; // can be overridden by UsageProperties::applicationName
	EqString		applicationArgumentsTemplate;

	EqString		compressionApplicationArguments;

	UsageProperties defaultUsage{ "default" };
	Array<UsageProperties> usageList{ PP_SL };

	KVSection		crcSec;			// crc list loaded from disk
	KVSection		newCRCSec;		// crc list that will be saved
};

struct TargetProperties
{
	EqString	sourceMaterialPath;
	EqString	sourceImageExt;
	EqString	targetCompression;
	EqString	targetFolder;
};

// CRC pairs
struct TexInfo
{
	EqString			sourceMaterialName;
	EqString			sourcePath;
	UsageProperties*	usage{ nullptr };
	uint32				crc32{ 0 };
	ETexConvStatus		status{ INIT_STATE };
	bool				isArray{ false };
};

class CTextureCooker
{
public:
	bool				Init(const char* confFileName, const char* targetName);
	void				Execute(const CookOptions& options, CEqJobManager& jobMng);

private:
	void				LoadBatchConfig(const KVSection* batchSec);
	bool				AddTexture(const char* sourceMaterialName, const char* texturePath, const char* imageUsage, bool isArray = false);
	bool				CreateArrayImageFile(const char* sourceMaterialName, const Array<EqString>& textureNames, const char* outputFileName, const char* imageUsage);
	void				LoadMaterialImages(const char* sourceMaterialName, const KVSection& kvMaterial);

	void				SearchFolderForMaterialsAndGetTextures(const char* wildcard);
	void				SearchFolderForAtlasesAndConvert(const char* wildcard);

	bool				HasMatchingCRC(uint32 crc);
	void				ProcessMaterial(const EqString& materialFileName);
	void				ProcessTexture(TexInfo& textureInfo);
	UsageProperties*	FindUsage(const char* usageName);

	BatchConfig			m_batchConfig;
	TargetProperties	m_targetProps;

	Array<TexInfo>		m_textureList{ PP_SL };
	Array<EqString>		m_fontTextureList{ PP_SL };
	CookOptions			m_options;
	bool				m_keepOtherCRCs{ false };	// only some materials are converted
};

//-----------------------------------------------------------------------

UsageProperties* CTextureCooker::FindUsage(const char* usageName)
{
	for (int i = 0; i < m_batchConfig.usageList.numElem(); i++)
	{
		UsageProperties& usage = m_batchConfig.usageList[i];
		if (!usage.usageName.CompareCaseIns(usageName))
			return &usage;
	}

	return &m_batchConfig.defaultUsage;
}


void CTextureCooker::LoadBatchConfig(const KVSection* batchSec)
{
	// retrieve application name and arguments
	{
		const char* appName = KV_GetValueString(batchSec->FindSection("application"), 0, nullptr);
		const char* appArguments = KV_GetValueString(batchSec->FindSection("arguments"), 0, nullptr);

		m_batchConfig.applicationName = appName;
		m_batchConfig.applicationArgumentsTemplate = appArguments;
	}

	const KVSection* compressionSec = nullptr;
	for (const KVSection& sec : batchSec->Keys("compression"))
	{
		if (!m_targetProps.targetCompression.CompareCaseIns(KV_GetValueString(&sec, 0, "INVALID")))
		{
			compressionSec = &sec;
			break;
		}
	}

	if (!compressionSec)
	{
		MsgError("Unknown compression preset '%s', check your BatchConfig section\n", m_targetProps.targetCompression.ToCString());
		return;
	}

	m_batchConfig.applicationName = KV_GetValueString(compressionSec->FindSection("application"), 0, m_batchConfig.applicationName);
	m_batchConfig.compressionApplicationArguments = KV_GetValueString(compressionSec->FindSection("arguments"), 0, "");

	// load usages
	for (const KVSection& usageKey : compressionSec->Keys("usage"))
	{
		EqStringRef usageName;
		if (!usageKey.GetValues(usageName))
		{
			MsgWarning("Usage name not specified (in it's value)\n");
			continue;
		}

		UsageProperties usage;
		usage.usageName = usageName;
		usage.applicationName = KV_GetValueString(usageKey.FindSection("application"), 0, m_batchConfig.applicationName);
		usage.applicationArguments = KV_GetValueString(usageKey.FindSection("arguments"), 0, "");

		if (!usageName.CompareCaseIns("default"))
			m_batchConfig.defaultUsage = usage;
		else
			m_batchConfig.usageList.append(usage);
	}
}

bool CTextureCooker::AddTexture(const char* sourceMaterialName, const char* texturePath, const char* imageUsage, bool isArray)
{
	EqString filename = fnmPathCombine(m_targetProps.sourceMaterialPath, texturePath);
	if (!fnmPathHasExt(filename))
		filename = fnmPathApplyExt(filename, m_targetProps.sourceImageExt);

	if (!g_fileSystem->FileExist(filename))
	{
		MsgError("  - texture '%s' does not exists!\n", filename.ToCString());
		return false;
	}

	UsageProperties* usage = FindUsage(imageUsage);
	if (usage == &m_batchConfig.defaultUsage)
		MsgWarning("%s: invalid usage '%s'\n", filename.ToCString(), imageUsage);

	// find conflicting usage and warn user
	const int foundIdx = arrayFindIndexF(m_textureList, [&](const TexInfo& texInfo) {
		return texInfo.sourcePath == texturePath && (texInfo.usage != usage || texInfo.isArray != isArray);
	});

	if (foundIdx != -1)
	{
		MsgError("ERROR %s:\n  Conflicting usages '%s' vs '%s'\n  with material '%s' - SKIPPING!\n", filename.ToCString(), m_textureList[foundIdx].usage->usageName.ToCString(), imageUsage, m_textureList[foundIdx].sourceMaterialName.ToCString());
		return false;
	}

	TexInfo& newInfo = m_textureList.append();
	newInfo.sourceMaterialName = sourceMaterialName;
	newInfo.sourcePath = texturePath;
	newInfo.usage = usage;
	newInfo.isArray = isArray;

	return true;
}

bool CTextureCooker::CreateArrayImageFile(const char* sourceMaterialName, const Array<EqString>& textureNames, const char* outputFileName, const char* imageUsage)
{
	Array<CImage::PTR_T> imgFrames(PP_SL);

	// load frames
	EqString texturePathExt;
	for (const EqString& texName : textureNames)
	{
		CImage::PTR_T img = CRefPtr_new(CImage);

		texturePathExt = fnmPathCombine(m_targetProps.sourceMaterialPath, texName);
		if (img->Load(fnmPathApplyExt(texturePathExt, m_targetProps.sourceImageExt), 0))
		{
			imgFrames.append(img);
		}
		else
		{
			MsgError("Can't open texture \"%s\"\n", texturePathExt.ToCString());
		}
	}

	if (!imgFrames.numElem())
		return false;

	const CImage::PTR_T firstImg = imgFrames.front();
	ASSERT_MSG(firstImg->GetArraySize() == 1, "Texture arrays are not supported when animation table is used.");

	CImage::PTR_T textureImg = CRefPtr_new(CImage);
	ubyte* textureData = textureImg->Create(
		firstImg->GetFormat(),
		firstImg->GetWidth(),
		firstImg->GetHeight(),
		firstImg->GetDepth(),
		firstImg->GetMipMapCount(),
		imgFrames.numElem()
	);

	const int stride = firstImg->GetMipMappedSize(0, firstImg->GetMipMapCount());
	for (CImage* frameImg : imgFrames)
	{
		ASSERT_MSG(firstImg->GetFormat() == frameImg->GetFormat() &&
			firstImg->GetWidth() == frameImg->GetWidth() &&
			firstImg->GetHeight() == frameImg->GetHeight(), "Animated textures must share same format and size");

		memcpy(textureData, frameImg->GetPixels(), stride);
		textureData += stride;
	}

	// We need to save to DDS file with DX10 header
	EqString outFileName = fnmPathCombine(m_targetProps.sourceMaterialPath, outputFileName);
	outFileName = fnmPathApplyExt(outFileName, "dds");

	IFileStreamPtr file = g_fileSystem->Open(outFileName, FS_OPEN_WRITE, SP_ROOT);
	if (!textureImg->SaveDDS(file))
	{
		MsgError("Error while saving '%s'\n", outFileName.ToCString());
		return false;
	}

	AddTexture(sourceMaterialName, fnmPathApplyExt(outputFileName, "dds"), imageUsage, true);
	return true;
}

void CTextureCooker::LoadMaterialImages(const char* sourceMaterialName, const KVSection& kvMaterial)
{
	int textures = 0;
	for (KVSection& key : kvMaterial.Keys())
	{
		EqStringRef texturePath, usageVal;
		if (key.GetValues(texturePath, usageVal) < 2)
			continue;

		EqString imageUsage = usageVal;
		const int usageIdx = imageUsage.ReplaceSubstr(s_textureValueIdentifier, "");
		if (usageIdx == -1)
			continue;

		// has pattern for animated texture?
		int animCountStart = texturePath.Find("[");
		int animCountEnd = -1;
		if (animCountStart != -1 && (animCountEnd = texturePath.Find("]", false, animCountStart)) != -1)
		{
			// load texture array
			EqString textureWildcard = texturePath.Left(animCountStart);
			EqString textureFrameCount = texturePath.Mid(animCountStart + 1, (animCountEnd - animCountStart) - 1);
			int numFrames = atoi(textureFrameCount);

			Array<EqString> textureNames(PP_SL);
			for (int i = 0; i < numFrames; i++)
				textureNames.append(EqString::Format(textureWildcard, i));

			EqString newTextureName = EqString::Format(textureWildcard, numFrames);
			if (CreateArrayImageFile(sourceMaterialName, textureNames, newTextureName, imageUsage))
				textures++;

			// change wildcard to the generated array image
			key.SetValue(newTextureName, 0);
		}
		else
		{
			if(AddTexture(sourceMaterialName, texturePath, imageUsage))
				textures++;
		}
	}

	if (!textures)
	{
		MsgWarning("  - no textures added!\n");
		return;
	}
		
	// make folder structure and clone material file
}

void CTextureCooker::SearchFolderForAtlasesAndConvert(const char* wildcard)
{
	EqString searchFolder(wildcard);
	searchFolder.ReplaceSubstr("*", "");

	CFileSystemFind fsFind(wildcard, SP_ROOT);
	while (fsFind.Next())
	{
		EqStringRef fileName = fsFind.GetPath();
		if (fsFind.IsDirectory() && fileName != EqStringRef(".") && fileName != EqStringRef(".."))
		{
			const EqString searchTemplate = fnmPathCombine(searchFolder, fileName, "*");
			SearchFolderForAtlasesAndConvert(searchTemplate);
		}
		else if(m_options.atlases && fnmPathExtractExt(fileName) == s_atlasFileExt)
		{
			const EqString fullAtlPath = fnmPathCombine(searchFolder, fileName);
			ProcessAtlasFile(fullAtlPath, m_targetProps.sourceMaterialPath);
		}
		else if (m_options.fonts && fnmPathExtractExt(fileName) == s_fontDescFileExt)
		{
			const EqString fullFontPath = fnmPathCombine(searchFolder, fileName);
			ProcessFontFile(fullFontPath, m_targetProps.sourceMaterialPath, m_fontTextureList);
		}
	}
}

void CTextureCooker::SearchFolderForMaterialsAndGetTextures(const char* wildcard)
{
	EqString searchFolder(wildcard);
	searchFolder.ReplaceSubstr("*", "");

	Msg("Search materials: %s\n", wildcard);

	CFileSystemFind fsFind(wildcard, SP_ROOT);
	while (fsFind.Next())
	{
		EqStringRef fileName = fsFind.GetPath();
		if (fsFind.IsDirectory() && fileName[0] != '.')
		{
			const EqString searchTemplate = fnmPathCombine(searchFolder, fileName, "*");
			SearchFolderForMaterialsAndGetTextures(searchTemplate);
		}
		else if(fnmPathExtractExt(fileName) == s_materialFileExt)
		{
			const EqString fullMaterialPath = fnmPathCombine(searchFolder, fileName);
			ProcessMaterial(fullMaterialPath);
		}
	}
}

bool CTextureCooker::HasMatchingCRC(uint32 crc)
{
	for (const KVSection& crcSec : m_batchConfig.crcSec.Keys())
	{
		uint32 checkCRC = strtoul(crcSec.GetName(), nullptr, 10);

		if (checkCRC == crc)
			return true;
	}

	return false;
}

void CTextureCooker::ProcessMaterial(const EqString& materialFileName)
{
	// try to load source material file
	KVSection kvs;
	if (!KV_LoadFromFile(materialFileName, SP_ROOT, kvs))
		return;

	EqString localMaterialFileName = materialFileName + m_targetProps.sourceMaterialPath.Length();
	localMaterialFileName = localMaterialFileName.TrimChar(CORRECT_PATH_SEPARATOR).TrimChar(INCORRECT_PATH_SEPARATOR);
	if (kvs.KeyCount() == 0)
	{
		MsgError("'%s' is not valid material file\n", localMaterialFileName.ToCString());
		return;
	}

	const KVSection& kvMaterial = kvs.KeyAt(0);
	if (!kvMaterial.IsSection())
	{
		MsgError("'%s' is not valid material file\n", localMaterialFileName.ToCString());
		return;
	}

	MsgInfo("Material: '%s'\n", localMaterialFileName.ToCString()); 

	LoadMaterialImages(localMaterialFileName, kvMaterial);

	const EqString atlasFileName = fnmPathApplyExt(localMaterialFileName, s_materialAtlasFileExt);
	const EqString sourceAtlasFileName = fnmPathCombine(m_targetProps.sourceMaterialPath, atlasFileName);
	const EqString targetMaterialFileName = fnmPathCombine(m_targetProps.targetFolder, localMaterialFileName);
	const EqString targetAtlasFileName = fnmPathCombine(m_targetProps.targetFolder, atlasFileName);

	// make target material file path
	g_fileSystem->MakeDir(fnmPathStripName(targetMaterialFileName), SP_ROOT);

	// save material file
	IFileStreamPtr matFile = g_fileSystem->Open(targetMaterialFileName, FS_OPEN_WRITE, SP_ROOT);
	if (matFile)
		KeyValues::WriteText(matFile, kvs);
	else
		MsgError("Cannot save material file '%s'\n", targetMaterialFileName.ToCString());

	// also copy atlas file
	if (g_fileSystem->FileExist(sourceAtlasFileName, SP_ROOT))
	{
		if (!g_fileSystem->FileCopy(sourceAtlasFileName, targetAtlasFileName, true, SP_ROOT))
		{
			MsgWarning("  - cannot copy atlas file!\n");
		}
	}
}

void CTextureCooker::ProcessTexture(TexInfo& textureInfo)
{
	using namespace Threading;
	static CEqMutex crcMutex;

	// before this, create folders...
	EqString sourceFilename = fnmPathCombine(m_targetProps.sourceMaterialPath, textureInfo.sourcePath);
	if (!fnmPathHasExt(sourceFilename))
		sourceFilename = fnmPathApplyExt(sourceFilename, m_targetProps.sourceImageExt);

	const EqString targetFilename = fnmPathCombine(m_targetProps.targetFolder, fnmPathApplyExt(textureInfo.sourcePath, "dds"));
	const EqString targetFilePath = fnmPathStripName(targetFilename).TrimChar(CORRECT_PATH_SEPARATOR);

	// make image folder
	g_fileSystem->MakeDir(targetFilePath, SP_ROOT);

	EqString arguments(m_batchConfig.applicationArgumentsTemplate);
	arguments.ReplaceSubstr(s_argumentsTag, (m_batchConfig.compressionApplicationArguments + " " + textureInfo.usage->applicationArguments));
	arguments.ReplaceSubstr(s_inputFileNameTag, g_fileSystem->GetAbsolutePath(SP_ROOT, sourceFilename));
	arguments.ReplaceSubstr(s_outputFilePathTag, g_fileSystem->GetAbsolutePath(SP_ROOT, targetFilePath));

	// generate CRC from image file content and arguments it's going to be built
	uint32 srcCRC = g_fileSystem->GetFileCRC32(sourceFilename, SP_ROOT);
	CRC32_UpdateChecksum(srcCRC, arguments, arguments.Length());

	// store new CRC
	{
		CScopedMutex m(crcMutex);
		if (m_keepOtherCRCs)
		{
			// the list holds all textures, drop the old CRC of this one
			KVSection& crcSec = m_batchConfig.newCRCSec;
			for (int i = crcSec.KeyCount() - 1; i >= 0; --i)
			{
				const KVSection& key = crcSec.KeyAt(i);
				if (!sourceFilename.CompareCaseIns(KV_GetValueString(&key, 0, "")))
					crcSec.RemoveSection(&key);
			}
		}
		m_batchConfig.newCRCSec.SetKey(EqString::Format("%u", srcCRC), sourceFilename);
	}

	// now check CRC from loaded file
	if (HasMatchingCRC(srcCRC))
	{
		if (g_fileSystem->FileExist(targetFilename, SP_ROOT))
		{
			MsgInfo("Skipping %s: %s...\n", textureInfo.usage->usageName.ToCString(), textureInfo.sourcePath.ToCString());
			textureInfo.status = SKIPPED;
			return;
		}
		else
		{
			MsgInfo("Re-generating %s: %s...\n", textureInfo.usage->usageName.ToCString(), targetFilename.ToCString());
		}
	}
	else
		MsgInfo("Processing %s: %s...\n", textureInfo.usage->usageName.ToCString(), textureInfo.sourcePath.ToCString());

	textureInfo.status = CONVERTED;

	EqString cmdLine(EqString::Format("%s %s", g_fileSystem->GetAbsolutePath(SP_ROOT, m_batchConfig.applicationName), arguments));
	fnmPathFixSeparators(cmdLine);

	DevMsg(DEVMSG_CORE, "*RUN '%s'", cmdLine.ToCString());

	{
		FILE* outFile = popen(cmdLine, "r");
		if (outFile)
		{
#ifndef _WIN32
			char b [BUFSIZ];
			do {
				while (fgets(b, BUFSIZ, outFile) != NULL) ;
			} while (errno == EINTR);
#endif

			const int closeReturnVal = pclose(outFile);
			DevMsg(DEVMSG_CORE, ": %x\n", closeReturnVal);
		}
		else
		{
			MsgError("error running command %s\n", cmdLine.ToCString());
		}
	}
}

bool CTextureCooker::Init(const char* confFileName, const char* targetName)
{
	// load all properties
	KVSection kvs;
	if (!KV_LoadFromFile(confFileName, SP_ROOT, kvs))
	{
		MsgError("Failed to load '%s' file!\n", confFileName);
		return false;
	}

	// get the target properties
	{
		// load target info
		const KVSection* targets = kvs.FindSection("Targets");
		if (!targets)
		{
			MsgError("Missing 'Targets' section in '%s'\n", confFileName);
			return false;
		}

		const KVSection* currentTarget = targets->FindSection(targetName);
		if (!currentTarget)
		{
			MsgError("Cannot find target section '%s'\n", targetName);
			return false;
		}

		// source materials settings
		{
			const char* materialsSrc = KV_GetValueString(currentTarget->FindSection("SourcePath"), 0, nullptr);

			if (!materialsSrc)
			{
				MsgError("Target '%s' field 'SourcePath' folder is not specified!\n", targetName);
				return false;
			}

			const char* sourceImageExt = KV_GetValueString(currentTarget->FindSection("SourceExt"), 0, nullptr);

			if (!sourceImageExt)
			{
				MsgWarning("Target '%s' field 'SourceExt' is not specified, default to 'tga'\n", targetName);
				sourceImageExt = "tga";
			}

			m_targetProps.sourceMaterialPath = materialsSrc;
			m_targetProps.sourceImageExt = _Es(sourceImageExt).TrimChar('.');

			m_targetProps.sourceMaterialPath.ReplaceSubstr(s_engineDirTag, g_fileSystem->GetCurrentDataDirectory());
			m_targetProps.sourceMaterialPath.ReplaceSubstr(s_gameDirTag, g_fileSystem->GetCurrentGameDirectory());
		}

		// target settings
		{
			const char* targetCompression = KV_GetValueString(currentTarget->FindSection("compression"), 0, nullptr);
			const char* targetFolder = KV_GetValueString(currentTarget->FindSection("output"), 0, nullptr);

			if (!targetCompression)
			{
				MsgError("Target '%s' missing 'compression' value\n", targetName);
				return false;
			}

			if (!targetFolder)
			{
				MsgError("Target '%s' missing 'output' value\n", targetName);
				return false;
			}

			m_targetProps.targetCompression = targetCompression;
			m_targetProps.targetFolder = targetFolder;

			m_targetProps.targetFolder.ReplaceSubstr(s_engineDirTag, g_fileSystem->GetCurrentDataDirectory());
			m_targetProps.targetFolder.ReplaceSubstr(s_gameDirTag, g_fileSystem->GetCurrentGameDirectory());
		}
	}

	// load batch configuration
	{
		const KVSection* batchConfig = kvs.FindSection("BatchConfig");
		if (!batchConfig)
		{
			MsgError("Missing 'BatchConfig' section in '%s'\n", confFileName);
			return false;
		}

		LoadBatchConfig(batchConfig);

		if (!m_batchConfig.applicationName.Length())
		{
			MsgError("No application specified in either batch config or compression setting!\n");
			return false;
		}
	}
	return true;
}

void CTextureCooker::Execute(const CookOptions& options, CEqJobManager& jobMng)
{
	// perform batch conversion
	Msg("Material source path: '%s'\n", m_targetProps.sourceMaterialPath.ToCString());

	m_options = options;

	// source control asks the server per written file: the files are checked out with a few
	// commands, new ones are added and unchanged ones reverted when the scope ends
	SourceControlScope scScope("+auto $APP_NAME$");

	const EqString crcFileName(EqString::Format("%s/cook_%s_crc.txt", m_targetProps.sourceMaterialPath.ToCString(), m_targetProps.targetCompression.ToCString()));

	ArrayCRef<EqString> materials = options.materials;
	if (materials.numElem())
	{
		// only the given materials, atlases and fonts are not rebuilt
		Array<EqString> materialFileNames(PP_SL);
		Array<EqString> writtenFileNames(PP_SL);
		writtenFileNames.append(crcFileName);
		for (const EqString& materialName : materials)
		{
			EqString materialFileName = fnmPathCombine(m_targetProps.sourceMaterialPath, materialName);
			if (!fnmPathHasExt(materialFileName))
				materialFileName = fnmPathApplyExt(materialFileName, s_materialFileExt);
			fnmPathFixSeparators(materialFileName);

			if (!g_fileSystem->FileExist(materialFileName, SP_ROOT))
			{
				MsgError("Material '%s' does not exist\n", materialFileName.ToCString());
				continue;
			}

			// target material written by ProcessMaterial
			EqString localMaterialFileName = materialFileName + m_targetProps.sourceMaterialPath.Length();
			localMaterialFileName = localMaterialFileName.TrimChar(CORRECT_PATH_SEPARATOR).TrimChar(INCORRECT_PATH_SEPARATOR);
			writtenFileNames.append(fnmPathCombine(m_targetProps.targetFolder, localMaterialFileName));

			materialFileNames.append(materialFileName);
		}

		g_fileSystem->PrepareSourceControlFiles(writtenFileNames, SP_ROOT);

		for (const EqString& materialFileName : materialFileNames)
			ProcessMaterial(materialFileName);
	}
	else
	{
		// all materials are written again, the output directory is checked out with one listing
		g_fileSystem->CheckoutSourceControlFiles(m_targetProps.targetFolder, SP_ROOT);
		g_fileSystem->CheckoutSourceControlFiles(crcFileName, SP_ROOT);

		const EqString searchTemplate = fnmPathCombine(m_targetProps.sourceMaterialPath, "*");

		// convert atlas and font sources first
		if (options.atlases || options.fonts)
			SearchFolderForAtlasesAndConvert(searchTemplate);

		// font atlas textures are converted through the fonts material
		if (m_fontTextureList.numElem())
			UpdateFontsMaterial(m_targetProps.sourceMaterialPath, m_fontTextureList);

		// walk up material files
		SearchFolderForMaterialsAndGetTextures(searchTemplate);
	}

	Msg("Got %d textures\n", m_textureList.numElem());

	// load CRC list, check for existing DDS files, and skip if necessary
	KV_LoadFromFile(crcFileName, SP_ROOT, m_batchConfig.crcSec);

	// textures of other materials keep their CRCs
	m_keepOtherCRCs = materials.numElem() > 0;
	if (m_keepOtherCRCs)
		m_batchConfig.crcSec.CopyTo(m_batchConfig.newCRCSec);

	SyncJob syncJob("WaitForTextures");
	syncJob.InitSignal();
	syncJob.InitJob();

	// do conversion
	//int idx = 0;
	for (TexInfo& tex : m_textureList)
	{
		FunctionJob* texConvJob = PPNew FunctionJob("TexConvJob", [&](void*, int) {
			ProcessTexture(tex);
		});
		texConvJob->DeleteOnFinish();

		syncJob.AddWait(texConvJob);
		jobMng.InitStartJob(texConvJob);

		//Msg("[%d / %d] ", idx, m_textureList.numElem());
		//ProcessTexture(tex);
		//++idx;
	}

	jobMng.StartJob(&syncJob);
	syncJob.GetSignal()->Wait();

	// save CRC list file
	IFileStreamPtr pStream = g_fileSystem->Open(crcFileName, FS_OPEN_WRITE, SP_ROOT);
	if (pStream)
		KeyValues::WriteText(pStream, m_batchConfig.newCRCSec);
}

void CookTarget(const char* pszTargetName, const CookOptions& options, CEqJobManager& jobMng)
{
	CTextureCooker cooker;
	if (!cooker.Init("TextureCooker.CONFIG", pszTargetName))
		return;
	cooker.Execute(options, jobMng);
}