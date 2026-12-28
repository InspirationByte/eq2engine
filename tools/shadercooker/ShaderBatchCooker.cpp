//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2023
//////////////////////////////////////////////////////////////////////////////////
// Description: Shader module compiler
//////////////////////////////////////////////////////////////////////////////////

#include <slang.h>
#include <slang-com-ptr.h>
#include <slang-com-helper.h>

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "core/platform/eqjobmanager.h"
#include "ds/MemoryStream.h"
#include "utils/KeyValues.h"
#include "utils/CRC32.h"
#include "utils/Tokenizer.h"
#include "dpk/DPKFileWriter.h"

#include "ShaderInfo.h"
#include "ShaderIncluder.h"

static Threading::CEqMutex s_slangMutex;

struct ShaderPackageCompileData;

/*

Targets
{
	"<TargetName>"
	{
		sourcepath 		"EqBase/shadersSRC/";
		output			"EqBase/shaders";
		sourceext		".def";
	}
}
*/

static KVSection s_variables;

static void ProcessVariableString(EqString& string)
{
	for (const KVSection& key : s_variables.Keys())
	{
		int found = 0;
		do {
			found = string.ReplaceSubstr(EqString::Format("%%%s%%", key.GetName()), KV_GetValueString(&key), true, found);
		} while (found != -1);
	}
}

void SetVariable(const char* key, const char* value)
{
	s_variables.SetKey(key, value);
}

//-----------------------------------------------------------------------

class CShaderCooker
{
public:
	CShaderCooker(CEqJobManager& jobMng)
		: m_jobMng(jobMng)
	{
	}

	bool				Init(const char* confFileName, const char* targetName);
	void				Execute();

	void				SetFilter(const char* filter) { m_filter = filter; }

private:
	struct CompileTargetData
	{
		EShaderModuleType	type;
		BitArray			usedBindings{ PP_SL };
		CMemoryStream		resultData{ PP_SL };
		int					targetIdx{ -1 };
	};

	void				SearchFolderForShaders(const char* wildcard);
	bool				HasMatchingCRC(uint32 crc);
	void				AddNewCRC(const ShaderInfo& shaderInfo);

	bool				ParseShaderInfo(const char* shaderDefFileName, const KVSection& shaderSection, bool isExt = false);
	bool				ParseShaderExtensionInfo(const char* shaderDefFileName, const KVSection& shaderSection);
	bool				ParsePackage(const char* shaderDefFileName, const KVSection& shaderSection);

	void				ParseFileList(ShaderInfo& shaderInfo, const KVSection* fileListSec);

	void				InitShaderVariants(ShaderInfo& shaderInfo, int baseVariant, const KVSection& section);
	void				ProcessShader(ShaderInfo& shaderInfo, SyncJob& syncJob);

	Slang::ComPtr<SlangCompileRequest>	CreateCompileRequestSlang(ShaderPackageCompileData& compileData,
											int entryPointIdx, int vertLayoutIdx, EqStringRef queryStr,
											ArrayRef<CompileTargetData> targetData, SlangFileSystemIncluder& includer);

	uint64				GetPreprocessedHashSlang(ShaderPackageCompileData& compileData,
											int entryPointIdx, int vertLayoutIdx, EqStringRef queryStr);

	bool				CompileShaderSlang(ShaderPackageCompileData& compileData, 
											int entryPointIdx, int vertLayoutIdx, EqStringRef queryStr, 
											ArrayRef<CompileTargetData> targetData, 
											Array<ShaderInfo::Binding>& bindings, Array<ShaderInfo::VertexAttrib>& vertexAttribs);

	void				AddOrReferenceCompilationResult(ShaderInfo& shaderInfo, ShaderInfo::Result& outResult, ArrayRef<CompileTargetData> targetData);

	struct BatchConfig
	{
		KVSection	crcSec;			// crc list loaded from disk
		KVSection	newCRCSec;		// crc list that will be saved
	};

	struct TargetProperties
	{
		Array<EqString>	includePaths{ PP_SL };
		Array<EShaderModuleType> blobTypes{ PP_SL };
		EqString		sourceShaderPath;
		EqString		sourceShaderDescExt;
		EqString		targetFolder;
	};

	CEqJobManager&		m_jobMng;
	BatchConfig			m_batchConfig;
	TargetProperties	m_targetProps;
	Threading::CEqMutex	m_newCRCMutex;		// shaders are completed in parallel

	EqString			m_filter;

	Array<ShaderInfo>	m_shaderList{ PP_SL };
};

//-----------------------------------------------------------------------

struct ShaderPackageCompileData
	: public RefCountedObject<ShaderPackageCompileData>
{
	ShaderPackageCompileData(ShaderInfo& shaderInfo, const char* targetFileName, const char* shaderSourceName, CMemoryStream&& shaderSourceString)
		: shaderInfo(shaderInfo)
		, targetFileName(targetFileName)
		, shaderSourceFullName(shaderSourceName)
		, shaderSourceString(std::move(shaderSourceString))
	{
	}

	ShaderInfo&			shaderInfo;
	EqString			targetFileName;
	EqString			shaderSourceFullName;
	CMemoryStream		shaderSourceString;
	Array<EqString>		switchDefines{ PP_SL };
	Map<uint64, int>	preprocessedResults{ PP_SL };	// preprocessed source hash to index in shaderInfo.results
	SlangFileCache		fileCache;
	int					numCompiled{ 0 };
	volatile uint		compileErrors{ false };
};

//-----------------------------------------------------------------------

template<typename Processor>
static void ProcessIncludesRecursively(const char* fileName, const char* source, int length, ShaderIncluderImpl& includer, Processor& processor, int depth = 0);

struct IncludeCRCProcessor
{
	ShaderInfo& shaderInfo;
	Set<uint>	crcProcessed{ PP_SL };

	void Process(const char* currentSource, ShaderIncluderImpl& includer, const EqString& name, bool relative, int depth)
	{
		if (name == "VertexLayout")
		{
			// add all possible vertex layouts defined by the shader
			for (ShaderInfo::VertLayout vertLayout : shaderInfo.vertexLayouts)
			{
				if (vertLayout.aliasOf != -1)
					continue;

				includer.SetVertexLayout(vertLayout.name);
				ShaderIncluderImpl::IncludeResult* includeResult = includer.GetInclude(name, relative, fnmPathStripName(currentSource));
				if (!includeResult->isError)
				{
					uint checkCrc;
					CRC32_InitChecksum(checkCrc);
					CRC32_UpdateChecksum(checkCrc, includeResult->includeName, includeResult->includeName.Length());
					CRC32_FinishChecksum(checkCrc);

					if (crcProcessed.find(checkCrc).atEnd())
					{
						const char* incText = (const char*)includeResult->includeContent.GetBasePointer();
						const int incLength = includeResult->includeContent.Tell();

						crcProcessed.insert(checkCrc);
						CRC32_UpdateChecksum(shaderInfo.crc32, incText, incLength);

						ProcessIncludesRecursively(includeResult->includeName, incText, incLength, includer, *this, depth + 1);
					}
					//else
					//{
					//	MsgWarning("Skip Include: %.*s\n", (uint)includeResult->source_name_length, includeResult->source_name);
					//}
				}
				else
				{
					MsgWarning("%s: dependent file '%s' not found, skipping checksum\n", currentSource, name.ToCString());
				}

				includer.ReleaseInclude(includeResult);
			}
			return;
		}

		ShaderIncluderImpl::IncludeResult* includeResult = includer.GetInclude(name, relative, fnmPathStripName(currentSource));
		if (includeResult && !includeResult->isError)
		{
			uint checkCrc;
			CRC32_InitChecksum(checkCrc);
			CRC32_UpdateChecksum(checkCrc, includeResult->includeName, includeResult->includeName.Length());
			CRC32_FinishChecksum(checkCrc);

			if (crcProcessed.find(checkCrc).atEnd())
			{
				const char* incText = (const char*)includeResult->includeContent.GetBasePointer();
				const int incLength = includeResult->includeContent.Tell();

				crcProcessed.insert(checkCrc);
				CRC32_UpdateChecksum(shaderInfo.crc32, incText, incLength);
				ProcessIncludesRecursively(includeResult->includeName, incText, incLength, includer, *this, depth + 1);
			}
			//else
			//{
			//	MsgWarning("Skip Include: %.*s\n", (uint)includeResult->source_name_length, includeResult->source_name);
			//}
		}
		else
		{
			MsgWarning("%s: dependent file '%s' not found, skipping checksum\n", currentSource, name.ToCString());
		}

		includer.ReleaseInclude(includeResult);
	}
};

static EqStringRef GetRWFlagsString(int rwFlags)
{
	if (rwFlags == 0)
		return "";
	if (rwFlags == RWFLAG_UNIFORM)
		return "uniform";
	if (rwFlags == (RWFLAG_READ | RWFLAG_WRITE))
		return "readwrite";
	return rwFlags == RWFLAG_READ ? "readonly" : "writeonly";
}

//-----------------------------------------------------------------------

void CShaderCooker::ParseFileList(ShaderInfo& shaderInfo, const KVSection* fileListSec)
{
	if (!fileListSec)
		return;

	EqString pathToFile;
	for (const KVSection& itemSec : fileListSec->Keys())
	{
		const EqStringRef fileName = itemSec.GetName();

		pathToFile = fnmPathCombine(m_targetProps.sourceShaderPath, fileName);
		if (!g_fileSystem->FileExist(pathToFile))
		{
			MsgWarning("Can't find file %s\n", pathToFile.ToCString());
			continue;
		}

		ShaderInfo::AddFile& addFile = shaderInfo.addedFiles.append();
		addFile.fileName = pathToFile;

		for (auto valueIt : itemSec.Values<EqStringRef>())
			addFile.values.append(valueIt);
	}
}

static void ParseVertexLayouts(ShaderInfo& shaderInfo, const KVSection* vertLayoutsSec)
{
	if (!vertLayoutsSec)
		return;

	// add vertex layouts
	for (const KVSection& layoutKey : vertLayoutsSec->Keys())
	{
		ShaderInfo::VertLayout& vertLayout = shaderInfo.vertexLayouts.append();
		vertLayout.name = layoutKey.GetName();

		EqStringRef attrib;
		EqStringRef aliasOfStr;
		if (!layoutKey.GetValues(attrib, aliasOfStr))
			continue;

		if (!attrib.CompareCaseIns("aliasOf"))
		{
			const int aliasLayoutIdx = arrayFindIndexF(shaderInfo.vertexLayouts, [aliasOfStr](const ShaderInfo::VertLayout& layout) {
				return layout.name == aliasOfStr;
			});
			if (aliasLayoutIdx == -1)
				MsgError("%s - vertex layout %s for 'aliasOf' not found\n", shaderInfo.name.ToCString(), aliasOfStr.ToCString());

			vertLayout.aliasOf = aliasLayoutIdx;
		}
		else if (!attrib.CompareCaseIns("excludeDefines"))
		{
			for (EqStringRef def : layoutKey.Values<EqStringRef>(1))
				vertLayout.excludeDefines.append(def);
		}
	}
}

bool CShaderCooker::ParsePackage(const char* shaderDefFileName, const KVSection& shaderSection)
{
	const KVSection* fileListSec = shaderSection.FindSection("FileList");
	if (!fileListSec)
	{
		MsgWarning("%s missing 'FileList' section\n", shaderDefFileName);
		return false;
	}

	ShaderInfo& shaderInfo = m_shaderList.append();
	shaderInfo.crc32 = g_fileSystem->GetFileCRC32(shaderDefFileName, SP_ROOT);
	shaderSection.GetValues(shaderInfo.name);
	shaderInfo.type = ShaderInfo::SHADER_PACKAGE;

	// process file list
	ParseFileList(shaderInfo, fileListSec);

	ParseVertexLayouts(shaderInfo, shaderSection.FindSection("VertexLayouts"));

	return true;
}

bool CShaderCooker::ParseShaderInfo(const char* shaderDefFileName, const KVSection& shaderSection, bool isExt)
{
	EqStringRef sourceText;
	shaderSection.Get("SourceText").GetValues(sourceText);

	EqStringRef sourceFileName;
	shaderSection.Get("SourceFile").GetValues(sourceFileName);

	if (!sourceFileName.Length() && !sourceText.Length())
	{
		MsgWarning("%s missing 'SourceFile' or 'SourceText'\n", shaderDefFileName);
		return false;
	}

	if (sourceFileName.Length() && sourceText.Length())
	{
		MsgWarning("%s containts both 'SourceFile' and 'SourceText', please use one\n", shaderDefFileName);
		return false;
	}

	const KVSection* kinds = shaderSection.FindSection("SourceKind");
	if (!kinds)
	{
		MsgWarning("%s missing 'SourceKind' section\n", shaderDefFileName);
		return false;
	}

	{
		int shaderKindsFound = 0;
		for (const KVSection& key : kinds->Keys())
		{
			EqStringRef kindStr(key.GetName());

			if (!kindStr.CompareCaseIns("Vertex"))
				shaderKindsFound |= SHADERKIND_VERTEX;
			else if (!kindStr.CompareCaseIns("Fragment"))
				shaderKindsFound |= SHADERKIND_FRAGMENT;
			else if (!kindStr.CompareCaseIns("Compute"))
				shaderKindsFound |= SHADERKIND_COMPUTE;
		}

		if ((shaderKindsFound & SHADERKIND_COMPUTE) == 0 && (shaderKindsFound & SHADERKIND_VERTEX) == 0)
		{
			MsgWarning("%s must have Vertex kind section if it doesn't serve Compute\n", shaderDefFileName);
			return false;
		}
	}

	ShaderInfo& shaderInfo = m_shaderList.append();
	shaderInfo.crc32 = g_fileSystem->GetFileCRC32(shaderDefFileName, SP_ROOT);
	shaderSection.GetValues(shaderInfo.name);
	shaderInfo.sourceFilename = sourceText ? shaderDefFileName : sourceFileName.ToCString();
	shaderInfo.sourceText = sourceText;
	shaderInfo.type = isExt ? ShaderInfo::SHADER_EXT : ShaderInfo::SHADER_BASE;
	shaderSection.Get("DebugInfo").GetValues(shaderInfo.debugInfo);
	shaderSection.Get("SkipOptimize").GetValues(shaderInfo.skipOptimize);

	for (const KVSection& kindSec : kinds->Keys())
	{
		EqStringRef kindName(kindSec.GetName());
		EShaderKind kind = {};
		EqStringRef entryPointNamePrefix;
		if (!kindName.CompareCaseIns("Vertex"))
		{
			kind = SHADERKIND_VERTEX;
			//entryPointNamePrefix = "vs_";
		}
		else if (!kindName.CompareCaseIns("Fragment"))
		{
			kind = SHADERKIND_FRAGMENT;
			//entryPointNamePrefix = "ps_";
		}
		else if (!kindName.CompareCaseIns("Compute"))
		{
			kind = SHADERKIND_COMPUTE;
			//entryPointNamePrefix = "cs_";
		}

		// add main entry point as default
		if (!kindSec.KeyCount())
		{
			ShaderInfo::EntryPoint& entryPoint = shaderInfo.entryPoints.append();
			entryPoint.name = entryPointNamePrefix + "main";
			entryPoint.kind = kind;
			continue;
		}

		for (const KVSection& entryPointSec : kindSec.Keys("EntryPoint"))
		{
			ShaderInfo::EntryPoint& entryPoint = shaderInfo.entryPoints.append();
			entryPointSec.GetValues(entryPoint.name);
			entryPoint.kind = kind;
		}
	}

	EqStringRef shaderType;
	shaderSection.Get("SourceType").GetValues(shaderType);
	if (!shaderType.CompareCaseIns("hlsl"))
		shaderInfo.sourceType = SHADERSOURCE_HLSL;
	else if (!shaderType.CompareCaseIns("glsl"))
		shaderInfo.sourceType = SHADERSOURCE_GLSL;

	InitShaderVariants(shaderInfo, -1, shaderSection);

	// Add default vertex layout (For compute of VBOless)
	if (shaderInfo.vertexLayouts.isEmpty())
	{
		ShaderInfo::VertLayout& defaultVertexLayout = shaderInfo.vertexLayouts.append();
		defaultVertexLayout.name = "Default";
	}

	// count all shader variations
	int numSwitchableDefines = 0;
	for (int i = 0; i < shaderInfo.variants.numElem(); ++i)
	{
		const ShaderInfo::Variant* variant = &shaderInfo.variants[i];
		do
		{
			if (variant->baseVariant != -1)
			{
				numSwitchableDefines += variant->defines.numElem();
				variant = &shaderInfo.variants[variant->baseVariant];
			}
			else
				break;
		} while (variant);
	}
	int nonAliasVertLayouts = 0;
	for (const ShaderInfo::VertLayout& vertexLayout : shaderInfo.vertexLayouts)
	{
		if (vertexLayout.aliasOf == -1)
			++nonAliasVertLayouts;
	}

	shaderInfo.totalVariationCount = nonAliasVertLayouts * (1 << numSwitchableDefines);

	// process file list if exists
	ParseFileList(shaderInfo, shaderSection.FindSection("FileList"));

	return true;
}

bool CShaderCooker::ParseShaderExtensionInfo(const char* shaderDefFileName, const KVSection& shaderSection)
{
	EqStringRef sourceFileName;
	EqStringRef sourceShaderName;
	EqStringRef newShaderName;
	if (shaderSection.GetValues(sourceFileName, sourceShaderName, newShaderName) < 2)
	{
		MsgError("shaderExt params are sourceFilename, sourceShaderName, newShaderName (optional)");
		return false;
	}

	EqString extShaderDefFileName;
	for (const EqString& path : m_targetProps.includePaths)
	{
		extShaderDefFileName = fnmPathCombine(path, sourceFileName);
		if (g_fileSystem->FileExist(extShaderDefFileName, SP_ROOT))
			break;
	}

	KVSection baseShaderRoot;
	if (!KV_LoadFromFile(extShaderDefFileName, SP_ROOT, baseShaderRoot))
	{
		MsgWarning("%s: unknown shader file '%s', check include paths\n", shaderDefFileName, sourceFileName.ToCString());
		return false;
	}

	KVSection* shaderRoot = nullptr;
	for (KVSection& shdKey : baseShaderRoot.Keys("shader"))
	{
		EqStringRef baseShaderName;
		if (!shdKey.GetValues(baseShaderName))
			continue;
		
		if (baseShaderName == sourceShaderName)
		{
			shaderRoot = &shdKey;
			break;
		}
	}

	if (!shaderRoot)
	{
		MsgWarning("%s: can't find shader '%s' in %s\n", shaderDefFileName, KV_GetValueString(&shaderSection, 1), extShaderDefFileName.ToCString());
		return false;
	}

	if(newShaderName)
		shaderRoot->SetValue(newShaderName.ToCString(), 0);

	// merge sections softly
	for (const KVSection& section : shaderSection.Keys())
	{
		KVSection* baseSec = shaderRoot->FindSection(section.GetName());
		if (baseSec)
		{
			baseSec->Clear();
			section.CopyTo(*baseSec);
		}
	}

	return ParseShaderInfo(extShaderDefFileName, *shaderRoot, true);
}

void CShaderCooker::SearchFolderForShaders(const char* wildcard)
{
	EqString searchFolder(wildcard);
	searchFolder.ReplaceSubstr("*", "");

	CFileSystemFind fsFind(wildcard, SP_ROOT);
	EqString fullShaderPath;
	EqString searchTemplate;
	while (fsFind.Next())
	{
		const EqStringRef fileName = fsFind.GetPath();

		if (m_filter.Length() && fileName.Find(m_filter) == -1)
			continue;

		if (fsFind.IsDirectory() && fileName != EqStringRef(".") && fileName != EqStringRef(".."))
		{
			searchTemplate = fnmPathCombine(searchFolder, fileName, "*");
			SearchFolderForShaders(searchTemplate);
		}
		else if (fnmPathExtractExt(fileName) == m_targetProps.sourceShaderDescExt.LowerCase())
		{
			fullShaderPath = fnmPathCombine(searchFolder, fileName);

			KVSection rootSec;
			if (!KV_LoadFromFile(fullShaderPath, SP_ROOT, rootSec))
				continue;

			int shadersFound = 0;
			for (const KVSection& shdKey : rootSec.Keys("shader"))
			{
				if(ParseShaderInfo(fullShaderPath, shdKey))
					++shadersFound;
			}

			for (const KVSection& shdExtKey : rootSec.Keys("shaderExt"))
			{
				if(ParseShaderExtensionInfo(fullShaderPath, shdExtKey))
					++shadersFound;
			}

			for (const KVSection& packageKey : rootSec.Keys("package"))
			{
				if (ParsePackage(fullShaderPath, packageKey))
					++shadersFound;
			}

			if (!shadersFound)
			{
				MsgWarning("%s does not have 'shader', 'shaderExt' or 'package' section.\n", fullShaderPath.ToCString());
				continue;
			}
		}
	}
}

bool CShaderCooker::HasMatchingCRC(uint32 crc)
{
	for (KVSection& crcEntry : m_batchConfig.crcSec.Keys())
	{
		uint32 checkCRC = strtoul(crcEntry.GetName(), nullptr, 10);
		if (checkCRC == crc)
			return true;
	}

	return false;
}

void CShaderCooker::AddNewCRC(const ShaderInfo& shaderInfo)
{
	Threading::CScopedMutex m(m_newCRCMutex);
	m_batchConfig.newCRCSec.SetKey(EqString::Format("%u", shaderInfo.crc32), shaderInfo.name);
}

void CShaderCooker::InitShaderVariants(ShaderInfo& shaderInfo, int baseVariantIdx, const KVSection& section)
{
	bool hasVariantsThisLevel = false;
	for (const KVSection& nestedSec : section.Keys())
	{
		if (!CString::CompareCaseIns(nestedSec.GetName(), "define")
		 || !CString::CompareCaseIns(nestedSec.GetName(), "VertexLayouts"))
		{
			hasVariantsThisLevel = true;
			break;
		}
	}

	auto getVariant = [&](int& thisVariantIndex) -> ShaderInfo::Variant& {
		if (hasVariantsThisLevel || baseVariantIdx == -1)
		{
			thisVariantIndex = shaderInfo.variants.numElem();
			ShaderInfo::Variant& variant = shaderInfo.variants.append();
			variant.baseVariant = baseVariantIdx;

			EqStringRef secValue;
			section.GetValues(secValue);
			variant.name = EqString::Format("%s%s%s", section.GetName(), secValue ? "_" : "", secValue.ToCString());

			return variant;
		}
		return shaderInfo.variants[baseVariantIdx];
	};

	int thisVariantIndex = baseVariantIdx;
	ShaderInfo::Variant& variant = getVariant(thisVariantIndex);

	// collect all defines and vertex layouts
	for (const KVSection& nestedSec : section.Keys())
	{
		if (!CString::CompareCaseIns(nestedSec.GetName(), "define"))
		{
			// TODO: define types
			variant.defines.append(KV_GetValueString(&nestedSec));
		}
		else if (!CString::CompareCaseIns(nestedSec.GetName(), "VertexLayouts"))
		{
			ParseVertexLayouts(shaderInfo, &nestedSec);
		}
		else if(!CString::CompareCaseIns(nestedSec.GetName(), "SkipCombo"))
		{
			// TODO: expression parser?
			ShaderInfo::SkipCombo& skipCombo = shaderInfo.skipCombos.append();
			for (const EqStringRef& def : nestedSec.Values<EqStringRef>())
				skipCombo.defines.append(def);
		}
		else if (!CString::CompareCaseIns(nestedSec.GetName(), "UniformLayout"))
		{
			// atm skip
		}
		else
			InitShaderVariants(shaderInfo, thisVariantIndex, nestedSec);
	}
}

template<typename Processor>
static void ProcessIncludesRecursively(const char* fileName, const char* source, int length, ShaderIncluderImpl& includer, Processor& processor, int depth)
{
	const char* srcBegin = source;
	const char* srcEnd = source + length;

	const char* nameStart = nullptr;
	for (const char* sp = srcBegin; sp < srcEnd;)
	{
		if (!nameStart)
		{
			if (*sp != '#')
			{
				++sp;
				continue;
			}

			const char* prefix = sp;

			if (strncmp(prefix + 1, "include", 7))
			{
				sp = prefix + 1;
				continue;
			}

			for (const char* ns = prefix + 8; ns < srcEnd; ++ns)
			{
				if (*ns == '"' || *ns == '<')
				{
					nameStart = ns + 1;
					break;
				}
			}
		}
		else
		{
			const char* nameEnd = nullptr;
			for (const char* ns = nameStart; ns < srcEnd; ++ns)
			{
				if (*ns == '"' || *ns == '>')
				{
					nameEnd = ns;
					break;
				}
			}
			if (!nameEnd)
			{
				MsgError("%s error: #include directive is not closed", fileName);
				return;
			}

			const EqString name(nameStart, nameEnd - nameStart);
			const bool relativePath = *nameEnd == '"';

			processor.Process(fileName, includer, name, relativePath, depth);
			nameStart = nullptr;
			sp = nameEnd;
		}
	}
}

// computes FNV-1a hash of everything that is written to it
class SlangHashWriter : public ISlangWriter
{
public:
	SLANG_NO_THROW char* SLANG_MCALL beginAppendBuffer(size_t maxNumChars) override
	{
		m_buffer.setNum(static_cast<int>(maxNumChars));
		return m_buffer.ptr();
	}

	SLANG_NO_THROW SlangResult SLANG_MCALL endAppendBuffer(char* buffer, size_t numChars) override
	{
		return write(buffer, numChars);
	}

	SLANG_NO_THROW SlangResult SLANG_MCALL write(const char* chars, size_t numChars) override
	{
		for (size_t i = 0; i < numChars; ++i)
			m_hash = (m_hash ^ static_cast<uint8>(chars[i])) * 0x100000001b3ull;
		m_numChars += numChars;
		return SLANG_OK;
	}

	SLANG_NO_THROW void SLANG_MCALL flush() override {}
	SLANG_NO_THROW SlangBool SLANG_MCALL isConsole() override { return false; }
	SLANG_NO_THROW SlangResult SLANG_MCALL setMode(SlangWriterMode mode) override { return SLANG_OK; }

	ISlangUnknown* getInterface(const Slang::Guid& guid)
	{
		if (guid == ISlangUnknown::getTypeGuid() || guid == ISlangWriter::getTypeGuid())
			return static_cast<ISlangWriter*>(this);
		return nullptr;
	}

	SLANG_IUNKNOWN_ALL

	Array<char>	m_buffer{ PP_SL };
	uint64		m_hash{ 0xcbf29ce484222325ull };
	size_t		m_numChars{ 0 };
	int			m_refCount{ 0 };
};

// Creates the request with all options and sources of the shader permutation.
// Without targets it only preprocesses the sources and writes them to the standard output writer
Slang::ComPtr<SlangCompileRequest> CShaderCooker::CreateCompileRequestSlang(
	ShaderPackageCompileData& compileData,
	int entryPointIdx, int vertLayoutIdx, EqStringRef queryStr,
	ArrayRef<CompileTargetData> targetData, SlangFileSystemIncluder& includer)
{
	using namespace Slang;

	ShaderInfo& shaderInfo = compileData.shaderInfo;
	const ShaderInfo::EntryPoint& entryPoint = shaderInfo.entryPoints[entryPointIdx];
	const ShaderInfo::VertLayout& vertexLayout = shaderInfo.vertexLayouts[vertLayoutIdx];

	thread_local ComPtr<slang::IGlobalSession> slangGlobalSes;
	if(!slangGlobalSes)
	{
		SlangGlobalSessionDesc slangGlobalSessionDesc;
		slangGlobalSessionDesc.enableGLSL = (shaderInfo.sourceType == SHADERSOURCE_GLSL);

		slang::createGlobalSession(&slangGlobalSessionDesc, slangGlobalSes.writeRef());
	}

	ComPtr<SlangCompileRequest> slangCompileRequest;
	slangGlobalSes->createCompileRequest(slangCompileRequest.writeRef());

	if (!targetData.numElem())
	{
		const char* preprocessOnlyArg = "-E";
		slangCompileRequest->processCommandLineArguments(&preprocessOnlyArg, 1);
	}

	includer.SetVertexLayout(vertexLayout.name);
	slangCompileRequest->setFileSystem(&includer);
	slangCompileRequest->setAllowGLSLInput(shaderInfo.sourceType == SHADERSOURCE_GLSL);

	// NOTE: WGSL doesn't work
	slangCompileRequest->setMatrixLayoutMode(SLANG_MATRIX_LAYOUT_ROW_MAJOR);

	if (shaderInfo.debugInfo)
		slangCompileRequest->setDebugInfoLevel(SLANG_DEBUG_INFO_LEVEL_MAXIMAL);
	else
		slangCompileRequest->setDebugInfoLevel(SLANG_DEBUG_INFO_LEVEL_NONE);

	if (shaderInfo.skipOptimize)
		slangCompileRequest->setOptimizationLevel(SLANG_OPTIMIZATION_LEVEL_NONE);
	else
		slangCompileRequest->setOptimizationLevel(SLANG_OPTIMIZATION_LEVEL_MAXIMAL);

	for(auto& path : m_targetProps.includePaths)
		slangCompileRequest->addSearchPath(path);

	// add vertex layout defines
	for (int i = 0; i < shaderInfo.vertexLayouts.numElem(); ++i)
	{
		const ShaderInfo::VertLayout& layout = shaderInfo.vertexLayouts[i];
		const int vertexId = layout.aliasOf != -1 ? layout.aliasOf : i;

		slangCompileRequest->addPreprocessorDefine(EqString::Format("VID_%s", layout.name), EqString::Format("%u", StringId24(shaderInfo.vertexLayouts[vertexId].name)));
	}

	slangCompileRequest->addPreprocessorDefine("CURRENT_VERTEX_ID", EqString::Format("%u", StringId24(vertexLayout.name)));

	// currently using as hack for crashing extern struct
	slangCompileRequest->addPreprocessorDefine("VERTEX_LAYOUT", vertexLayout.name);

	// define bind group ids
	slangCompileRequest->addPreprocessorDefine("BINDGROUP_CONSTANT", "0");
	slangCompileRequest->addPreprocessorDefine("BINDGROUP_RENDERPASS", "1");
	slangCompileRequest->addPreprocessorDefine("BINDGROUP_TRANSIENT", "2");
	slangCompileRequest->addPreprocessorDefine("BINDGROUP_INSTANCES", "3");
	
	for(CompileTargetData& tgtData : targetData)
	{
		SlangCompileTarget slangCompileTarget;
		EqStringRef profileName;
		switch (tgtData.type)
		{
		case SHADERMODULE_SPIRV:
			// TODO: configuration
			profileName = "spirv_1_3";
			slangCompileTarget = SLANG_SPIRV;
			break;
		case SHADERMODULE_DXBC:
			slangCompileTarget = SLANG_DXBC;
			break;
		case SHADERMODULE_DXIL:
			profileName = "sm_6_0";
			slangCompileTarget = SLANG_DXIL;
			break;
		case SHADERMODULE_WGSL:
			slangCompileTarget = SLANG_WGSL;
			break;
		default:
			ASSERT_FAIL("Unknown shader module type");
		}
		tgtData.targetIdx = slangCompileRequest->addCodeGenTarget(slangCompileTarget);
		if(profileName)
			slangCompileRequest->setTargetProfile(tgtData.targetIdx, slangGlobalSes->findProfile(profileName));
	}

	SlangSourceLanguage srcLang = SLANG_SOURCE_LANGUAGE_SLANG;
	if (shaderInfo.sourceType == SHADERSOURCE_GLSL)
		srcLang = SLANG_SOURCE_LANGUAGE_GLSL;
	else if (shaderInfo.sourceType == SHADERSOURCE_HLSL)
		srcLang = SLANG_SOURCE_LANGUAGE_HLSL;

	SlangStage entryPointStage;
	EqStringRef entryPointPrefix;
	if (entryPoint.kind == SHADERKIND_VERTEX)
	{
		slangCompileRequest->addPreprocessorDefine("VERTEX", nullptr);
		entryPointStage = SLANG_STAGE_VERTEX;
		//entryPointPrefix = "vs_";
	}
	else if (entryPoint.kind == SHADERKIND_FRAGMENT)
	{
		slangCompileRequest->addPreprocessorDefine("FRAGMENT", nullptr);
		entryPointStage = SLANG_STAGE_FRAGMENT;
		//entryPointPrefix = "ps_";
	}
	else if (entryPoint.kind == SHADERKIND_COMPUTE)
	{
		slangCompileRequest->addPreprocessorDefine("COMPUTE", nullptr);
		entryPointStage = SLANG_STAGE_COMPUTE;
		//entryPointPrefix = "cs_";
	}

	// add macros from query string
	if (queryStr)
	{
		BitArray enabledSwitches(PP_SL, compileData.switchDefines.numElem());

		char* macros = const_cast<char*>(queryStr.GetData());
		char* macrosEnd = macros + queryStr.Length();
		while (macros < macrosEnd)
		{
			char* next = strchr(macros, '|');
			if (!next)
				next = macrosEnd;

			const EqString str(macros, next - macros);
			const int foundSwitchIdx = arrayFindIndex(compileData.switchDefines, str);
			if (foundSwitchIdx != -1)
				enabledSwitches.setTrue(foundSwitchIdx);

			macros = next + 1;
		}

		for(int i = 0; i < compileData.switchDefines.numElem(); ++i)
			slangCompileRequest->addPreprocessorDefine(compileData.switchDefines[i], enabledSwitches[i] ? "1" : "0");
	}

	auto slangAddSourceFile = [&](const char* name, const char* path) {
		const int idx = slangCompileRequest->addTranslationUnit(srcLang, name);
		slangCompileRequest->addTranslationUnitSourceFile(idx, path);
	};

	slangAddSourceFile("ShaderCooker", "ShaderCooker");
	if (vertexLayout.name != "Default" && entryPoint.kind != SHADERKIND_COMPUTE)
	{
		// vertex layouts without a header only select a shader variant (e.g. SMAA passes),
		// such shaders must not import VertexLayout
		const EqString vertexLayoutFileName = fnmPathCombine("VertexLayouts", vertexLayout.name + ".h");
		ComPtr<ISlangBlob> vertexLayoutFile;
		if (SLANG_SUCCEEDED(includer.loadFile(vertexLayoutFileName, vertexLayoutFile.writeRef())))
		{
			slangAddSourceFile("IVertex", fnmPathCombine("VertexLayouts", "IVertex.h"));
			slangAddSourceFile("VertexLayout", vertexLayoutFileName);
		}
	}

	{
		const char* srcStart = (const char*)compileData.shaderSourceString.GetBasePointer();
		const char* srcEnd = srcStart + compileData.shaderSourceString.Tell();
		const int idx = slangCompileRequest->addTranslationUnit(srcLang, "Main");
		slangCompileRequest->addTranslationUnitSourceStringSpan(idx, compileData.shaderSourceFullName, srcStart, srcEnd);
		slangCompileRequest->addEntryPoint(idx, entryPointPrefix + entryPoint.name, entryPointStage);
	}

	return slangCompileRequest;
}

// Permutations with equal hash have equal code. Returns 0 if the sources can't be preprocessed
uint64 CShaderCooker::GetPreprocessedHashSlang(
	ShaderPackageCompileData& compileData,
	int entryPointIdx, int vertLayoutIdx, EqStringRef queryStr)
{
	// must outlive the request
	SlangFileSystemIncluder includer(compileData.shaderInfo, m_targetProps.includePaths, compileData.fileCache);
	includer.AddRef();
	SlangHashWriter hashWriter;
	hashWriter.AddRef();

	// a blob is referenced only by the same entry point and vertex layout
	hashWriter.write(reinterpret_cast<const char*>(&entryPointIdx), sizeof(entryPointIdx));
	hashWriter.write(reinterpret_cast<const char*>(&vertLayoutIdx), sizeof(vertLayoutIdx));
	const size_t numKeyChars = hashWriter.m_numChars;

	Slang::ComPtr<SlangCompileRequest> slangCompileRequest = CreateCompileRequestSlang(compileData, entryPointIdx, vertLayoutIdx, queryStr, ArrayRef<CompileTargetData>(nullptr), includer);
	slangCompileRequest->setWriter(SLANG_WRITER_CHANNEL_STD_OUTPUT, &hashWriter);

	if (SLANG_FAILED(slangCompileRequest->compile()) || hashWriter.m_numChars == numKeyChars)
		return 0;

	// Slang succeeds here even with errors, let the compilation report them
	const char* diagnostics = slangCompileRequest->getDiagnosticOutput();
	if (diagnostics && strstr(diagnostics, "error"))
		return 0;

	return hashWriter.m_hash;
}

bool CShaderCooker::CompileShaderSlang(
	ShaderPackageCompileData& compileData, 
	int entryPointIdx, int vertLayoutIdx, EqStringRef queryStr,
	ArrayRef<CompileTargetData> targetData,
	Array<ShaderInfo::Binding>& bindings, Array<ShaderInfo::VertexAttrib>& vertexAttribs)
{
	using namespace Slang;
	using namespace Threading;

	ShaderInfo& shaderInfo = compileData.shaderInfo;
	const ShaderInfo::EntryPoint& entryPoint = shaderInfo.entryPoints[entryPointIdx];
	const ShaderInfo::VertLayout& vertexLayout = shaderInfo.vertexLayouts[vertLayoutIdx];

	SlangFileSystemIncluder includer(shaderInfo, m_targetProps.includePaths, compileData.fileCache);
	includer.AddRef();

	ComPtr<SlangCompileRequest> slangCompileRequest = CreateCompileRequestSlang(compileData, entryPointIdx, vertLayoutIdx, queryStr, targetData, includer);
	if (SLANG_FAILED(slangCompileRequest->compile()))
	{
		MsgError("Slang Failed compiling %s %s %s\n%s\n\n", shaderInfo.name.ToCString(), vertexLayout.name.ToCString(), queryStr.ToCString(), (const char*)slangCompileRequest->getDiagnosticOutput());

		Atomic::Store(compileData.compileErrors, true);
		return false;
	}

	slang::ShaderReflection* shaderReflection = slang::ShaderReflection::get(slangCompileRequest);

	// construct bindings for PipelineLayout
	{
		slang::VariableLayoutReflection* varLayoutReflection = shaderReflection->getGlobalParamsVarLayout();
		slang::TypeLayoutReflection* typeLayoutReflection = varLayoutReflection->getTypeLayout();

		auto slangBindingTypeToD3DRangeType = [](SlangBindingType bindingType, SlangResourceAccess accessType) {
			switch (bindingType & SLANG_BINDING_TYPE_BASE_MASK)
			{
			case SLANG_BINDING_TYPE_SAMPLER:
				return BINDING_RANGE_SAMPLER;
			case SLANG_BINDING_TYPE_CONSTANT_BUFFER:
				return BINDING_RANGE_CBV;
			case SLANG_BINDING_TYPE_TEXTURE:
			case SLANG_BINDING_TYPE_PARAMETER_BLOCK:
			case SLANG_BINDING_TYPE_TYPED_BUFFER:
			case SLANG_BINDING_TYPE_RAW_BUFFER:
				switch (accessType)
				{
				case SLANG_RESOURCE_ACCESS_READ_WRITE:
				case SLANG_RESOURCE_ACCESS_WRITE:
					return BINDING_RANGE_UAV;
				default:
					return BINDING_RANGE_SRV;
				}
			default:
				return BINDING_RANGE_SRV;
			}
		};

		int bindingRegisterCounter[8][BINDING_RANGE_SAMPLER + 1]{ 0 };

		auto parseResourceBinding = [&](slang::VariableLayoutReflection* param, slang::TypeLayoutReflection* type, const char* paramName, EBindingRangeType bindingRangeType) {
			ShaderInfo::Binding& binding = bindings.append();
			binding.name = paramName;

			binding.descriptorSetIdx = param->getBindingSpace();
			binding.index = param->getBindingIndex();

			switch (type->getResourceAccess())
			{
			case SLANG_RESOURCE_ACCESS_READ_WRITE:
				binding.rwFlags = RWFLAG_READ | RWFLAG_WRITE; break;
			case SLANG_RESOURCE_ACCESS_READ:
				binding.rwFlags = RWFLAG_READ; break;
			case SLANG_RESOURCE_ACCESS_WRITE:
				binding.rwFlags = RWFLAG_WRITE; break;
			}

			if (bindingRangeType == BINDING_RANGE_SRV && (binding.rwFlags & RWFLAG_WRITE))
				bindingRangeType = BINDING_RANGE_UAV;

			const int bindingSpace = 0;	// currently hardcoded - Slang is buggy as hell!
			const int registerIndex = bindingRegisterCounter[bindingSpace][static_cast<int>(bindingRangeType)]++;
			binding.rangeType = bindingRangeType;
			binding.registerIdx = registerIndex;

			switch (type->getResourceShape())
			{
			case SLANG_STRUCTURED_BUFFER:
			case SLANG_BYTE_ADDRESS_BUFFER:
				binding.type = BINDENTRY_BUFFER; break;
			default:
				binding.type = BINDENTRY_TEXTURE;
			}

			// that means readonly storage textures can be treated as SRVs
			if (binding.type == BINDENTRY_TEXTURE && (binding.rwFlags & RWFLAG_WRITE))
				binding.type = BINDENTRY_STORAGETEXTURE;
		};

		auto parseBinding = [&](slang::VariableLayoutReflection* param, const slang::BindingType bindingType)
		{
			auto paramName = param->getName();
			auto type = param->getTypeLayout();

			const SlangResourceAccess accessType = type->getResourceAccess();
			const EBindingRangeType bindingRangeType = slangBindingTypeToD3DRangeType(static_cast<SlangBindingType>(bindingType), accessType);

			switch (type->getKind())
			{
			case slang::TypeReflection::Kind::Struct:
			{
				// check for first field in struct
				// must be byte address buffer or structured buffer
				auto layout = param->getTypeLayout();
				const int fieldCount = layout->getFieldCount();
				for (int f = 0; f < fieldCount; f++)
				{
					auto field = layout->getFieldByIndex(f);
					auto type = field->getTypeLayout();
					if (type->getKind() == slang::TypeReflection::Kind::Struct || type->getKind() == slang::TypeReflection::Kind::Array)
						continue;
					parseResourceBinding(param, type, paramName, bindingRangeType);
					break;
				}

				break;
			}
			case slang::TypeReflection::Kind::Resource:
			{
				parseResourceBinding(param, type, paramName, bindingRangeType);
				break;
			}
			case slang::TypeReflection::Kind::SamplerState:
			{
				ShaderInfo::Binding& binding = bindings.append();
				binding.name = paramName;
				binding.type = BINDENTRY_SAMPLER;
				binding.rwFlags = RWFLAG_UNIFORM;

				binding.descriptorSetIdx = param->getBindingSpace();
				binding.index = param->getBindingIndex();

				const int bindingSpace = 0;	// currently hardcoded - Slang is buggy as hell!
				const int registerIndex = bindingRegisterCounter[bindingSpace][static_cast<int>(bindingRangeType)]++;
				binding.rangeType = bindingRangeType;
				binding.registerIdx = registerIndex;
				break;
			}
			case slang::TypeReflection::Kind::ConstantBuffer:
			{
				ShaderInfo::Binding& binding = bindings.append();
				binding.name = paramName;
				binding.type = BINDENTRY_BUFFER;
				binding.rwFlags = RWFLAG_UNIFORM;

				binding.descriptorSetIdx = param->getBindingSpace();
				binding.index = param->getBindingIndex();

				const int bindingSpace = 0;	// currently hardcoded - Slang is buggy as hell!
				const int registerIndex = bindingRegisterCounter[bindingSpace][static_cast<int>(bindingRangeType)]++;
				binding.rangeType = bindingRangeType;
				binding.registerIdx = registerIndex;
				break;
			}
			}
		};

		// the reflection above has the layout of the first target. Descriptors of D3D12 have the element size
		// of a structured buffer, it's taken from the D3D layout
		slang::ProgramLayout* d3dLayout = nullptr;
		ComPtr<slang::IComponentType> slangProgram;
		slangCompileRequest->getProgramWithEntryPoints(slangProgram.writeRef());
		for (const CompileTargetData& tgtData : targetData)
		{
			if (tgtData.type == SHADERMODULE_DXIL || tgtData.type == SHADERMODULE_DXBC)
				d3dLayout = slangProgram->getLayout(tgtData.targetIdx);
		}

		// the buffer can be the first resource field of a struct, as in parseBinding
		auto getStructStride = [](slang::TypeLayoutReflection* type) -> int {
			if (type->getKind() == slang::TypeReflection::Kind::Struct)
			{
				const int fieldCount = type->getFieldCount();
				for (int f = 0; f < fieldCount; f++)
				{
					slang::TypeLayoutReflection* fieldType = type->getFieldByIndex(f)->getTypeLayout();
					if (fieldType->getKind() == slang::TypeReflection::Kind::Struct || fieldType->getKind() == slang::TypeReflection::Kind::Array)
						continue;
					type = fieldType;
					break;
				}
			}
			if (type->getKind() != slang::TypeReflection::Kind::Resource || (type->getResourceShape() & SLANG_RESOURCE_BASE_SHAPE_MASK) != SLANG_STRUCTURED_BUFFER)
				return 0;
			return static_cast<int>(type->getElementTypeLayout()->getStride());
		};

		const int paramCount = shaderReflection->getParameterCount();
		for (int i = 0; i < paramCount; i++)
		{
			auto param = shaderReflection->getParameterByIndex(i);
			const slang::BindingType bindingType = typeLayoutReflection->getBindingRangeType(i);

			auto layout = param->getTypeLayout();
			switch (layout->getKind())
			{
			case slang::TypeReflection::Kind::ParameterBlock:
			{
				ASSERT_FAIL("ParameterBlock binding parsing is not implemented yet");

				//auto resType = layout->getElementVarLayout()->getTypeLayout();
				//const int fieldCount = resType->getFieldCount();
				//for (int f = 0; f < fieldCount; f++)
				//{
				//	auto field = resType->getFieldByIndex(f);
				//	auto type = field->getType();
				//	
				//	break;
				//}
				break;
			}
			default:
			{
				const int firstBinding = bindings.numElem();
				parseBinding(param, bindingType);
				if (d3dLayout && bindings.numElem() > firstBinding)
					bindings.back().structStride = getStructStride(d3dLayout->getParameterByIndex(i)->getTypeLayout());
			}
			}
		}

		//for (const ShaderInfo::Binding& binding : bindings)
		//{
		//	Msg("[vk_layout(%d,%d)] %s %s %s : register(%d, space%d)\n", binding.index, binding.descriptorSetIdx, GetRWFlagsString(binding.rwFlags).ToCString(), s_bindingTypeNames[binding.type], binding.name.ToCString(), binding.registerIdx, binding.descriptorSetIdx);
		//}
	}

	// get vertex layout
	if (entryPoint.kind == SHADERKIND_VERTEX)
	{
		slang::EntryPointReflection* slangEntryPointReflection = shaderReflection->getEntryPointByIndex(0);
		const int inputParamCount = slangEntryPointReflection->getParameterCount();
		for (int i = 0; i < inputParamCount; ++i)
		{
			slang::VariableLayoutReflection* param = slangEntryPointReflection->getParameterByIndex(i);
			slang::TypeReflection* type = param->getType();
			switch (type->getKind())
			{
			case slang::TypeReflection::Kind::Struct:
			{
				// check for first field in struct
				auto layout = param->getTypeLayout();
				for (int f = 0; f < layout->getFieldCount(); f++)
				{
					auto field = layout->getFieldByIndex(f);
					auto type = field->getType();
					if (type->getKind() == slang::TypeReflection::Kind::Struct || type->getKind() == slang::TypeReflection::Kind::Array)
						continue;

					ShaderInfo::VertexAttrib& attrib = vertexAttribs.append();
					attrib.name = field->getName();
					attrib.semantic = field->getSemanticName();
					attrib.location = param->getBindingIndex() + field->getBindingIndex();
				}
				break;
			}
			default:
			{
				ShaderInfo::VertexAttrib& attrib = vertexAttribs.append();
				attrib.name = param->getName();
				attrib.semantic = param->getSemanticName();
				attrib.location = param->getBindingIndex();
			}
			}
		}
	}

	if (entryPoint.kind == SHADERKIND_VERTEX)
		DevMsg(DEVMSG_GAME, "Vertex\n");
	else if (entryPoint.kind == SHADERKIND_FRAGMENT)
		DevMsg(DEVMSG_GAME, "Fragment\n");
	else if (entryPoint.kind == SHADERKIND_COMPUTE)
		DevMsg(DEVMSG_GAME, "Compute\n");

	BitArray allUsedBindingsValidation(PP_SL, bindings.numElem());

	// determine used bindings
	for (CompileTargetData& tgtData : targetData)
	{
		ComPtr<slang::IComponentType> slangEntryPoint;
		slangCompileRequest->getProgramWithEntryPoints(slangEntryPoint.writeRef());

		ComPtr<slang::IMetadata> slangMetadata;
		slangEntryPoint->getEntryPointMetadata(0, tgtData.targetIdx, slangMetadata.writeRef());

		tgtData.usedBindings.resize(bindings.numElem());

		DevMsg(DEVMSG_GAME, "\tTarget %s\n", s_shaderModuleTypeName[tgtData.type]);

		// build a bit set of used parameters for each target
		// used in RHI later to set or not set stuff
		for(int i = 0; i < bindings.numElem(); ++i)
		{
			static const SlangParameterCategory rangeToCategory[] = {
				SLANG_PARAMETER_CATEGORY_SHADER_RESOURCE,
				SLANG_PARAMETER_CATEGORY_UNORDERED_ACCESS,
				SLANG_PARAMETER_CATEGORY_CONSTANT_BUFFER,
				SLANG_PARAMETER_CATEGORY_SAMPLER_STATE
			};

			static char bindingRangeRegisterTypes[] = {
				't',
				'u',
				'b',
				's',
			};

			const ShaderInfo::Binding& binding = bindings[i];
			bool isUsed = false;
			if (tgtData.type == SHADERMODULE_SPIRV || tgtData.type == SHADERMODULE_WGSL)
			{
				slangMetadata->isParameterLocationUsed(SLANG_PARAMETER_CATEGORY_DESCRIPTOR_TABLE_SLOT, binding.descriptorSetIdx, binding.index, isUsed);
			}
			else
			{
				// why?

				const int bindingSpace = 0;	// currently hardcoded - Slang is buggy as hell!
				slangMetadata->isParameterLocationUsed(rangeToCategory[binding.rangeType], bindingSpace, binding.registerIdx, isUsed);
			}
			tgtData.usedBindings.set(i, isUsed);

			allUsedBindingsValidation.set(i, isUsed);

			DevMsg(DEVMSG_GAME, "\t\t[vk_layout(%d,%d)] %s %s %s : register(%c%d, space%d) stride %d USED: %d\n", binding.index, binding.descriptorSetIdx, GetRWFlagsString(binding.rwFlags).ToCString(), s_bindingTypeNames[binding.type], binding.name.ToCString(), bindingRangeRegisterTypes[binding.rangeType], binding.registerIdx, binding.descriptorSetIdx, binding.structStride, isUsed);
		}
	}

	// copy data
	for (CompileTargetData& tgtData : targetData)
	{
		// validate binding usages
		ASSERT_MSG(BitArrayImpl::compare(allUsedBindingsValidation.ptr(), tgtData.usedBindings.ptr(), allUsedBindingsValidation.numBits()) == 0, 
			"Bindings usage differs on shader %s vertex %s target %s, tell a programmer", shaderInfo.name.ToCString(), vertexLayout.name.ToCString(), s_shaderModuleTypeName[tgtData.type]);

		ComPtr<ISlangBlob> slangTargetBlob;
		slangCompileRequest->getEntryPointCodeBlob(0, tgtData.targetIdx, slangTargetBlob.writeRef());

		CMemoryStream blobData(PP_SL);
		blobData.Open((uint8_t*)slangTargetBlob->getBufferPointer(), slangTargetBlob->getBufferSize());

		const int blobSize = blobData.GetSize();
		tgtData.resultData.Open(FS_OPEN_WRITE);

		// store blob size and blob itself
		tgtData.resultData.WriteObj(blobSize);
		tgtData.resultData.AppendStream(&blobData);

		// store binding usage bits
		tgtData.resultData.WriteArray(tgtData.usedBindings.ptr(), bitArray2Dword(tgtData.usedBindings.numBits()));
	}

	return true;
}

static Threading::CEqMutex s_resultsMutex;

void CShaderCooker::AddOrReferenceCompilationResult(ShaderInfo& shaderInfo, ShaderInfo::Result& outResult, ArrayRef<CompileTargetData> targetData)
{
	const ShaderInfo::EntryPoint& entryPoint = shaderInfo.entryPoints[outResult.entryPointIdx];
	const ShaderInfo::VertLayout& vertexLayout = shaderInfo.vertexLayouts[outResult.vertLayoutIdx];

	uint32 resultCRC[SHADERMODULE_TYPES]{ 0 };
	for (CompileTargetData& tgtData : targetData)
	{
		uint32& crc = resultCRC[tgtData.type];
		CRC32_InitChecksum(crc);
		CRC32_UpdateChecksum(crc, &entryPoint.kind, sizeof(entryPoint.kind));
		if (entryPoint.kind == SHADERKIND_VERTEX)	// other stages are the same for all layouts
			CRC32_UpdateChecksum(crc, vertexLayout.name.ToCString(), vertexLayout.name.Length());
		CRC32_UpdateChecksum(crc, tgtData.resultData.GetBasePointer(), tgtData.resultData.GetSize());
		CRC32_FinishChecksum(crc);
	}

	{
		Threading::CScopedMutex m(s_resultsMutex);

		// Reference the result which has the same output for all targets.
		// References and unfinished results have no CRC, so they are never found here
		const int refIdx = arrayFindIndexF(shaderInfo.results, [&resultCRC](const ShaderInfo::Result& result) {
			return memcmp(result.crc32, resultCRC, sizeof(resultCRC)) == 0;
		});

		if (refIdx != -1)
		{
			ASSERT_MSG(entryPoint.kind == shaderInfo.results[refIdx].kindFlag, "Referenced shader kind is invalid (checksum collision?)");
			outResult.refResult = refIdx;
			return;
		}
		memcpy(outResult.crc32, resultCRC, sizeof(resultCRC));
	}

	for (CompileTargetData& tgtData : targetData)
	{
		outResult.data[tgtData.type].Open(FS_OPEN_WRITE | FS_OPEN_READ);
		tgtData.resultData.WriteToStream(&outResult.data[tgtData.type]);
	}
}

void CShaderCooker::ProcessShader(ShaderInfo& shaderInfo, SyncJob& syncJob)
{
	using namespace Threading;

	const EqString targetFileName = fnmPathCombine(m_targetProps.targetFolder, EqString::Format("%s.shd", shaderInfo.name));

	CRefPtr<ShaderPackageCompileData> compileData;
	{
		CMemoryStream shaderSourceString{ PP_SL };
		EqString shaderSourceFullName;
		if (shaderInfo.type != ShaderInfo::SHADER_PACKAGE)
		{
			if (shaderInfo.sourceText.Length())
			{
				const int _zero = 0;
				shaderSourceString.Open(FS_OPEN_READ | FS_OPEN_WRITE);
				shaderSourceString.Write(shaderInfo.sourceText.GetData(), shaderInfo.sourceText.Length(), 1);
				// CRC is already computed for source

				// use .def file name
				shaderSourceFullName = shaderInfo.sourceFilename;
			}
			else if (shaderInfo.sourceFilename.Length())
			{
				if (shaderInfo.type == ShaderInfo::SHADER_EXT)
				{
					for (const EqString& path : m_targetProps.includePaths)
					{
						shaderSourceFullName = fnmPathCombine(path, shaderInfo.sourceFilename);
						if (g_fileSystem->FileExist(shaderSourceFullName, SP_ROOT))
							break;
					}
				}
				else
					shaderSourceFullName = fnmPathCombine(m_targetProps.sourceShaderPath, shaderInfo.sourceFilename);

				IFileStreamPtr file = g_fileSystem->Open(shaderSourceFullName, FS_OPEN_READ, SP_ROOT);
				if (!file)
				{
					MsgError("Unable to open source file for %s\n", shaderInfo.name.ToCString());
					return;
				}
				shaderSourceString.Open(FS_OPEN_READ | FS_OPEN_WRITE);
				shaderSourceString.AppendStream(file);

				// generate CRC from shader source file and append to the shader desc CRC
				CRC32_UpdateChecksum(shaderInfo.crc32, shaderSourceString.GetBasePointer(), shaderSourceString.GetSize());
			}
			else
			{
				ASSERT_FAIL("SourceFile or SourceText contains zero characters or programmer error");
				return;
			}
		}
		compileData = CRefPtr_new(ShaderPackageCompileData, shaderInfo, targetFileName, shaderSourceFullName, std::move(shaderSourceString));
	}

	// process all includes CRCs
	// also collect pipeline layouts
	{
		ShaderIncluderImpl includer(shaderInfo, m_targetProps.includePaths);
		IncludeCRCProcessor processor{ shaderInfo };

		EqStringRef sourceName = shaderInfo.sourceFilename.Length() ? shaderInfo.sourceFilename : shaderInfo.name;

		const char* incText = (const char*)compileData->shaderSourceString.GetBasePointer();
		const int incLength = compileData->shaderSourceString.Tell();

		ProcessIncludesRecursively(sourceName, incText, incLength, includer, processor);
	}

	// now check CRC from loaded file
	if (HasMatchingCRC(shaderInfo.crc32) && g_fileSystem->FileExist(targetFileName, SP_ROOT))
	{
		AddNewCRC(shaderInfo);

		MsgInfo("Skipping shader '%s' (no changes made)\n", shaderInfo.name.ToCString());
		return;
	}

	FunctionJob* completeJob = PPNew FunctionJob("ShaderCompleteJob", [this, compileData](void*, int) {
		ShaderInfo& shaderInfo = compileData->shaderInfo;

		// the code of all shaders takes hundreds of megabytes, do not keep it until the end of cooking
		defer {
			shaderInfo.results.clear(true);
		};

		// a permutation with equal source can refer to a result which became a reference itself after the compilation
		int storedCount = 0;
		for (ShaderInfo::Result& result : shaderInfo.results)
		{
			if (result.refResult == -1)
			{
				++storedCount;
				continue;
			}
			while (shaderInfo.results[result.refResult].refResult != -1)
				result.refResult = shaderInfo.results[result.refResult].refResult;
		}

		if (shaderInfo.results.numElem())
			MsgInfo("%s: %d permutations, %d compiled, %d stored\n", shaderInfo.name.ToCString(), shaderInfo.results.numElem(), compileData->numCompiled, storedCount);

		// Store files
		if (!compileData->compileErrors && (shaderInfo.results.numElem() || shaderInfo.addedFiles.numElem()))
		{
			CDPKFileWriter shaderPackFile("shaders", 4);
			if (!shaderPackFile.Begin(compileData->targetFileName))
			{
				MsgError("Unable to create pack file %s\n", compileData->targetFileName.ToCString());
				return;
			}

			AddNewCRC(shaderInfo);

			// Store shader info
			KVSection shaderInfoKvs;
			shaderInfoKvs.SetName(shaderInfo.name);
			{
				KVSection& definesSec = shaderInfoKvs.CreateSection("Defines");
				for (EqString& defineStr : compileData->switchDefines)
					definesSec.AddValue(defineStr);
			}

			// store vertex layout info
			{
				KVSection& vertexLayoutsSec = shaderInfoKvs.CreateSection("VertexLayouts");
				for (ShaderInfo::VertLayout& vertLayout : shaderInfo.vertexLayouts)
				{
					KVSection& layoutSec = vertexLayoutsSec.CreateSection(vertLayout.name);
					if (vertLayout.aliasOf != -1)
					{
						layoutSec.AddValue("aliasOf");
						layoutSec.AddValue(shaderInfo.vertexLayouts[vertLayout.aliasOf].name);
					}
				}
			}

			KVSection& fileListSec = shaderInfoKvs.CreateSection("FileList");

			int shaderFileCount = 0;
			Array<int> referenceRemap(PP_SL);
			referenceRemap.setNum(shaderInfo.results.numElem());

			// Store shader outputs in separate files
			for (int i = 0; i < shaderInfo.results.numElem(); ++i)
			{
				const ShaderInfo::Result& result = shaderInfo.results[i];
				const ShaderInfo::VertLayout& layout = shaderInfo.vertexLayouts[result.vertLayoutIdx];

				if (result.refResult != -1)
					continue;
				referenceRemap[i] = shaderFileCount++;

				KVSection& shaderBlobSec = fileListSec.CreateSection("blob");
				shaderBlobSec.AddValue(result.vertLayoutIdx);

				EqString shaderFileName = EqString::Format("%s-%s", layout.name.ToCString(), result.queryStr.ToCString());
				if (result.kindFlag == SHADERKIND_VERTEX)
				{
					shaderBlobSec.AddValue("Vertex");
					shaderFileName.Append(".vert");
				}
				else if (result.kindFlag == SHADERKIND_FRAGMENT)
				{
					shaderBlobSec.AddValue("Fragment");
					shaderFileName.Append(".frag");
				}
				else if (result.kindFlag == SHADERKIND_COMPUTE)
				{
					shaderBlobSec.AddValue("Compute");
					shaderFileName.Append(".comp");
				}

				shaderBlobSec.AddValue(shaderInfo.entryPoints[result.entryPointIdx].name);
				shaderBlobSec.AddValue(result.queryStr);

				if (result.kindFlag == SHADERKIND_VERTEX)
				{
					KVSection& vertexSec = shaderBlobSec.CreateSection("Vertex");
					vertexSec.AddValue(layout.name);
					for (const ShaderInfo::VertexAttrib& vertAttribs : result.vertexAttribs)
					{
						KVSection& vertAttribSec = vertexSec.CreateSection(vertAttribs.name.ToCString());
						vertAttribSec.AddValue(vertAttribs.location);
						vertAttribSec.AddValue(vertAttribs.semantic);
					}
				}

				if (!result.bindings.isEmpty())
				{
					KVSection& bindingsSec = shaderBlobSec.CreateSection("Bindings");
					for (const ShaderInfo::Binding& binding : result.bindings)
					{
						KVSection& entrySec = bindingsSec.CreateSection(binding.name.ToCString());
						entrySec.AddValue(s_bindingTypeNames[binding.type]);
						entrySec.AddValue(GetRWFlagsString(binding.rwFlags));
						entrySec.AddValue(binding.descriptorSetIdx);
						entrySec.AddValue(binding.index);
						entrySec.AddValue(binding.rangeType);
						entrySec.AddValue(binding.registerIdx);
						entrySec.AddValue(binding.structStride);
					}
				}

				// Write shader bytecode files
				if(result.data[SHADERMODULE_SPIRV].IsValid())
					shaderPackFile.Add(&result.data[SHADERMODULE_SPIRV], shaderFileName + s_shaderModuleTypeExt[SHADERMODULE_SPIRV]);
				if(result.data[SHADERMODULE_DXBC].IsValid())
					shaderPackFile.Add(&result.data[SHADERMODULE_DXBC], shaderFileName + s_shaderModuleTypeExt[SHADERMODULE_DXBC]);
				if(result.data[SHADERMODULE_DXIL].IsValid())
					shaderPackFile.Add(&result.data[SHADERMODULE_DXIL], shaderFileName + s_shaderModuleTypeExt[SHADERMODULE_DXIL]);
				if (result.data[SHADERMODULE_WGSL].IsValid())
					shaderPackFile.Add(&result.data[SHADERMODULE_WGSL], shaderFileName + s_shaderModuleTypeExt[SHADERMODULE_WGSL]);
			}

			for (const ShaderInfo::Result& result : shaderInfo.results)
			{
				const ShaderInfo::VertLayout& layout = shaderInfo.vertexLayouts[result.vertLayoutIdx];
				if (result.refResult == -1)
					continue;

				ASSERT_MSG(result.refResult != -1, "Something went wrong, got empty shader and no reference id");
				ASSERT(shaderInfo.results[result.refResult].kindFlag == result.kindFlag);

				// Reference shader bytecode file
				KVSection& refSec = fileListSec.CreateSection("ref");
				refSec.AddValue(result.vertLayoutIdx);

				if (result.kindFlag == SHADERKIND_VERTEX)
					refSec.AddValue("Vertex");
				else if (result.kindFlag == SHADERKIND_FRAGMENT)
					refSec.AddValue("Fragment");
				else if (result.kindFlag == SHADERKIND_COMPUTE)
					refSec.AddValue("Compute");

				refSec.AddValue(shaderInfo.entryPoints[result.entryPointIdx].name);
				refSec.AddValue(result.queryStr);
				refSec.AddValue(referenceRemap[result.refResult]);
			}

			// put added files
			for (const ShaderInfo::AddFile& addFile : shaderInfo.addedFiles)
			{
				IFileStreamPtr filePtr = g_fileSystem->Open(addFile.fileName, FS_OPEN_READ, SP_ROOT);
				shaderPackFile.Add(filePtr, addFile.values.back());

				KVSection& fileSec = fileListSec.CreateSection(addFile.values[0]);
				for(int i = 1; i < addFile.values.numElem(); ++i)
					fileSec.AddValue(addFile.values[i]);
			}

			CMemoryStream shaderInfoData(PP_SL);
			shaderInfoData.Open(FS_OPEN_WRITE, nullptr, 8192);
			KeyValues::WriteBinary(&shaderInfoData, shaderInfoKvs);
			shaderPackFile.Add(&shaderInfoData, "ShaderInfo");

			shaderPackFile.End();
		}
	});
	completeJob->DeleteOnFinish();
	completeJob->InitJob();

	syncJob.AddWait(completeJob);

	if (shaderInfo.type != ShaderInfo::SHADER_PACKAGE)
	{
		// collect all defines into flat list
		for (const ShaderInfo::Variant& variant : shaderInfo.variants)
		{
			if(variant.baseVariant != -1)
				compileData->switchDefines.append(variant.defines);
		}

		MsgWarning("Processing shader %s (%d vertex layouts %d defines)\n", shaderInfo.name.ToCString(), shaderInfo.vertexLayouts.numElem(), compileData->switchDefines.numElem());

		const int totalVariantCount = 1 << compileData->switchDefines.numElem();

		// jobs keep references to the results, so the array must never be reallocated
		shaderInfo.results.reserve(shaderInfo.vertexLayouts.numElem() * totalVariantCount * shaderInfo.entryPoints.numElem());

		for (int vertLayoutIdx = 0; vertLayoutIdx < shaderInfo.vertexLayouts.numElem(); ++vertLayoutIdx)
		{
			if (compileData->compileErrors)
				break;

			const ShaderInfo::VertLayout& vertexLayout = shaderInfo.vertexLayouts[vertLayoutIdx];
			if (vertexLayout.aliasOf != -1)
			{
				// skip
				MsgInfo("   - ref vertex %s as %s\n", shaderInfo.vertexLayouts[vertexLayout.aliasOf].name.ToCString(), vertexLayout.name.ToCString());
				continue;
			}

			auto ProcessShaderVariant = [](CShaderCooker* _this, ShaderPackageCompileData* compileData, int vertLayoutIdx, int variantIdx) {
				if (compileData->compileErrors)
					return;

				ShaderInfo& shaderInfo = compileData->shaderInfo;
				const ShaderInfo::VertLayout& vertexLayout = shaderInfo.vertexLayouts[vertLayoutIdx];

				EqString queryStr;
				for (int switchDef = 0; switchDef < compileData->switchDefines.numElem(); ++switchDef)
				{
					if (variantIdx & (1 << switchDef))
					{
						if (arrayFindIndex(vertexLayout.excludeDefines, compileData->switchDefines[switchDef]) != -1)
						{
							MsgWarning("Skipping %s %s\n", vertexLayout.name.ToCString(), compileData->switchDefines[switchDef].ToCString());
							return;
						}

						if (queryStr.Length())
							queryStr.Append("|");
						queryStr.Append(compileData->switchDefines[switchDef]);
					}
				}

				auto isDefined = [&](const char* define)
				{
					for (int switchDef = 0; switchDef < compileData->switchDefines.numElem(); ++switchDef)
					{
						if ((variantIdx & (1 << switchDef)) && compileData->switchDefines[switchDef] == define)
							return true;
					}
					return false;
				};

				for (const ShaderInfo::SkipCombo& skip : shaderInfo.skipCombos)
				{
					bool matches = !skip.defines.isEmpty();
					for (const EqString& define : skip.defines)
					{
						// !DEFINE - it is not set
						const bool isNegative = define[0] == '!';
						if (isDefined(define.ToCString() + isNegative) == isNegative)
							matches = false;
					}
					if (matches)
						return;
				}

				for (int entryPointIdx = 0; entryPointIdx < shaderInfo.entryPoints.numElem(); ++entryPointIdx)
				{
					if (compileData->compileErrors)
						break;

					const uint64 preprocessedHash = _this->GetPreprocessedHashSlang(*compileData, entryPointIdx, vertLayoutIdx, queryStr);

					// store result
					s_resultsMutex.Lock();
					const int resultIdx = shaderInfo.results.numElem();
					ShaderInfo::Result& result = shaderInfo.results.append();

					// the first permutation with this source is compiled, others refer to it
					if (preprocessedHash)
					{
						auto it = compileData->preprocessedResults.find(preprocessedHash);
						if (it.atEnd())
							compileData->preprocessedResults.insert(preprocessedHash, resultIdx);
						else
							result.refResult = *it;
					}

					const bool needCompile = (result.refResult == -1);
					if (needCompile)
						++compileData->numCompiled;
					s_resultsMutex.Unlock();

					result.queryStr = queryStr;
					result.vertLayoutIdx = vertLayoutIdx;
					result.entryPointIdx = entryPointIdx;
					result.kindFlag = shaderInfo.entryPoints[entryPointIdx].kind;

					if (!needCompile)
						continue;

					FixedArray<CompileTargetData, SHADERMODULE_TYPES> compileTargets;
					for(EShaderModuleType blobType : _this->m_targetProps.blobTypes)
						compileTargets.append({ blobType });

					// Slang can compile into SPIRV, DXIL, WGSL
					if (!_this->CompileShaderSlang(*compileData, entryPointIdx, vertLayoutIdx, queryStr, compileTargets, result.bindings, result.vertexAttribs))
					{
						result.isError = true;
						break;
					}

					_this->AddOrReferenceCompilationResult(shaderInfo, result, compileTargets);
				}

				//if(!stopCompilation)
				//	Msg("   - compiled variant '%s' (%d)\n", queryStr.ToCString(), nSwitch);
			};

			MsgWarning("   Compiling for vertex %s\n", vertexLayout.name.ToCString());
			for (int i = 0; i < totalVariantCount; ++i)
			{
				FunctionJob* compileVariantJob = PPNew FunctionJob(vertexLayout.name, [&, this, compileData, vertLayoutIdx, i](void*, int) {
					ProcessShaderVariant(this, compileData.Ptr(), vertLayoutIdx, i);
				});

				compileVariantJob->DeleteOnFinish();
				completeJob->AddWait(compileVariantJob);
				m_jobMng.InitStartJob(compileVariantJob);
			}
		}
	}

	m_jobMng.StartJob(completeJob);
}

bool CShaderCooker::Init(const char* confFileName, const char* targetName)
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

		// source shader settings
		{
			EqStringRef shadersSrc;
			if (!currentTarget->Get("SourcePath").GetValues(shadersSrc))
			{
				MsgError("Target '%s' SourcePath folder is not specified!\n", targetName);
				return false;
			}

			EqStringRef sourceFileExt;
			if (!currentTarget->Get("SourceExt").GetValues(sourceFileExt))
			{
				MsgWarning("Target '%s' SourceExt is not specified, default to 'tga'\n", targetName);
				sourceFileExt = "tga";
			}

			for (const KVSection& includePathKey : currentTarget->Keys("includePath"))
			{
				EqString includePath;
				includePathKey.GetValues(includePath);

				ProcessVariableString(includePath);

				m_targetProps.includePaths.append(std::move(includePath));
			}

			for (auto val : currentTarget->Get("blobs").Values<EqStringRef>())
			{
				bool added = false;
				for (int type = 0; type < SHADERMODULE_TYPES; ++type)
				{
					if (!val.CompareCaseIns(s_shaderModuleTypeName[type]))
					{
						m_targetProps.blobTypes.append(static_cast<EShaderModuleType>(type));
						added = true;
						break;
					}
				}

				if(!added)
					MsgError("Target '%s' unknown blob type %s\n", targetName, val.ToCString());
			}

			if (m_targetProps.blobTypes.isEmpty())
			{
				MsgError("Target '%s' missing 'blobs' values or has invalid values\n", targetName);
				return false;
			}

			m_targetProps.sourceShaderPath = shadersSrc;
			m_targetProps.sourceShaderDescExt = sourceFileExt.TrimChar('.');

			ProcessVariableString(m_targetProps.sourceShaderPath);
		}

		// target settings
		{
			EqStringRef targetFolder;
			if (!currentTarget->Get("output").GetValues(targetFolder))
			{
				MsgError("Target '%s' missing 'output' value\n", targetName);
				return false;
			}

			m_targetProps.targetFolder = targetFolder;

			ProcessVariableString(m_targetProps.targetFolder);

			g_fileSystem->MakeDir(m_targetProps.targetFolder, SP_ROOT);
		}
	}

	return true;
}

void CShaderCooker::Execute()
{
	// perform batch conversion
	Msg("Shader source path: '%s'\n", m_targetProps.sourceShaderPath.ToCString());

	const EqString searchTemplate = fnmPathCombine(m_targetProps.sourceShaderPath, "*");

	// walk up shader files
	SearchFolderForShaders(searchTemplate);

	int totalVariationCount = 0;
	for (ShaderInfo& shaderInfo : m_shaderList)
		totalVariationCount += shaderInfo.totalVariationCount;

	Msg("Got %d shaders %d variations total\n", m_shaderList.numElem(), totalVariationCount);

	EqString crcFileName(EqString::Format("%s/shaders_crc.txt", m_targetProps.targetFolder.ToCString()));

	// load CRC list, check for existing shader files, and skip if necessary
	KV_LoadFromFile(crcFileName, SP_ROOT, m_batchConfig.crcSec);

	// process shader files
	
	SyncJob syncJob("WaitForCompilationComplete");
	syncJob.InitSignal();
	for (ShaderInfo& shaderInfo : m_shaderList)
		ProcessShader(shaderInfo, syncJob);

	m_jobMng.InitStartJob(&syncJob);
	syncJob.GetSignal()->Wait();

	// save CRC list file
	IFileStreamPtr pStream = g_fileSystem->Open(crcFileName, FS_OPEN_WRITE, SP_ROOT);
	if (pStream)
		KeyValues::WriteText(pStream, m_batchConfig.newCRCSec);
}

void CookTarget(CEqJobManager& jobMng, const char* pszTargetName, const char* shaderNameFilter)
{
	CShaderCooker cooker(jobMng);
	if (!cooker.Init("ShaderCooker.CONFIG", pszTargetName))
		return;
	cooker.SetFilter(shaderNameFilter);
	cooker.Execute();
}