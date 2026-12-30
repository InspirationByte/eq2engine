//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium material sub-rendering system
//
// Features: - Cached texture loading
//			 - Material management
//			 - Shader management
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IDkCore.h"
#include "core/IFileSystem.h"
#include "core/IEqParallelJobs.h"
#include "core/ICommandLine.h"
#include "core/ConVar.h"
#include "core/ConCommand.h"
#include "utils/KeyValues.h"
#include "MaterialSystem.h"
#include "imaging/ImageLoader.h"
#include "imaging/PixWriter.h"
#include "material.h"
#include "materialvar.h"
#include "MaterialProxy.h"
#include "TextureLoader.h"
#include "Renderers/IRenderLibrary.h"
#include "materialsystem1/MeshBuilder.h"


using namespace Threading;
static CEqMutex s_matSystemMutex;
static CEqMutex s_matSystemPipelineMutex;
static CEqMutex s_matSystemBufferMutex;
static CEqMutex s_matSystemPendingMutex;	// m_pendingCmdBuffers, queued by the main and render threads
static CEqMutex s_uniformPoolMutex;

DECLARE_INTERNAL_SHADERS()

IShaderAPI* g_renderAPI = nullptr;

// register material system
static CMaterialSystem s_matsystem;
IMaterialSystem* g_matSystem = &s_matsystem;

struct DynMeshVertexProto
{
	maVec4		pos;
	TVec2D<half>	texCoord;
	uint			color;
	TVec4D<half>	normal;
};

// standard vertex format used by the material system's dynamic mesh instance
static VertexLayoutDesc& GetDynamicMeshLayout()
{
	const int stride = sizeof(DynMeshVertexProto);
	static VertexLayoutDesc s_levModelDrawVertLayout = Builder<VertexLayoutDesc>()
		.Stride(stride)
		.Attribute(StringIdConst24("_position"), offsetOf(DynMeshVertexProto, pos), ATTRIBUTEFORMAT_FLOAT, 4)
		.Attribute(StringIdConst24("_texCoord"), offsetOf(DynMeshVertexProto, texCoord), ATTRIBUTEFORMAT_HALF, 4)
		.Attribute(StringIdConst24("_color"), offsetOf(DynMeshVertexProto, color), ATTRIBUTEFORMAT_UINT8, 4)
		.Attribute(StringIdConst24("_normal"), offsetOf(DynMeshVertexProto, normal), ATTRIBUTEFORMAT_HALF, 4)
		.End();
	return s_levModelDrawVertLayout;
}

DECLARE_CVAR(r_vSync, "1", "Vertical syncronization", CV_ARCHIVE);
DECLARE_CVAR_CLAMP(r_vSyncInterval, "0", 0, 4, "Screen refreshes per frame, replaces sys_maxfps with the refresh rate divided by it. 0 - sys_maxfps is used", CV_ARCHIVE);
DECLARE_CVAR(r_pipelineCacheDisable, "0", "Disable pipeline cache and reusing compatible pipelines", CV_CHEAT);
DECLARE_CVAR(r_showPipelineCacheMisses, "0", "Show warning messages about shader pipeline cache misses", CV_ARCHIVE);
DECLARE_CVAR(mat_debugDedupTransient, "1", nullptr, CV_CHEAT);

DECLARE_CVAR_CLAMP(r_loadmiplevel, "0", 0, 3, "Mipmap level to load, needs texture reloading", CV_ARCHIVE);
DECLARE_CVAR_CLAMP(r_anisotropic, "16", 1, 16, "Maximum anisotropic filtering level of texture samplers, applies to samplers bound after the change", CV_ARCHIVE);
DECLARE_CVAR_CLAMP(r_renderScale, "1", 0.25, 2.0, "Render framebuffer scale", CV_ARCHIVE);

DECLARE_CVAR(r_depthBias, "-0.000001", nullptr, CV_CHEAT);
DECLARE_CVAR(r_slopeDepthBias, "-1.5", nullptr, CV_CHEAT);

// the commands run while render jobs may use the materials, the changes are applied by ApplyDeferredChanges
DECLARE_CMD(mat_reload, "Reloads all materials and shaders, or only the materials given by name", CV_CHEAT)
{
	if (CMD_ARGC == 0)
	{
		s_matsystem.RequestDeferredChange(CMaterialSystem::RELOAD_ALL, nullptr);
		return;
	}

	for (int i = 0; i < CMD_ARGC; ++i)
		s_matsystem.RequestDeferredChange(CMaterialSystem::RELOAD_MATERIAL, EqString(CMD_ARGV(i)));
}

DECLARE_CMD(mat_reloadShader, "Reloads specific shader", CV_CHEAT)
{
	if(CMD_ARGC > 0)
		s_matsystem.RequestDeferredChange(CMaterialSystem::RELOAD_SHADER, EqString(CMD_ARGV(0)));
}

DECLARE_CMD(mat_print, "Print MatSystem info and loaded material list", 0)
{
	s_matsystem.PrintLoadedMaterials();
}

DECLARE_CMD(mat_releaseUnused, "Releases unused materials", 0)
{
	s_matsystem.RequestDeferredChange(CMaterialSystem::RELEASE_UNUSED, nullptr);
}

//
// Threaded material loader
//

class CEqMatSystemThreadedLoader : public CEqThread
{
public:
	virtual int Run()
	{
		IMaterial* nextMaterial = nullptr;
		{
			CScopedMutex m(s_matSystemMutex);
			auto it = m_newMaterials.begin();
			if (!it.atEnd())
			{
				nextMaterial = it.key();
				m_newMaterials.remove(it);
			}
		}

		if (!nextMaterial)
		{
			// loading goes first
			DeleteUnusedShaders();
			return 0;
		}

		CMaterial* matSysMaterial = static_cast<CMaterial*>(nextMaterial);

		// check if loader is only one owning the material
		if (matSysMaterial->Ref_Count() == 1)
		{
			MsgWarning("[MatSys] Material %s is freed before loading\n", matSysMaterial->GetName());

			// switch state back
			Atomic::CompareExchange(matSysMaterial->m_state, MATERIAL_LOAD_INQUEUE, MATERIAL_LOAD_NEED_LOAD);
			matSysMaterial->Ref_Drop();
			SignalWork();
			return 0;
		}

		matSysMaterial->Ref_Drop();

		// load this material
		matSysMaterial->DoLoadShaderAndTextures();

		// try load text
		if(m_newMaterials.size() || m_unusedShaders.numElem())
			SignalWork();

		return 0;
	}

	void AddMaterial(IMaterialPtr pMaterial)
	{
		if (!pMaterial)
			return;

		ASSERT(pMaterial->GetState() == MATERIAL_LOAD_INQUEUE);

		if (g_parallelJobs->IsInitialized() && g_renderAPI->GetProgressiveTextureFrequency() == 0)
		{
			// Wooohoo Blast Processing!
			FunctionJob* job = PPNew FunctionJob("LoadMaterialJob", [pMaterial](void*, int) {
				((CMaterial*)pMaterial.Ptr())->DoLoadShaderAndTextures();
			});
			job->DeleteOnFinish();
			g_parallelJobs->GetJobMng(JOBMNG_BACKGROUND)->InitStartJob(job);

			return;
		}

		{
			CScopedMutex m(s_matSystemMutex);
			if (m_newMaterials.contains(pMaterial))
				return;

			pMaterial->Ref_Grab();
			m_newMaterials.insert(pMaterial);
		}

		SignalWork();
	}

	// takes the shaders detached from their materials
	void AddUnusedShaders(Array<IMatSystemShader*>& shaders)
	{
		{
			CScopedMutex m(s_matSystemMutex);
			m_unusedShaders.append(shaders);
		}

		if (IsRunning())
			SignalWork();
		else
			DeleteUnusedShaders();
	}

	// deletes the shaders with their textures, bind groups and buffers
	void DeleteUnusedShaders()
	{
		Array<IMatSystemShader*> shaders(PP_SL);
		{
			CScopedMutex m(s_matSystemMutex);
			shaders.swap(m_unusedShaders);
		}

		if (!shaders.numElem())
			return;

		PROF_EVENT("Delete Unused Shaders");
		for (IMatSystemShader* shader : shaders)
			delete shader;
	}

	int GetCount() const
	{
		return m_newMaterials.size();
	}

protected:
	Set<IMaterial*>				m_newMaterials{ PP_SL };
	Array<IMatSystemShader*>	m_unusedShaders{ PP_SL };
};

static CEqMatSystemThreadedLoader s_threadedMaterialLoader;
static CTextureLoader s_textureLoader;

//---------------------------------------------------------------------------

CMaterialSystem::CMaterialSystem()
{
	m_proxyTimer.GetTime(true);

	// register when the DLL is connected
	g_eqCore->RegisterInterface(this);
	g_eqCore->RegisterInterface(&s_textureLoader);

}

CMaterialSystem::~CMaterialSystem()
{
	// unregister when DLL disconnects
	g_eqCore->UnregisterInterface<CMaterialSystem>();
	g_eqCore->UnregisterInterface<CTextureLoader>();
}

// Initializes material system
bool CMaterialSystem::Init(const MaterialsInitSettings& config)
{
	Msg(" \n--------- MaterialSystem Init --------- \n");

	const KVSection* matSystemSettings = g_eqCore->GetConfig().FindSection("MaterialSystem");

	ASSERT(m_shaderAPI == nullptr);

	// store the configuration
	m_config = config.renderConfig;

	// setup material and texture folders
	{
		// regular materials
		m_materialsPath = config.materialsPath;
		if(!m_materialsPath.Length())
			m_materialsPath = KV_GetValueString(matSystemSettings ? matSystemSettings->FindSection("MaterialsPath") : nullptr, 0, "materials/");

		fnmPathFixSeparators(m_materialsPath);

		if (m_materialsPath.ToCString()[m_materialsPath.Length() - 1] != CORRECT_PATH_SEPARATOR)
			m_materialsPath.Append(CORRECT_PATH_SEPARATOR);

		// sources
		m_materialsSRCPath = config.materialsSRCPath;
		if(!m_materialsSRCPath.Length())
			m_materialsSRCPath = KV_GetValueString(matSystemSettings ? matSystemSettings->FindSection("MaterialsSRCPath") : nullptr, 0, "materialsSRC/");

		fnmPathFixSeparators(m_materialsSRCPath);

		if (m_materialsSRCPath.ToCString()[m_materialsSRCPath.Length() - 1] != CORRECT_PATH_SEPARATOR)
			m_materialsSRCPath.Append(CORRECT_PATH_SEPARATOR);

		// copy default path
		EqString texturePath = config.texturePath;
		EqString textureSRCPath = config.textureSRCPath;

		if (texturePath[0] == 0)
			texturePath = m_materialsPath.GetData();

		if (textureSRCPath[0] == 0)
			textureSRCPath = m_materialsSRCPath.GetData();

		s_textureLoader.Initialize(texturePath, textureSRCPath);
	}

	auto tryLoadRenderer = [this, &config](const char* rendererName)
	{
		EqString loadErr;
		OSModule* renderModule = g_eqCore->OpenModule(rendererName, &loadErr);
		IRenderManager* renderMng = nullptr;
		IRenderLibrary* renderLib = nullptr;
		IShaderAPI* shaderAPI = nullptr;

		DevMsg(DEVMSG_MATSYSTEM, "Trying renderer %s\n", rendererName);
		
		defer 
		{
			if(shaderAPI)
			{
				m_renderLibrary = renderLib;
				m_rendermodule = renderModule;
				m_shaderAPI = shaderAPI;
			}
			else
			{
				g_eqCore->UnregisterInterface<IRenderManager>();
				g_eqCore->CloseModule(renderModule);
			}
		};

		if(!renderModule)
		{
			MsgError("Can't load renderer '%s' - %s\n", rendererName, loadErr.ToCString());
			return false;
		}

		renderMng = g_eqCore->GetInterface<IRenderManager>();
		if(!renderMng)
		{
			ErrorMsg("MatSystem Error: %s does not provide render manager interface", rendererName);
			return false;
		}

		renderLib = renderMng->CreateRenderer(config.shaderApiParams);
		if(!renderLib)
		{
			ErrorMsg("MatSystem Error: %s failed to create renderer interface", rendererName);
			return false;
		}

		// render library initialization
		if( !renderLib->InitCaps() )
			return false;

		if(!renderLib->InitAPI(config.shaderApiParams))
		{
			renderLib->ExitAPI();
			return false;
		}

		// we created all we've need
		shaderAPI = renderLib->GetRenderer();

		if(!shaderAPI)
		{
			ErrorMsg("Fatal error! Couldn't create ShaderAPI interface!\n");
			return false;
		}

		// init new created shader api with this parameters
		shaderAPI->Init(config.shaderApiParams);

		return true;
	};

#ifdef PLAT_ANDROID
	EqString rendererName = "libeqWGPURHI";

	if(!tryLoadRenderer(rendererName))
		return false;
#else
	// try explicitly set renderer
	EqString rendererName = config.rendererName;

	const int rendererCmdLine = g_cmdLine->Find("-renderer");
	if (rendererCmdLine != -1)
		rendererName = g_cmdLine->GetArgumentsOf(rendererCmdLine);
	else if(g_cmdLine->Find("-norender") != -1)
		rendererName = "eqNullRHI";

	if (rendererName.Length())
	{
		if(!tryLoadRenderer(rendererName))
		{
			ErrorMsg("Could not init renderer %s\n", rendererName.ToCString());
			return false;
		}
	}
	else
	{
		// try first working renderer from E2.CONFIG
		const KVSection* rendererKey = matSystemSettings ? matSystemSettings->FindSection("Renderer") : nullptr;
		if(rendererKey)
		{
			for(int i = 0; i < rendererKey->ValueCount(); ++i)
			{
				if(tryLoadRenderer(KV_GetValueString(rendererKey, i)))
				{
					break;
				}
			}

			if(!m_shaderAPI)
			{
				ErrorMsg("Could not init any renderer - perhaps your hardware does not support any\n");
				return false;
			}
		}
		else
		{
			rendererName = "eqWGPURHI";

			if(!tryLoadRenderer(rendererName))
			{
				ErrorMsg("Could not init renderer %s\n", rendererName.ToCString());
				return false;
			}
		}
	}

#endif // PLAT_ANDROID

	m_renderLibrary->SetBackbufferSize(m_backbufferSize.x, m_backbufferSize.y);
	g_renderAPI = m_shaderAPI;

	// not started on demand: materials are queued from several threads and starting is not thread safe
	s_threadedMaterialLoader.StartWorkerThread("matSystemLoader");

	// initialize some resources
	LoadShaderPackages();
	REGISTER_INTERNAL_SHADERS();

	CreateWhiteTexture();
	CreateErrorTexture();
	CreateDefaultDepthTexture();
	InitDefaultMaterial();
	InitStandardMaterialProxies();

	const VertexLayoutDesc& dynMeshLayout = GetDynamicMeshLayout();
	m_dynamicMeshVertexFormat = g_renderAPI->CreateVertexFormat("DynMeshVertex", ArrayCRef(&dynMeshLayout, 1));
	
	return true;
}

void CMaterialSystem::LoadShaderPackages()
{
	// load known shader packages by factory name
	for (auto it = m_shaderFactoryList.begin(); !it.atEnd(); ++it)
	{
		MatSysShaderFactory& factory = *it;
		m_shaderAPI->FreeShaderPackage(it.key());

		EqString shaderPackPath = fnmPathCombine("shaders", fnmPathApplyExt(factory.shaderName, "shd"));
		const int shaderCount = m_shaderAPI->LoadShaderPackage(shaderPackPath);
		if (!shaderCount)
			MsgWarning("[MatSys] Shader '%s' missing shaders or package file\n", factory.shaderName);
	}
}

void CMaterialSystem::Shutdown()
{
	if (!m_renderLibrary || !m_rendermodule || !m_shaderAPI)
		return;

	Msg("MatSystem shutdown...\n");

	// shutdown thread first
	s_threadedMaterialLoader.StopThread(true);
	s_threadedMaterialLoader.DeleteUnusedShaders();

	m_globalMaterialVars.variableMap.clear(true);
	m_globalMaterialVars.variables.clear(true);

	for (int i = 0; i < m_proxyUpdateCmdRecorders.numElem(); ++i)
	{
		*m_proxyUpdateCmdRecorders[i] = nullptr;
		delete m_proxyUpdateCmdRecorders[i];
	}
	m_proxyUpdateCmdRecorders.clear();
	m_bufferCmdRecorder = nullptr;
	m_transientUniformBuffers = {};

	m_defaultMaterial = nullptr;
	m_gridMaterial = nullptr;
	m_currentEnvmapTexture = nullptr;
	m_defaultDepthTexture = nullptr;
	m_pendingCmdBuffers.clear(true);
	m_dynamicMeshes.clear(true);
	m_freeDynamicMeshes.clear(true);
	m_dynamicMeshVertexFormat = nullptr;

	for (int i = 0; i < elementsOf(m_errorTexture); ++i)
		m_errorTexture[i] = nullptr;

	for (int i = 0; i < elementsOf(m_whiteTexture); ++i)
		m_whiteTexture[i] = nullptr;

	FreeMaterials();
	m_uniformPoolBuffers.clear(true);

	m_renderPipelineCache.clear(true);
	m_shaderOverrideList.clear(true);
	m_proxyFactoryList.clear(true);

	m_shaderAPI->Shutdown();
	m_shaderAPI = nullptr;
	g_renderAPI = nullptr;

	m_renderLibrary->ExitAPI();

	for(OSModule* shaderModule : m_shaderLibs)
		g_eqCore->CloseModule(shaderModule);
	m_shaderLibs.clear(true);

	// shutdown render libraries, all shaders and other
	g_eqCore->CloseModule( m_rendermodule );
	m_rendermodule = nullptr;
}

void CMaterialSystem::CreateWhiteTexture()
{
	const int nWidth = 4;
	const int nHeight = 4;

	{
		CImagePtr img = CRefPtr_new(CImage);

		ubyte* texData = img->Create(FORMAT_RGBA8, nWidth, nHeight, CImage::IMAGE_DEPTH_CUBEMAP, 1);
		const int dataSize = img->GetMipMappedSize(0, 1) * img->GetArraySize();
		memset(texData, 0xffffffff, dataSize);

		img->SetName("_matsys_white_cb");

		ASSERT(img->GetImageType() == IMAGE_TYPE_CUBE);
		m_whiteTexture[TEXDIMENSION_CUBE] = m_shaderAPI->CreateTexture(img, SamplerStateParams(TEXFILTER_TRILINEAR_ANISO, TEXADDRESS_CLAMP), TEXFLAG_IGNORE_QUALITY);
	}

	{
		CImagePtr img = CRefPtr_new(CImage);

		ubyte* texData = img->Create(FORMAT_RGBA8, nWidth, nHeight, 1, 1);
		const int dataSize = img->GetMipMappedSize(0, 1) * img->GetArraySize();
		memset(texData, 0xffffffff, dataSize);

		img->SetName("_matsys_white");

		ASSERT(img->GetImageType() == IMAGE_TYPE_2D);
		m_whiteTexture[TEXDIMENSION_2D] = m_shaderAPI->CreateTexture(img, SamplerStateParams(TEXFILTER_TRILINEAR_ANISO, TEXADDRESS_CLAMP), TEXFLAG_IGNORE_QUALITY);
	}
}

void CMaterialSystem::CreateErrorTexture()
{
	bool justCreated = false;
	m_errorTexture[TEXDIMENSION_2D] = m_shaderAPI->FindOrCreateTexture("error", justCreated);
	m_errorTexture[TEXDIMENSION_2D]->GenerateErrorTexture();

	m_errorTexture[TEXDIMENSION_CUBE] = m_shaderAPI->FindOrCreateTexture("error_cube", justCreated);
	m_errorTexture[TEXDIMENSION_CUBE]->GenerateErrorTexture(TEXFLAG_CUBEMAP);
}

void CMaterialSystem::CreateDefaultDepthTexture()
{
	ETextureFormat texFormat = FORMAT_D32F;
	const ShaderAPICapabilities& caps = m_shaderAPI->GetCaps();
	if(!caps.renderTargetFormatsSupported[texFormat])
		texFormat = FORMAT_D24S8;
	if(!caps.renderTargetFormatsSupported[texFormat])
		texFormat = FORMAT_D24;
	if(!caps.renderTargetFormatsSupported[texFormat])
		texFormat = FORMAT_D16;

	m_defaultDepthTexture = m_shaderAPI->CreateRenderTarget(
		Builder<TextureDesc>()
		.Name("_matSys_depthBuffer")
		.Format(texFormat)
		.Size(800, 600)
		.Sampler(SamplerStateParams(TEXFILTER_NEAREST, TEXADDRESS_CLAMP))
		.End()
	);

	ASSERT_MSG(m_defaultDepthTexture, "Unable to create default depth texture");
}

void CMaterialSystem::InitDefaultMaterial()
{
	if(!m_defaultMaterial)
	{
		KVSection defaultParams;
		defaultParams.SetName("Default"); // set shader 'Default'
		defaultParams.SetKey("BaseTexture", "$basetexture");

		m_defaultMaterial = CreateMaterial("_default", &defaultParams);
		m_defaultMaterial->LoadShaderAndTextures();
	}

	if (!m_gridMaterial)
	{
		KVSection gridParams;
		gridParams.SetName("PristineGrid");
		gridParams
			.SetKey("lineWidth", 0.05f)
			.SetKey("lineSpacing", 1.0f);
		m_gridMaterial = g_matSystem->CreateMaterial("MatSysPristineGrid", &gridParams);
	}
}

MatSysRenderSettings& CMaterialSystem::GetConfiguration()
{
	return m_config;
}

// returns material path
const char* CMaterialSystem::GetMaterialPath() const
{
	return m_materialsPath.ToCString();
}

const char* CMaterialSystem::GetMaterialSRCPath() const
{
	return m_materialsSRCPath.ToCString();
}

// Adds new shader library
bool CMaterialSystem::LoadShaderLibrary(const char* libname)
{
	EqString loadErr;
	OSModule* shaderlib = g_eqCore->OpenModule( libname );
	if(!shaderlib)
	{
		MsgError("LoadShaderLibrary Error: Failed to load %s - %s\n", libname, loadErr.ToCString());
		return false;
	}

	typedef int (*InitShaderLibraryFunction)(IMaterialSystem* pMatSystem);

	InitShaderLibraryFunction functionPtr = (InitShaderLibraryFunction)g_eqCore->GetProcedureAddress(shaderlib, "InitShaderLibrary");
	if(!functionPtr)
	{
		MsgError("Invalid shader library '%s' - can't get InitShaderLibrary function!\n",libname);
		return false;
	}

	(functionPtr)(this);
	m_shaderLibs.append(shaderlib);

	return true;
}

//------------------------------------------------------------------------------------------------

bool CMaterialSystem::IsMaterialExist(const char* szMaterialName) const
{
	EqStringRef fullMaterialpath = fnmPathCombine(m_materialsPath, fnmPathApplyExt(szMaterialName, s_materialFileExt));
	return g_fileSystem->FileExist(fullMaterialpath);
}

// creates new material with defined parameters
void CMaterialSystem::CreateMaterialInternal(CRefPtr<CMaterial> material, const KVSection* params)
{
	PROF_EVENT("MatSystem Load Material");

	// create new material
	CMaterial* pMaterial = static_cast<CMaterial*>(material.Ptr());

	// if no params, we can load it a usual way
	if (params)
		pMaterial->Init(m_shaderAPI, params);
	else
		pMaterial->Init(m_shaderAPI);

	Atomic::Exchange(pMaterial->m_isInitialized, 1);
}

IMaterialPtr CMaterialSystem::CreateMaterial(const char* szMaterialName, const KVSection* params, int instanceFormatId)
{
	// must have names
	ASSERT_MSG(strlen(szMaterialName) > 0, "CreateMaterial - name is empty!");

	CRefPtr<CMaterial> material = CRefPtr_new(CMaterial, szMaterialName, instanceFormatId, false);

	{
		CScopedMutex m(s_matSystemMutex);

		const int nameHash = material->m_nameHash;

		// add to list
		ASSERT_MSG(m_loadedMaterials.find(nameHash) == m_loadedMaterials.end(), "Material %s was already created under that name", szMaterialName);
		m_loadedMaterials.insert(nameHash, material);
	}

	CreateMaterialInternal(material, params);
	return IMaterialPtr(material);
}

IMaterialPtr CMaterialSystem::GetMaterial(const char* szMaterialName, int instanceFormatId)
{
	if(*szMaterialName == 0)
		return nullptr;

	EqString materialName(szMaterialName);
	fnmPathFixSeparators(materialName);
	materialName.TrimChar(_CORRECT_PATH_SEPARATOR_STR, true, false);

	const int nameHash = StringId24(materialName, true);

	CRefPtr<CMaterial> existingMaterial;
	CRefPtr<CMaterial> newMaterial;

	// find the material with existing name
	// it could be a material that was not been loaded from disk
	{
		CScopedMutex m(s_matSystemMutex);

		auto it = m_loadedMaterials.find(nameHash);
		if (!it.atEnd())
		{
			existingMaterial = CRefPtr<CMaterial>(static_cast<CMaterial*>(*it));
		}
		else
		{
			// by default try to load material file from disk
			newMaterial = CRefPtr_new(CMaterial, materialName, instanceFormatId, true);
			m_loadedMaterials.insert(nameHash, newMaterial);
		}
	}

	if (existingMaterial)
	{
		// another thread may be still reading it
		existingMaterial->WaitForInit();
		return IMaterialPtr(existingMaterial);
	}

	CreateMaterialInternal(newMaterial, nullptr);
	return IMaterialPtr(newMaterial);
}

// If we have unliaded material, just load it
void CMaterialSystem::PreloadNewMaterials()
{
	CScopedMutex m(s_matSystemMutex);
	
	for (auto it = m_loadedMaterials.begin(); !it.atEnd(); ++it)
	{
		QueueLoading(IMaterialPtr(it.value()));
	}
}

// releases non-used materials
void CMaterialSystem::ReleaseUnusedMaterials()
{
	CScopedMutex m(s_matSystemMutex);

	// the loader thread deletes them, it takes milliseconds
	Array<IMatSystemShader*> unusedShaders(PP_SL);
	for (auto it = m_loadedMaterials.begin(); !it.atEnd(); ++it)
	{
		CMaterial* material = (CMaterial*)*it;

		// don't unload default material
		if(!CString::CompareCaseIns(material->GetName(), "Default"))
			continue;

		if (material->GetState() != MATERIAL_LOAD_OK)
			continue;

		const uint framesDiff = m_frame - material->m_frameBound;
		if(framesDiff < (uint)m_config.materialFlushThresh)
			continue;

		if (IMatSystemShader* shader = material->Flush())
			unusedShaders.append(shader);
	}

	// drop pipeline caches (pipelines, layouts, shared bind groups) of shader classes without materials.
	// Pending pipeline jobs only resolve their futures, so dropping them is safe.
	int droppedCaches = 0;
	{
		CScopedMutex m(s_matSystemPipelineMutex);

		Array<int> unusedCaches(PP_SL);
		for (auto it = m_renderPipelineCache.begin(); !it.atEnd(); ++it)
		{
			if (it.value().users <= 0)
				unusedCaches.append(it.key());
		}

		for (int shaderNameHash : unusedCaches)
			m_renderPipelineCache.remove(shaderNameHash);
		droppedCaches = unusedCaches.numElem();
	}

	DevMsg(DEVMSG_MATSYSTEM, "ReleaseUnusedMaterials: %d materials flushed, %d pipeline caches dropped\n", unusedShaders.numElem(), droppedCaches);

	if (unusedShaders.numElem())
		s_threadedMaterialLoader.AddUnusedShaders(unusedShaders);
}

// Reloads materials
void CMaterialSystem::ReloadAllMaterials()
{
	CScopedMutex m(s_matSystemMutex);

	MsgInfo("Reloading all materials and shaders...\n");
	Array<IMaterialPtr> loadingList(PP_SL);

	const int oldFreq = m_shaderAPI->GetProgressiveTextureFrequency();
	m_shaderAPI->SetProgressiveTextureFrequency(0);

	for (auto it = m_shaderFactoryList.begin(); !it.atEnd(); ++it)
	{
		MatSysShaderFactory& factory = *it;
		m_shaderAPI->ReloadShaderPackage(it.key());
	}

	// free all shaders first, they release pipeline caches
	for (auto it = m_loadedMaterials.begin(); !it.atEnd(); ++it)
	{
		CMaterial* material = static_cast<CMaterial*>(*it);
		material->Cleanup(material->m_loadFromDisk, true);
	}

	// drop pipeline cache
	{
		CScopedMutex m(s_matSystemPipelineMutex);
		m_renderPipelineCache.clear(true);
	}

	for (auto it = m_loadedMaterials.begin(); !it.atEnd(); ++it)
	{
		CMaterial* material = static_cast<CMaterial*>(*it);

		const bool loadedFromDisk = material->m_loadFromDisk;

		// don't reload materials which are not from disk
		if(!loadedFromDisk)
			material->Init(m_shaderAPI, nullptr);
		else
			material->Init(m_shaderAPI);

		material->m_needUpdateGPUProxies = true;

		// preload material if it was ever used before
		if(material->m_frameBound > 0)
			loadingList.append(IMaterialPtr(material));
	}

	// issue loading after all materials were freed
	// - this is a guarantee to shader recompilation
	for(int i = 0; i < loadingList.numElem(); i++)
		QueueLoading( loadingList[i] );

	m_shaderAPI->SetProgressiveTextureFrequency(oldFreq);
}

void CMaterialSystem::RequestDeferredChange(EDeferredChange change, const char* name)
{
	CScopedMutex m(s_matSystemMutex);
	switch (change)
	{
		case RELOAD_ALL:
			m_reloadAllRequested = true;
			break;
		case RELOAD_SHADER:
			m_reloadShaderRequests.addUnique(EqString(name));
			break;
		case RELOAD_MATERIAL:
			m_reloadMaterialRequests.addUnique(EqString(name));
			break;
		case RELEASE_UNUSED:
			m_releaseUnusedRequested = true;
			break;
	}
}

void CMaterialSystem::ApplyDeferredChanges(bool releaseUnused)
{
	// the application has a point without render jobs, BeginFrame no longer applies the changes
	m_appAppliesChanges = true;
	ApplyDeferredChangesInternal(releaseUnused);
}

void CMaterialSystem::ApplyDeferredChangesInternal(bool releaseUnused)
{
	bool reloadAll = false;
	Array<EqString> shaderNames(PP_SL);
	Array<EqString> materialNames(PP_SL);
	{
		CScopedMutex m(s_matSystemMutex);
		releaseUnused = releaseUnused || m_releaseUnusedRequested;
		m_releaseUnusedRequested = false;

		reloadAll = m_reloadAllRequested;
		m_reloadAllRequested = false;
		shaderNames.swap(m_reloadShaderRequests);
		materialNames.swap(m_reloadMaterialRequests);
	}

	if (reloadAll || shaderNames.numElem() || materialNames.numElem())
	{
		if (reloadAll)
		{
			ReloadAllMaterials();
		}
		else
		{
			for (const EqString& shaderName : shaderNames)
				ReloadShader(shaderName);

			for (const EqString& materialName : materialNames)
				ReloadMaterial(materialName);
		}

		WaitAllMaterialsLoaded();
	}

	if (releaseUnused)
		ReleaseUnusedMaterials();
}

void CMaterialSystem::ReloadMaterial(const char* name)
{
	EqString materialName(name);
	fnmPathFixSeparators(materialName);
	materialName.TrimChar(_CORRECT_PATH_SEPARATOR_STR, true, false);

	const int nameHash = StringId24(materialName, true);

	CScopedMutex m(s_matSystemMutex);

	auto it = m_loadedMaterials.find(nameHash);
	if (it.atEnd())
	{
		MsgWarning("[MatSys] Material '%s' is not loaded\n", materialName.ToCString());
		return;
	}

	CMaterial* material = static_cast<CMaterial*>(*it);
	MsgInfo("Reloading material %s\n", material->GetName());

	const int oldFreq = m_shaderAPI->GetProgressiveTextureFrequency();
	m_shaderAPI->SetProgressiveTextureFrequency(0);

	// pipelines of the old shader may depend on the material flags, they are created again on use
	const int shaderNameHash = material->m_shader ? StringId24(material->m_shader->GetName()) : 0;
	material->Cleanup(material->m_loadFromDisk, true);

	if (shaderNameHash)
	{
		CScopedMutex pm(s_matSystemPipelineMutex);
		m_renderPipelineCache.remove(shaderNameHash);
	}

	// the material object stays, so renderers holding it (GRIM draw infos) get the new data
	if (!material->m_loadFromDisk)
		material->Init(m_shaderAPI, nullptr);
	else
		material->Init(m_shaderAPI);

	material->m_needUpdateGPUProxies = true;

	if (material->m_frameBound > 0)
		QueueLoading(IMaterialPtr(material));

	m_shaderAPI->SetProgressiveTextureFrequency(oldFreq);
}

void CMaterialSystem::ReloadShader(const char* name)
{
	CScopedMutex m(s_matSystemMutex);

	const int shaderNameHash = StringId24(name);
	int shaderPackageFiles = 0;

	// load known shader packages by factory name
	{
		auto it = m_shaderFactoryList.find(shaderNameHash);
		if (it.atEnd())
			return;

		MsgInfo("Reloading shader %s and associate materials\n", name);

		MatSysShaderFactory& factory = *it;
		shaderPackageFiles = m_shaderAPI->ReloadShaderPackage(it.key());
	}

	if (!shaderPackageFiles)
	{
		MsgWarning("[MatSys] Shader '%s' missing shaders or package file\n", name);
		return;
	}

	Array<IMaterialPtr> loadingList(PP_SL);
	Array<CMaterial*> reloadList(PP_SL);

	const int oldFreq = m_shaderAPI->GetProgressiveTextureFrequency();
	m_shaderAPI->SetProgressiveTextureFrequency(0);

	// free shaders of materials which have that shader, they release the pipeline cache.
	// Materials without shader (not loaded or flushed) will load the new one on use.
	for (auto it = m_loadedMaterials.begin(); !it.atEnd(); ++it)
	{
		CMaterial* material = static_cast<CMaterial*>(*it);
		if (!material->m_shader || CString::Compare(material->m_shader->GetName(), name) != 0)
			continue;

		material->Cleanup(material->m_loadFromDisk, true);
		reloadList.append(material);
	}

	// clear pipeline cache
	{
		CScopedMutex m(s_matSystemPipelineMutex);
		m_renderPipelineCache.remove(shaderNameHash);
	}

	for (CMaterial* material : reloadList)
	{
		const bool loadedFromDisk = material->m_loadFromDisk;

		// don't reload materials which are not from disk
		if (!loadedFromDisk)
			material->Init(m_shaderAPI, nullptr);
		else
			material->Init(m_shaderAPI);

		material->m_needUpdateGPUProxies = true;

		// preload material if it was ever used before
		if (material->m_frameBound > 0)
			loadingList.append(IMaterialPtr(material));
	}

	// issue loading after all materials were freed
	// - this is a guarantee to shader recompilation
	for (int i = 0; i < loadingList.numElem(); i++)
		QueueLoading(loadingList[i]);

	m_shaderAPI->SetProgressiveTextureFrequency(oldFreq);
}

// frees all materials
void CMaterialSystem::FreeMaterials()
{
	CScopedMutex m(s_matSystemMutex);

	for (auto it = m_loadedMaterials.begin(); !it.atEnd(); ++it)
	{
		CMaterial* pMaterial = (CMaterial*)*it;
		DevMsg(DEVMSG_MATSYSTEM, "freeing material %s\n", pMaterial->GetName());
		pMaterial->Cleanup();
		delete pMaterial;
	}

	m_loadedMaterials.clear();
}

// frees single material
void CMaterialSystem::FreeMaterial(IMaterial* pMaterial)
{
	if(pMaterial == nullptr)
		return;

	ASSERT_MSG(pMaterial->Ref_Count() == 0, "Material %s refcount = %d", pMaterial->GetName(), pMaterial->Ref_Count());

	DevMsg(DEVMSG_MATSYSTEM, "freeing material %s\n", pMaterial->GetName());
	CMaterial* material = (CMaterial*)pMaterial;
	{
		CScopedMutex m(s_matSystemMutex);
		m_loadedMaterials.remove(material->m_nameHash);
	}
}

void CMaterialSystem::RegisterProxy(PROXY_FACTORY_CB dispfunc, const char* pszName)
{
	ShaderProxyFactory factory;
	factory.name = pszName;
	factory.func = dispfunc;

	m_proxyFactoryList.append(factory);
}

IMaterialProxy* CMaterialSystem::CreateProxyByName(const char* pszName)
{
	for(const ShaderProxyFactory& factory : m_proxyFactoryList)
	{
		if(!factory.name.CompareCaseIns(pszName))
			return (factory.func)();
	}

	return nullptr;
}

void CMaterialSystem::RegisterShader(const MatSysShaderFactory& factory)
{
	const int nameHash = StringId24(factory.shaderName);
	auto it = m_shaderFactoryList.find(nameHash);
	if (!it.atEnd())
	{
		ASSERT_FAIL("MatSys shader '%s' already exists!\n", factory.shaderName);
		return;
	}

	DevMsg(DEVMSG_MATSYSTEM, "Registering shader '%s'\n", factory.shaderName);
	it = m_shaderFactoryList.insert(nameHash, factory);

	if (m_shaderAPI)
	{
		EqString shaderPackPath = fnmPathCombine("shaders", fnmPathApplyExt(factory.shaderName, "shd"));
		const int shaderCount = m_shaderAPI->LoadShaderPackage(shaderPackPath);
		if(!shaderCount)
			MsgWarning("[MatSys] Shader '%s' missing shaders or package file\n", factory.shaderName);
	}
}

// registers overrider for shaders
void CMaterialSystem::RegisterShaderOverride(const char* shaderName, OVERRIDE_SHADER_CB func)
{
	ASSERT(func);

	ShaderOverride new_override;
	new_override.shaderName = shaderName;
	new_override.func = func;

	// this is a higher priority
	m_shaderOverrideList.insert(new_override, 0);
}

MatSysShaderPipelineCache& CMaterialSystem::AcquireRenderPipelineCache(int shaderNameHash)
{
	CScopedMutex m(s_matSystemPipelineMutex);
	MatSysShaderPipelineCache& cache = m_renderPipelineCache[shaderNameHash];
	++cache.users;
	return cache;
}

void CMaterialSystem::ReleaseRenderPipelineCache(int shaderNameHash)
{
	CScopedMutex m(s_matSystemPipelineMutex);
	auto it = m_renderPipelineCache.find(shaderNameHash);
	if (it.atEnd())
		return;

	MatSysShaderPipelineCache& cache = *it;
	ASSERT_MSG(cache.users > 0, "Pipeline cache has no users");
	if (cache.users > 0)
		--cache.users;
}

void CMaterialSystem::ReleaseSharedBindGroups()
{
	CScopedMutex m(s_matSystemPipelineMutex);
	for (auto it = m_renderPipelineCache.begin(); !it.atEnd(); ++it)
	{
		MatSysShaderPipelineCache& cache = *it;
		Threading::CScopedWriteLocker lock(cache.rwLock);
		for (MatSysShaderPipelineCache::SharedBindGroup& shared : cache.sharedBindGroups)
			shared = MatSysShaderPipelineCache::SharedBindGroup{};
	}
}

uint CMaterialSystem::GenerateRenderPassVersion()
{
	uint version = Atomic::Increment(m_renderPassVersion);

	// COM_UINT_MAX means 'any version' for shared bind groups
	if (version == COM_UINT_MAX)
		version = Atomic::Increment(m_renderPassVersion);
	return version;
}

const MatSysShaderFactory* CMaterialSystem::GetShaderFactory(const char* szShaderName, int instanceFormatId)
{
	EqString shaderName( szShaderName );

	// check the override table
	for(const ShaderOverride& override : m_shaderOverrideList)
	{
		if(!override.shaderName.CompareCaseIns(szShaderName))
		{
			const char* overrideShaderName = override.func(instanceFormatId);
			if(overrideShaderName && *overrideShaderName) // only if we have shader name
			{
				shaderName = overrideShaderName;
				break;
			}
		}
	}

	// now find the factory and dispatch
	const int nameHash = StringId24(shaderName);
	auto it = m_shaderFactoryList.find(nameHash);
	if (it.atEnd())
		return nullptr;
	
	return &it.value();
}

//------------------------------------------------------------------------------------------------

void CMaterialSystem::MarkMaterialUsed(IMaterial* material)
{
	if (!material)
		return;
	static_cast<CMaterial*>(material)->m_frameBound = m_frame;
}

//------------------------------------------------------------------------------------------------

// loads material or sends it to loader thread
void CMaterialSystem::QueueLoading(const IMaterialPtr& pMaterial)
{
	CMaterial* material = (CMaterial*)pMaterial.Ptr();
	if (!material)
		return;

	if(Atomic::CompareExchange(material->m_state, MATERIAL_LOAD_NEED_LOAD, MATERIAL_LOAD_INQUEUE) != MATERIAL_LOAD_NEED_LOAD)
		return;

	// loaded material is not flushed by the release of unused materials until it was unused for materialFlushThresh frames
	material->m_frameBound = m_frame;

	if( m_config.threadedloader )
	{
		s_threadedMaterialLoader.AddMaterial(pMaterial);
	}
	else
	{
		material->DoLoadShaderAndTextures();
	}
}

int CMaterialSystem::GetLoadingQueue() const
{
	return s_threadedMaterialLoader.GetCount();
}

void CMaterialSystem::SetProxyDeltaTime(float deltaTime)
{
	m_proxyDeltaTime = deltaTime;
}

MatVarProxyUnk CMaterialSystem::FindGlobalMaterialVar(int nameHash) const
{
	CScopedMutex m(s_matSystemMutex);
	auto it = m_globalMaterialVars.variableMap.find(nameHash);
	if (it.atEnd())
		return MatVarProxyUnk();

	return MatVarProxyUnk(*it, *const_cast<MaterialVarBlock*>(&m_globalMaterialVars));
}

MatVarProxyUnk CMaterialSystem::FindGlobalMaterialVarByName(const char* pszVarName) const
{
	const int nameHash = StringId24(pszVarName);
	return FindGlobalMaterialVar(nameHash);
}

MatVarProxyUnk CMaterialSystem::GetGlobalMaterialVarByName(const char* pszVarName, const char* defaultValue)
{
	CScopedMutex m(s_matSystemMutex);

	const int nameHash = StringId24(pszVarName);

	auto it = m_globalMaterialVars.variableMap.find(nameHash);
	if (!it.atEnd())
		return MatVarProxyUnk(*it, m_globalMaterialVars);

	const int varId = m_globalMaterialVars.variables.numElem();
	MatVarData& newVar = m_globalMaterialVars.variables.append();
	MatVarHelper::Init(newVar, defaultValue);

	m_globalMaterialVars.variableMap.insert(nameHash, varId);

	return MatVarProxyUnk(varId, m_globalMaterialVars);
}

// waits for material loader thread is finished
bool CMaterialSystem::WaitAllMaterialsLoaded(int timeout)
{
	if (m_config.threadedloader && s_threadedMaterialLoader.IsRunning())
		return s_threadedMaterialLoader.WaitForThread(timeout);

	return true;
}

// transform operations
// sets up a matrix, projection, view, and world
void CMaterialSystem::SetMatrix(EMatrixMode mode, const maMat4 &matrix)
{
	m_matrices[(int)mode] = matrix;
	m_matrixDirty |= (1 << mode);
	++m_cameraChangeId;
}

// returns a typed matrix
void CMaterialSystem::GetMatrix(EMatrixMode mode, maMat4 &matrix) const
{
	matrix = m_matrices[(int)mode];
}

void CMaterialSystem::GetViewProjection(maMat4& matrix) const
{
	const int viewProjBits = (1 << MATRIXMODE_PROJECTION) | (1 << MATRIXMODE_VIEW);

	// cache view projection
	if (m_matrixDirty & viewProjBits)
		m_viewProjMatrix = matrix = m_matrices[MATRIXMODE_PROJECTION] * m_matrices[MATRIXMODE_VIEW];
	else
		matrix = m_viewProjMatrix;
}

// retunrs multiplied matrix
void CMaterialSystem::GetWorldViewProjection(maMat4 &matrix) const
{
	const int viewProjBits = (1 << MATRIXMODE_PROJECTION) | (1 << MATRIXMODE_VIEW);

	const int wvpBits = viewProjBits | (1 << MATRIXMODE_WORLD) | (1 << MATRIXMODE_WORLD2);
	maMat4 vproj = m_viewProjMatrix;
	maMat4 wvpMatrix = m_wvpMatrix;

	if (m_matrixDirty & viewProjBits)
		GetViewProjection(vproj);

	if(m_matrixDirty & wvpBits)
		m_wvpMatrix = wvpMatrix = vproj * (m_matrices[MATRIXMODE_WORLD2] * m_matrices[MATRIXMODE_WORLD]);

	m_matrixDirty = 0;

	matrix = wvpMatrix;
}

void CMaterialSystem::GetCameraParams(MatSysCamera& cameraParams, const maMat4& proj, const maMat4& view, const maMat4& world) const
{
	cameraParams.proj = proj;
	cameraParams.view = view;

	cameraParams.viewProj = proj * view * world;
	cameraParams.invViewProj = !cameraParams.viewProj;

	// TODO: viewport parameters in Matsystem
	cameraParams.viewport.near = 0.0f;
	cameraParams.viewport.far = 0.0f;
	cameraParams.viewport.invWidth = 1.0f;
	cameraParams.viewport.invHeight = 1.0f;

	// TODO: this is hacky wacky way, need to use CViewParams
	FogInfo fog;
	GetFogInfo(fog);
	cameraParams.position = fog.viewPos;

	// can use either fixed array or CMemoryStream with on-stack storage
	if (fog.enableFog)
	{
		cameraParams.fog.factor = fog.enableFog ? 1.0f : 0.0f;
		cameraParams.fog.near = fog.fogNear;
		cameraParams.fog.far = fog.fogFar;
		cameraParams.fog.scale = 1.0f / (fog.fogFar - fog.fogNear);
		cameraParams.fog.color = fog.fogColor;
	}
	else
	{
		cameraParams.fog.factor = 0.0f;
		cameraParams.fog.near = 1000000.0f;
		cameraParams.fog.far = 1000000.0f;
		cameraParams.fog.scale = 1.0f;
		cameraParams.fog.color = color_white;
	}
}

const IMaterialPtr& CMaterialSystem::GetDefaultMaterial() const
{
	return m_defaultMaterial;
}

const IMaterialPtr& CMaterialSystem::GetGridMaterial() const
{
	return m_gridMaterial;
}

const ITexturePtr& CMaterialSystem::GetWhiteTexture(ETextureDimension texDimension) const
{
	return m_whiteTexture[texDimension];
}

const ITexturePtr& CMaterialSystem::GetErrorCheckerboardTexture(ETextureDimension texDimension) const
{
	return m_errorTexture[texDimension];
}
//-----------------------------
// Frame operations
//-----------------------------

// tells 3d device to begin frame
bool CMaterialSystem::BeginFrame(ISwapChain* swapChain)
{
	if(!m_shaderAPI)
		return false;

	if (m_frameBegun)
		return false;

	// applications without render jobs overlapping the next frame
	if (!m_appAppliesChanges)
		ApplyDeferredChangesInternal(false);

	const bool prevDeviceState = m_shaderAPI->IsDeviceActive();
	if(!prevDeviceState)
	{
		for(DEVICE_LOST_RESTORE_CB cb : m_lostDeviceCb)
		{
			if(!cb())
				return false;
		}
	}

	m_renderLibrary->BeginFrame(swapChain, r_vSync.GetBool() ? maMax(r_vSyncInterval.GetInt(), 1) : 0);
	const bool deviceState = m_shaderAPI->IsDeviceActive();

	// r_renderScale resizes the targets without the device loss
	bool targetsResized = false;
	if (!swapChain)
	{
		const maIntVec2 targetSize = GetScaledBackbufferSize();
		targetsResized = m_defaultDepthTexture->GetWidth() != targetSize.x || m_defaultDepthTexture->GetHeight() != targetSize.y;
		m_shaderAPI->ResizeRenderTarget(m_defaultDepthTexture, { targetSize.x, targetSize.y, 1 });
	}

	if(deviceState && (!prevDeviceState || targetsResized))
	{
		for(DEVICE_LOST_RESTORE_CB cb : m_restoreDeviceCb)
		{
			if(!cb())
				return false;
		}
	}

	if (s_threadedMaterialLoader.GetCount())
		s_threadedMaterialLoader.SignalWork();

	FramePrepareInternal();
	return true;
}

void CMaterialSystem::FramePrepareInternal()
{
	if (m_frameBegun)
		return;

	m_frameBegun = true;

	// dismiss buffers if any left
	for(int i = 0; i < m_proxyUpdateCmdRecorders.numElem(); ++i)
		*m_proxyUpdateCmdRecorders[i] = nullptr;
}

void CMaterialSystem::FrameCompleteInternal()
{
	if (!m_frameBegun)
		return;

	m_frameBegun = false;

	for (CDynamicMesh& dynMesh : m_dynamicMeshes)
		dynMesh.OnEndFrame();

	bool hasPending;
	{
		CScopedMutex m(s_matSystemPendingMutex);
		for (int i = 0; i < m_proxyUpdateCmdRecorders.numElem(); ++i)
		{
			IGPUCommandRecorderPtr cmdRecorder = *m_proxyUpdateCmdRecorders[i];
			*m_proxyUpdateCmdRecorders[i] = nullptr;

			if (cmdRecorder)
				m_pendingCmdBuffers.append(cmdRecorder->End());
		}
		hasPending = m_pendingCmdBuffers.numElem() > 0;
	}

	if(hasPending)
		SubmitQueuedCommandsAwaitable();
}

IGPUCommandRecorderPtr CMaterialSystem::GetTlsProxyCmdRecorder()
{
	static thread_local IGPUCommandRecorderPtr* s_tlsProxyUpdateCmdRecorder = nullptr;
	if (!s_tlsProxyUpdateCmdRecorder)
	{
		CScopedMutex m(s_matSystemBufferMutex);
		s_tlsProxyUpdateCmdRecorder = PPNew IGPUCommandRecorderPtr(); 
		m_proxyUpdateCmdRecorders.append(s_tlsProxyUpdateCmdRecorder);
	}

	if (!(*s_tlsProxyUpdateCmdRecorder))
		*s_tlsProxyUpdateCmdRecorder = g_renderAPI->CreateCommandRecorder("ProxyUpdate");

	return *s_tlsProxyUpdateCmdRecorder;
}

// tells 3d device to end and present frame
bool CMaterialSystem::EndFrame()
{
	if (!m_shaderAPI)
		return false;

	if (!m_frameBegun)
		return false;

	FrameCompleteInternal();

	++m_frame;
	m_proxyDeltaTime = m_proxyTimer.GetTime(true);

	m_renderLibrary->EndFrame();

	return true;
}

void CMaterialSystem::SubmitQueuedCommands()
{
	CScopedMutex m(s_matSystemPendingMutex);
	m_shaderAPI->SubmitCommandBuffers(m_pendingCmdBuffers);
	m_pendingCmdBuffers.clear();
}

Future<bool> CMaterialSystem::SubmitQueuedCommandsAwaitable()
{
	CScopedMutex m(s_matSystemPendingMutex);
	Future<bool> future = m_shaderAPI->SubmitCommandBuffersAwaitable(m_pendingCmdBuffers);
	m_pendingCmdBuffers.clear();

	return future;
}

void CMaterialSystem::TakeQueuedCommands(Array<IGPUCommandBufferPtr>& outCmdBuffers)
{
	CScopedMutex m(s_matSystemPendingMutex);
	QueueCommitInternalBuffers();
	outCmdBuffers.append(m_pendingCmdBuffers);
	m_pendingCmdBuffers.clear();

	// the taken commands write their transient slices after the commands queued from now on,
	// which must not share these slices
	CScopedMutex bufferLock(s_matSystemBufferMutex);
	m_transientSliceDedup.clear();
}

ITexturePtr CMaterialSystem::GetCurrentBackbuffer() const
{
	return m_renderLibrary->GetCurrentBackbuffer();
}

ITexturePtr CMaterialSystem::GetDefaultDepthBuffer() const
{
	return m_defaultDepthTexture;
}

// captures screenshot to CImage data
bool CMaterialSystem::CaptureScreenshot(CImage &img)
{
	return m_renderLibrary->CaptureScreenshot( img );
}

maIntVec2 CMaterialSystem::GetScaledBackbufferSize() const
{
	return maIntVec2(float(m_backbufferSize.x) * r_renderScale.GetFloat(), float(m_backbufferSize.y) * r_renderScale.GetFloat());
}

// resizes device back buffer. Must be called if window resized
void CMaterialSystem::SetDeviceBackbufferSize(int wide, int tall)
{
	m_backbufferSize = maIntVec2(wide, tall);
	if (!m_renderLibrary)
		return;

	m_renderLibrary->SetBackbufferSize(m_backbufferSize.x, m_backbufferSize.y);
}

// reports device focus mode
void CMaterialSystem::SetDeviceFocused(bool inFocus)
{
	if (!m_renderLibrary)
		return;
	m_renderLibrary->SetFocused(inFocus);
}

ISwapChainPtr CMaterialSystem::CreateSwapChain(const RenderWindowInfo& windowInfo)
{
	if (!m_renderLibrary)
		return nullptr;

	return m_renderLibrary->CreateSwapChain(windowInfo);
}

// fullscreen mode changing
bool CMaterialSystem::SetWindowed(bool enable)
{
	ASSERT_MSG(m_renderLibrary, "MatSystem is not initialized");

	const bool changeMode = (m_renderLibrary->IsWindowed() != enable);
	if(!changeMode)
		return true;

	for (DEVICE_LOST_RESTORE_CB cb : m_lostDeviceCb)
	{
		if (!cb())
			return false;
	}

	const bool result = m_renderLibrary->SetWindowed(enable);
	for (DEVICE_LOST_RESTORE_CB cb : m_restoreDeviceCb)
	{
		if (!cb())
			return false;
	}

	return result;
}

bool CMaterialSystem::IsWindowed() const
{
	return m_renderLibrary->IsWindowed();
}

// returns RHI device interface
IShaderAPI* CMaterialSystem::GetShaderAPI() const
{
	return m_shaderAPI;
}

void CMaterialSystem::GetPolyOffsetSettings(float& depthBias, float& depthBiasSlopeScale) const
{
	depthBias = -r_depthBias.GetFloat();
	depthBiasSlopeScale = -r_slopeDepthBias.GetFloat();
}

//--------------------------------------------------------------------------------------
// Shader dynamic states

// sets a fog info
void CMaterialSystem::SetFogInfo(const FogInfo &info)
{
	m_fogInfo = info;
	++m_cameraChangeId;
}

// returns fog info
void CMaterialSystem::GetFogInfo(FogInfo &info) const
{
	if( m_config.overdrawMode)
	{
		info = {};
		info.viewPos = m_fogInfo.viewPos;
		return;
	}

	info = m_fogInfo;
}

// sets pre-apply callback
void CMaterialSystem::SetEnvironmentMapTexture(const ITexturePtr& pEnvMapTexture)
{
	m_currentEnvmapTexture = pEnvMapTexture;
}

// returns current pre-apply callback
const ITexturePtr& CMaterialSystem::GetEnvironmentMapTexture() const
{
	return m_currentEnvmapTexture;
}

// sets up a 2D mode
void CMaterialSystem::Setup2D(float wide, float tall)
{
	SetMatrix(MATRIXMODE_PROJECTION, maProjection2DScreen(wide,tall));
	SetMatrix(MATRIXMODE_VIEW, identity4);
	SetMatrix(MATRIXMODE_WORLD, identity4);
	SetMatrix(MATRIXMODE_WORLD2, identity4);
}

// sets up 3D mode, projection
void CMaterialSystem::SetupProjection(float wide, float tall, float fFOV, float zNear, float zFar)
{
	SetMatrix(MATRIXMODE_PROJECTION, maPerspectiveMatrixY(maDeg2Rad(fFOV), wide, tall, zNear, zFar));
}

// sets up 3D mode, orthogonal
void CMaterialSystem::SetupOrtho(float left, float right, float top, float bottom, float zNear, float zFar)
{
	// using orthoMatrixR, because renderer fucks with Z-far plane
	SetMatrix(MATRIXMODE_PROJECTION, maOrthoMatrixR(left,right,top,bottom,zNear,zFar));
}

//-----------------------------
// Helper rendering operations
//-----------------------------

IDynamicMeshPtr CMaterialSystem::GetDynamicMesh(int vertexCount)
{
	if (m_freeDynamicMeshes.numElem())
	{
		for (int i = 0; i < m_freeDynamicMeshes.numElem(); ++i)
		{
			CDynamicMesh& dynMesh = m_dynamicMeshes[m_freeDynamicMeshes[i]];
			if (dynMesh.HasEnoughSpace(vertexCount))
			{
				m_freeDynamicMeshes.fastRemoveIndex(i);
				return IDynamicMeshPtr(&dynMesh);
			}
		}
	}

	const int id = m_dynamicMeshes.numElem();
	CDynamicMesh& dynMesh = m_dynamicMeshes.append();
	if (!dynMesh.Init(id, m_dynamicMeshVertexFormat))
	{
		m_dynamicMeshes.removeIndex(m_dynamicMeshes.numElem() - 1);
		ASSERT_FAIL("Failed to init DynamicMesh");
		return nullptr;
	}

	// NOTE: buffer is released on MeshBuffer::End
	return IDynamicMeshPtr(&dynMesh);
}

void CMaterialSystem::ReleaseDynamicMesh(int id)
{
	ASSERT_MSG(arrayFindIndex(m_freeDynamicMeshes, id), "DynamicMesh already released");
	ASSERT_MSG(m_dynamicMeshes.inRange(id), "Dynamic mesh ID is not valid");
	m_freeDynamicMeshes.append(id);
}

// returns temp buffer with data written. SubmitCommandBuffers uploads it to GPU
GPUBufferView CMaterialSystem::GetTransientUniformBuffer(const void* data, int64 size)
{
	CScopedMutex m(s_matSystemBufferMutex);

	const ShaderAPICapabilities& caps = m_shaderAPI->GetCaps();
	const int bufferAlignment = maMax(caps.minUniformBufferOffsetAlignment, caps.minStorageBufferOffsetAlignment);
	constexpr int64 maxTransientBufferSize = 512 * 1024;

	TransientBufferCollection& collection = m_transientUniformBuffers;

	// Buffers are switched only when the current one is full. Views handed out earlier stay valid
	// until the ring wraps around, even when their draw is recorded into a command buffer that is
	// submitted after many internal buffer commits.
	if (data && size > 0)
	{
		ASSERT(size <= maxTransientBufferSize);
		const int64 alignedOffset = AlignBufferSize(collection.bufferOffsets[collection.bufferIdx], bufferAlignment);
		if (alignedOffset + size > maxTransientBufferSize)
		{
			collection.bufferIdx = (collection.bufferIdx + 1) % elementsOf(collection.buffers);
			collection.bufferOffsets[collection.bufferIdx] = 0;

			// slices of the switched-out buffer are rewritten on the next visit, the cached
			// offsets are no longer related to their contents
			m_transientSliceDedup.clear();
		}
	}

	const int bufferIndex = collection.bufferIdx;
	IGPUBufferPtr& buffer = collection.buffers[bufferIndex];
	if (!buffer)
		buffer = m_shaderAPI->CreateBuffer(BufferInfo(1, maxTransientBufferSize), BUFFERUSAGE_UNIFORM | BUFFERUSAGE_STORAGE | BUFFERUSAGE_COPY_DST, "TransientUniformBuffer");

	if (data && size > 0)
	{
		// identical contents share one slice: the shaders create the same uniform block for
		// every draw command of a material, which would defeat the bind group cache otherwise.
		// The dedup map is cleared when the ring switches buffers, so every entry refers to a
		// slice of the current pass over the ring, which cannot be overwritten before the switch
		const uint64 contentHash = (mat_debugDedupTransient.GetBool() && size <= 256) ? (HashBytes(HashFNV1aOffset, data, size) ^ (uint64)size) : 0;
		if (contentHash != 0)
		{
			auto it = m_transientSliceDedup.find(contentHash);
			if (!it.atEnd())
				return GPUBufferView(buffer, *it, size);
		}

		if (!m_bufferCmdRecorder)
			m_bufferCmdRecorder = g_renderAPI->CreateCommandRecorder("BufferSubmit");

		const int64 writeOffset = NextBufferOffset(size, collection.bufferOffsets[bufferIndex], maxTransientBufferSize, bufferAlignment);
		m_bufferCmdRecorder->WriteBuffer(buffer, data, size, writeOffset);

		if (contentHash != 0)
			m_transientSliceDedup.insert(contentHash, writeOffset);

		return GPUBufferView(buffer, writeOffset, size);
	}
	return GPUBufferView(buffer, collection.bufferOffsets[bufferIndex]);
}

struct CMaterialSystem::UniformPoolBuffer : public RefCountedObject<UniformPoolBuffer>
{
	static constexpr int BUFFER_SIZE = 64 * 1024;

	int Alloc(int numBlocks)
	{
		// continue from the last slice, so a freed one is not overwritten while it's still used by the recorded commands
		const int totalBlocks = usedBlocks.numBits();
		for (int i = 0, first = nextBlock, numFree = 0; i < totalBlocks + numBlocks; ++i)
		{
			const int block = (nextBlock + i) % totalBlocks;
			if (block == 0)
				numFree = 0;	// slice can't wrap around

			if (usedBlocks[block])
			{
				numFree = 0;
				continue;
			}

			if (numFree++ == 0)
				first = block;

			if (numFree == numBlocks)
			{
				SetUsed(first, numBlocks, true);
				nextBlock = (first + numBlocks) % totalBlocks;
				return first;
			}
		}
		return -1;
	}

	void SetUsed(int firstBlock, int numBlocks, bool used)
	{
		for (int i = 0; i < numBlocks; ++i)
			usedBlocks.set(firstBlock + i, used);
	}

	IGPUBufferPtr	buffer;
	BitArray		usedBlocks{ PP_SL };
	int				nextBlock{ 0 };
};

struct CMaterialSystem::UniformPoolSlice : public PooledBufferView::Slice
{
	~UniformPoolSlice()
	{
		CScopedMutex m(s_uniformPoolMutex);
		poolBuffer->SetUsed(firstBlock, numBlocks, false);
	}

	CRefPtr<UniformPoolBuffer>	poolBuffer;
	int							firstBlock{ 0 };
	int							numBlocks{ 0 };
};

PooledBufferView CMaterialSystem::CreatePooledUniformBuffer(const void* data, int size)
{
	const int blockSize = m_shaderAPI->GetCaps().minUniformBufferOffsetAlignment;
	const int alignedSize = AlignBufferSize(size);

	CRefPtr<UniformPoolSlice> slice = CRefPtr_new(UniformPoolSlice);
	slice->numBlocks = (alignedSize + blockSize - 1) / blockSize;
	ASSERT_MSG(alignedSize <= UniformPoolBuffer::BUFFER_SIZE, "Uniform data size %d is too big", size);

	{
		CScopedMutex m(s_uniformPoolMutex);

		slice->firstBlock = -1;
		for (const CRefPtr<UniformPoolBuffer>& poolBuffer : m_uniformPoolBuffers)
		{
			slice->firstBlock = poolBuffer->Alloc(slice->numBlocks);
			if (slice->firstBlock != -1)
			{
				slice->poolBuffer = poolBuffer;
				break;
			}
		}

		if (!slice->poolBuffer)
		{
			slice->poolBuffer = CRefPtr_new(UniformPoolBuffer);
			slice->poolBuffer->buffer = m_shaderAPI->CreateBuffer(BufferInfo(1, UniformPoolBuffer::BUFFER_SIZE), BUFFERUSAGE_UNIFORM | BUFFERUSAGE_COPY_DST, "UniformPoolBuffer");
			slice->poolBuffer->usedBlocks.resize(UniformPoolBuffer::BUFFER_SIZE / blockSize);
			slice->firstBlock = slice->poolBuffer->Alloc(slice->numBlocks);
			m_uniformPoolBuffers.append(slice->poolBuffer);
		}
	}

	PooledBufferView view;
	view.buffer = slice->poolBuffer->buffer;
	view.offset = static_cast<int64>(slice->firstBlock) * blockSize;
	view.size = alignedSize;
	view.slice.Assign(slice);

	view.buffer->Update(data, alignedSize, view.offset);
	return view;
}

void CMaterialSystem::QueueCommandBuffers(ArrayCRef<IGPUCommandBufferPtr> cmdBuffers)
{
	CScopedMutex m(s_matSystemPendingMutex);
	QueueCommitInternalBuffers();
	for (const IGPUCommandBufferPtr& buffer : cmdBuffers)
		m_pendingCmdBuffers.append(buffer);
}

void CMaterialSystem::QueueCommandBuffer(const IGPUCommandBuffer* cmdBuffer)
{
	CScopedMutex m(s_matSystemPendingMutex);
	QueueCommitInternalBuffers();
	m_pendingCmdBuffers.append(IGPUCommandBufferPtr(const_cast<IGPUCommandBuffer*>(cmdBuffer)));
}

void CMaterialSystem::QueueCommitInternalBuffers()
{
	Array<IGPUCommandBufferPtr>& buffers = m_pendingCmdBuffers;

	for (CDynamicMesh& dynMesh : m_dynamicMeshes)
	{
		IGPUCommandBufferPtr submitBuf = dynMesh.GetSubmitBuffer();
		if (!submitBuf)
			continue;
		buffers.append(submitBuf);
	}

	// transient buffers are written from job threads
	CScopedMutex m(s_matSystemBufferMutex);
	if (m_bufferCmdRecorder)
	{
		buffers.append(m_bufferCmdRecorder->End());
		m_bufferCmdRecorder = nullptr;
		m_cameraChangeId += 8192;
	}
}

void CMaterialSystem::SetupDrawCommand(const RenderDrawCmd& drawCmd, const RenderPassContext& passContext)
{
	if (!drawCmd.batchInfo.material)
		return;

	// as it could be called outside of BeginFrame/EndFrame
	FramePrepareInternal();

	const RenderInstanceInfo& instInfo = drawCmd.instanceInfo;
	const MeshInstanceData& instData = instInfo.instData;

	FixedArray<GPUBufferView, MAX_VERTEXSTREAM> bindVertexBuffers;
	
	uint usedVertexLayoutBits = 0;
	MeshInstanceFormatRef instFormatRef = instInfo.instFormat;
	if (instFormatRef.layout.numElem())
	{
		for (int i = 0; i < instFormatRef.layout.numElem(); ++i)
		{
			GPUBufferView bufferView = instInfo.vertexBuffers[i] ? instInfo.vertexBuffers[i] : ((instFormatRef.layout[i].stepMode == VERTEX_STEPMODE_INSTANCE) ? instData.buffer : GPUBufferView{});

			const bool isInstanceSlot = (instFormatRef.layout[i].stepMode == VERTEX_STEPMODE_INSTANCE);
			if (isInstanceSlot && !bufferView)
			{
				ASSERT_FAIL("instance buffer must be bound for %s, layout %d", instFormatRef.name, i);
				return;
			}

			if (!bufferView)
				continue;

			bindVertexBuffers.append(bufferView);
			usedVertexLayoutBits |= (1 << i);
		}
	}

	// modify used layout flags
	instFormatRef.usedLayoutBits &= usedVertexLayoutBits;

	const RenderDrawBatch& batchInfo = drawCmd.batchInfo;
	if (!SetupMaterialPipeline(drawCmd.batchInfo.material, drawCmd.instanceInfo.uniformBuffers, batchInfo.primTopology, instFormatRef, passContext, instData.instanceProvider))
		return;

	if (instFormatRef.layout.numElem())
	{
		int bufferSlot = 0;
		for (const GPUBufferView& bindBufferView : bindVertexBuffers)
			passContext.recorder->SetVertexBufferView(bufferSlot++, bindBufferView);

		passContext.recorder->SetIndexBufferView(instInfo.indexBuffer, instInfo.indexFormat);
	}

	if (batchInfo.indirectBuffer)
	{
		if (batchInfo.firstIndex < 0)
			passContext.recorder->DrawIndirect(batchInfo.indirectBuffer.buffer, batchInfo.indirectBuffer.offset);
		else
			passContext.recorder->DrawIndexedIndirect(batchInfo.indirectBuffer.buffer, batchInfo.indirectBuffer.offset);
	}
	else
	{
		if (batchInfo.firstIndex < 0 && batchInfo.numIndices == 0)
			passContext.recorder->Draw(batchInfo.numVertices, batchInfo.firstVertex, instData.count, instData.first);
		else
			passContext.recorder->DrawIndexed(batchInfo.numIndices, batchInfo.firstIndex, instData.count, batchInfo.baseVertex, instData.first);
	}
}

void CMaterialSystem::UpdateMaterialProxies(IMaterial* material, IGPUCommandRecorder* commandRecorder, bool force) const
{
	CMaterial* matSysMaterial = static_cast<CMaterial*>(material);
	if (!matSysMaterial)
		return;

	IMatSystemShader* matShader = matSysMaterial->m_shader;
	if (!matShader)
		return;

	// step material proxies
	const uint proxyFrame = m_frame;
	if (matSysMaterial->m_frameBound != proxyFrame)
	{
		// the bound frame is stamped on pause too, it keeps the material from being flushed as unused
		if (m_proxyDeltaTime > 0.0f)
			matSysMaterial->UpdateProxy(m_proxyDeltaTime);
		matSysMaterial->m_frameBound = proxyFrame;
	}

	// update proxy GPU buffers
	if (force || matSysMaterial->m_needUpdateGPUProxies)
		matShader->UpdateProxy(commandRecorder);
	matSysMaterial->m_needUpdateGPUProxies = false;
}

bool CMaterialSystem::SetupMaterialPipeline(IMaterial* material, ArrayCRef<RenderBufferInfo> uniformBuffers, EPrimTopology primTopology, const MeshInstanceFormatRef& meshInstFormat, const RenderPassContext& passContext, IShaderMeshInstanceProvider* meshInstProvider)
{
	const EMaterialLoadingState matState = material->GetState();
	if (matState != MATERIAL_LOAD_OK && matState != MATERIAL_LOAD_ERROR)
	{
		// material was flushed by the release of unused materials (or never queued), load it again
		if (matState == MATERIAL_LOAD_NEED_LOAD)
			QueueLoading(IMaterialPtr(material));
		return false;
	}

	IShaderAPI* renderAPI = m_shaderAPI;

	IMaterialPtr originalMaterial;
	if (passContext.beforeMaterialSetup)
	{
		originalMaterial.Assign(material);
		material = passContext.beforeMaterialSetup(material);

		if(material == originalMaterial)
			originalMaterial = nullptr;
	}

	if (!material)
		return false;

	// force load shader and textures if not already
	material->LoadShaderAndTextures();

	CMaterial* matSysMaterial = static_cast<CMaterial*>(material);
	IMatSystemShader* matShader = matSysMaterial->m_shader;
	if (!matShader)
		return false;

	if (matSysMaterial->m_instanceFormatId != 0)
	{
		ArrayCRef<int> vertexLayoutIds = matShader->GetSupportedVertexLayoutIds();
		if (arrayFindIndex(vertexLayoutIds, meshInstFormat.formatId) == -1)
			return false;
	}

	// step material proxies
	const uint proxyFrame = m_frame;
	if (matSysMaterial->m_frameBound != proxyFrame)
	{
		// the bound frame is stamped on pause too, it keeps the material from being flushed as unused
		if (m_proxyDeltaTime > 0.0f)
			matSysMaterial->UpdateProxy(m_proxyDeltaTime);
		matSysMaterial->m_frameBound = proxyFrame;
	}

	// update proxy GPU buffers
	if (matSysMaterial->m_needUpdateGPUProxies)
		matShader->UpdateProxy(GetTlsProxyCmdRecorder());
	matSysMaterial->m_needUpdateGPUProxies = false;

	const IMatSystemShader::PipelineInputParams pipelineInputParams {
		passContext.recorder->GetRenderTargetFormats(),
		passContext.recorder->GetDepthTargetFormat(),
		meshInstFormat,
		meshInstProvider,
		primTopology,
		CULL_BACK,
		passContext.recorder->GetTargetMultiSamples(),
		0xffffffff, // TODO: msaa
		false, // TODO: msaa
		passContext.recorder->IsDepthReadOnly()
	};

	return matShader->SetupRenderPass(renderAPI, pipelineInputParams, uniformBuffers, passContext, originalMaterial);
}

bool CMaterialSystem::SetupDrawDefaultUP(EPrimTopology primTopology, int vertFVF, const void* verts, int numVerts, const RenderPassContext& passContext)
{
	const CMaterial* material = static_cast<CMaterial*>(GetDefaultMaterial().Ptr());
	IMatSystemShader* matShader = material->m_shader;
	if (!matShader)
		return false;

	// as it could be called outside of BeginFrame/EndFrame
	FramePrepareInternal();

	ASSERT_MSG(passContext.data && passContext.data->type == RENDERPASS_DEFAULT, "RenderPassContext for DrawDefaultUP must always have MatSysDefaultRenderPass");

	ASSERT_MSG(vertFVF & VERTEX_FVF_XYZ, "DrawDefaultUP must have FVF_XYZ in vertex flags");

	CMeshBuilder meshBuilder(GetDynamicMesh());
	meshBuilder.Begin(primTopology);

	const ubyte* vertPtr = reinterpret_cast<const ubyte*>(verts);
	for (int i = 0; i < numVerts; ++i)
	{
		if (vertFVF & VERTEX_FVF_XYZ)
		{
			meshBuilder.Position3fv(*reinterpret_cast<const maVec3*>(vertPtr));
			vertPtr += sizeof(maVec3);
		}
		if (vertFVF & VERTEX_FVF_UVS)
		{
			meshBuilder.TexCoord2fv(*reinterpret_cast<const maVec2*>(vertPtr));
			vertPtr += sizeof(maVec2);
		}
		if (vertFVF & VERTEX_FVF_NORMAL)
		{
			meshBuilder.Normal3fv(*reinterpret_cast<const maVec3*>(vertPtr));
			vertPtr += sizeof(maVec3);
		}
		if (vertFVF & VERTEX_FVF_COLOR_DW)
		{
			meshBuilder.Color4(*reinterpret_cast<const uint*>(vertPtr));
			vertPtr += sizeof(uint);
		}
		if (vertFVF & VERTEX_FVF_COLOR_VEC)
		{
			meshBuilder.Color4(*reinterpret_cast<const maVec4*>(vertPtr));
			vertPtr += sizeof(maVec4);
		}
		meshBuilder.AdvanceVertex();
	}

	RenderDrawCmd drawCmd;
	if (!meshBuilder.End(drawCmd))
		return false;

	const RenderInstanceInfo& instInfo = drawCmd.instanceInfo;
	const MeshInstanceData& instData = instInfo.instData;
	const RenderDrawBatch& meshInfo = drawCmd.batchInfo;

	// material must support correct vertex layout state
	uint usedVertexLayoutBits = 0;
	MeshInstanceFormatRef instFormatRef = instInfo.instFormat;
	if (instFormatRef.layout.numElem())
	{
		for (int i = 0; i < instFormatRef.layout.numElem(); ++i)
		{
			if (instData.buffer && instFormatRef.layout[i].stepMode == VERTEX_STEPMODE_INSTANCE)
			{
				ASSERT_FAIL("DrawDefaultUP does not support instancing yet");
			}
			else
				usedVertexLayoutBits |= instInfo.vertexBuffers[i] ? (1 << i) : 0;
		}
	}

	// modify used layout flags
	instFormatRef.usedLayoutBits &= usedVertexLayoutBits;

	const IMatSystemShader::PipelineInputParams pipelineInputParams {
		passContext.recorder->GetRenderTargetFormats(),
		passContext.recorder->GetDepthTargetFormat(),
		instFormatRef,
		nullptr,
		primTopology,
		CULL_BACK,
		1, // TODO: msaa
		0xffffffff, // TODO: msaa
		false, // TODO: msaa
		passContext.recorder->IsDepthReadOnly()
	};

	IShaderAPI* renderAPI = m_shaderAPI;
	if (!matShader->SetupRenderPass(renderAPI, pipelineInputParams, nullptr, passContext, nullptr))
	{
		return false;
	}

	if (instFormatRef.layout.numElem())
	{
		for (int i = 0; i < instInfo.vertexBuffers.numElem(); ++i)
			passContext.recorder->SetVertexBufferView(i, instInfo.vertexBuffers[i]);
	}

	const MatSysDefaultRenderPass& rendPassInfo = *reinterpret_cast<const MatSysDefaultRenderPass*>(passContext.data);

	if (rendPassInfo.scissorRectangle.leftTop != maIntVec2(-1, -1) && rendPassInfo.scissorRectangle.rightBottom != maIntVec2(-1, -1))
		passContext.recorder->SetScissorRectangle(rendPassInfo.scissorRectangle);

	if (meshInfo.firstIndex < 0 && meshInfo.numIndices == 0)
		passContext.recorder->Draw(meshInfo.numVertices, meshInfo.firstVertex, instData.count, instData.first);
	else
		passContext.recorder->DrawIndexed(meshInfo.numIndices, meshInfo.firstIndex, instData.count, meshInfo.baseVertex, instData.first);

	return true;
}

// use this if you have objects that must be destroyed when device is lost
void CMaterialSystem::AddDestroyLostCallbacks(DEVICE_LOST_RESTORE_CB destroy, DEVICE_LOST_RESTORE_CB restore)
{
	if(destroy)
		m_lostDeviceCb.addUnique(destroy);

	if(restore)
		m_restoreDeviceCb.addUnique(restore);
}

// removes callbacks from list
void CMaterialSystem::RemoveLostRestoreCallbacks(DEVICE_LOST_RESTORE_CB destroy, DEVICE_LOST_RESTORE_CB restore)
{
	m_lostDeviceCb.remove(destroy);
	m_restoreDeviceCb.remove(restore);
}

// prints loaded materials to console
void CMaterialSystem::PrintLoadedMaterials() const
{
	CScopedMutex m(s_matSystemMutex);

	Msg("*** Material list begin ***\n");
	for (auto it = m_loadedMaterials.begin(); !it.atEnd(); ++it)
	{
		CMaterial* material = (CMaterial*)*it;

		MsgInfo("%s - %s (%d refs) %s\n", material->GetShaderName(), material->GetName(), material->Ref_Count(), (material->m_state == MATERIAL_LOAD_NEED_LOAD) ? "(not loaded)" : "");
	}
	Msg("Total loaded materials: %d\n\n", m_loadedMaterials.size());

	Msg("*** Render pipeline list begin ***\n");
	int totalCached = 0;
	int totalShaders = 0;
	int totalBindGroups = 0;
	for (auto it = m_shaderFactoryList.begin(); !it.atEnd(); ++it)
	{
		const MatSysShaderFactory& shaderFactory = *it;
		auto foundPipelineCacheIt = m_renderPipelineCache.find(StringId24(shaderFactory.shaderName));
		if (foundPipelineCacheIt.atEnd())
			continue;
		const MatSysShaderPipelineCache& pipelineCache = *foundPipelineCacheIt;

		Msg("shader %s: %d\n", shaderFactory.shaderName, pipelineCache.pipelines.size());
		totalCached += pipelineCache.pipelines.size();
		for (const MatSysShaderPipelineCache::SharedBindGroup& sharedBindGroup : pipelineCache.sharedBindGroups)
		{
			if(sharedBindGroup.bindGroup)
				totalBindGroups += 1;
		}
		++totalShaders;
	}
	Msg("Total: %d pipelines, %d bind groups from %d shaders\n", totalCached, totalBindGroups, totalShaders);
}

