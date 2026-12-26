//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: MatSystem abstraction of shader
//////////////////////////////////////////////////////////////////////////////////

#pragma once

class IMaterial;
class IMatSystemShader;

class ITexture;
using ITexturePtr = CRefPtr<ITexture>;

enum ETextureFormat : uint16;
enum EPrimTopology : uint8;
enum ECullMode : uint8;

class IGPURenderPassRecorder;
struct MeshInstanceFormatRef;
class IShaderMeshInstanceProvider;
struct RenderBufferInfo;
struct RenderPassContext;

class IGPURenderPipeline;
using IGPURenderPipelinePtr = CRefPtr<IGPURenderPipeline>;

class IGPUBindingLayout;
using IGPUBindingLayoutPtr = CRefPtr<IGPUBindingLayout>;

class IGPUBindGroup;
using IGPUBindGroupPtr = CRefPtr<IGPUBindGroup>;

using OVERRIDE_SHADER_CB = const char* (*)(int instanceFormatId);
using CREATE_SHADER_CB = IMatSystemShader * (*)(IMaterial* material);

enum EBindGroupId : int
{
	// Data is never going to be changed during the life time of the material. 
	//   Used for material parameters and textures.
	BINDGROUP_CONSTANT = 0,

	// Persists across single render pass. 
	//   Use for camera & fog properties, material proxy values.
	BINDGROUP_RENDERPASS = 1,

	// Unique for each draw call. 
	//   Use for something that would be unique for drawn object.
	BINDGROUP_TRANSIENT = 2,

	// GPU Instances buffer bind group
	BINDGROUP_INSTANCES = 3,

	BINDGROUP_COUNT
};

// Per-shader-class data owned by the material system.
// Shader instances never keep references into it beyond a single call: pending pipelines are
// shared through futures and shaders poll them, so material can be freed at any time.
struct MatSysShaderPipelineCache
{
	struct Pipeline
	{
		Future<IGPURenderPipelinePtr>	future;		// valid while pipeline is created asynchronously
		IGPUBindingLayoutPtr			layout;
		IGPURenderPipelinePtr			pipeline;
	};
	using PipelineMap = Map<uint, Pipeline>;

	// bind group shared between all materials of the shader class (e.g. render pass data)
	struct SharedBindGroup
	{
		IGPUBindGroupPtr				bindGroup;
		uint							version{ COM_UINT_MAX };
	};

	PipelineMap						pipelines{ PP_SL };
	SharedBindGroup					sharedBindGroups[BINDGROUP_COUNT];
	Threading::CEqReadWriteLock		rwLock;
	int								users{ 0 };	// shader objects using the cache; unused caches are dropped by ApplyDeferredChanges
};

class IShaderMeshInstanceProvider
{
public:
	virtual void	FillBindGroupLayoutDesc(BindGroupLayoutDesc& bindGroupLayout) const = 0;
	virtual void	GetInstancesBindGroup(int bindGroupIdx, IGPUBindingLayout* pipelineLayout, IGPUBindGroupPtr& outBindGroup, uint& lastUpdateToken) const = 0;
};

class IMatSystemShader
{
public:
	struct PipelineInputParams;

	virtual ~IMatSystemShader() = default;

	virtual void				Init(IShaderAPI* renderAPI) = 0;
	virtual void				Unload() = 0;

	virtual bool				IsInitialized() const = 0;
	virtual ArrayCRef<int>		GetSupportedVertexLayoutIds() const = 0;

	virtual void				InitResources(IShaderAPI* renderAPI) = 0;
	virtual void				InitShader(IShaderAPI* renderAPI) = 0;

	virtual const char*			GetName() const = 0;
	virtual int					GetNameHash() const = 0;

	virtual int					GetFlags() const = 0;
	virtual uint				GetPipelineKey() const { return GetNameHash(); }

	virtual const ITexturePtr&	GetBaseTexture(int stage = 0) const = 0;
	virtual const ITexturePtr&	GetBumpTexture(int stage = 0) const = 0;

	virtual bool				SetupRenderPass(IShaderAPI* renderAPI, const PipelineInputParams& pipelineParams, ArrayCRef<RenderBufferInfo> uniformBuffers, const RenderPassContext& passContext, IMaterial* originalMaterial) = 0;
	virtual void				UpdateProxy(IGPUCommandRecorder* cmdRecorder) const = 0;

	struct PipelineInputParams
	{
		ArrayCRef<ETextureFormat>			colorTargetFormat;
		ETextureFormat						depthTargetFormat;
		const MeshInstanceFormatRef&		meshInstFormat;
		const IShaderMeshInstanceProvider*	meshInstProvider{ nullptr };
		EPrimTopology						primitiveTopology{ (EPrimTopology)0 };
		ECullMode							cullMode{ (ECullMode)0 };

		int									multiSampleCount{ 1 };
		uint32								multiSampleMask{ 0xffffffff };
		bool								multiSampleAlphaToCoverage{ false };

		bool								depthReadOnly{ false };
		bool								skipFragmentPipeline{ false };
	};
};

struct MatSysShaderFactory;
using MatSysShaderFactoryList = Array<MatSysShaderFactory>;

struct MatSysShaderFactory
{
	static MatSysShaderFactoryList&	Get();

	ArrayCRef<int>		vertexLayoutIds{ nullptr };
	CREATE_SHADER_CB	func{ nullptr };
	const char*			shaderName{ nullptr };
};

#define SHADER_VERTEX_ID(name)	StringIdConst24(#name)

#define DECLARE_INTERNAL_SHADERS() \
	MatSysShaderFactoryList& MatSysShaderFactory::Get() { \
		static MatSysShaderFactoryList s_shaderFactoryList(PP_SL); return s_shaderFactoryList; \
	}

#define REGISTER_INTERNAL_SHADERS()	\
	for(const MatSysShaderFactory& factory : MatSysShaderFactory::Get())	\
		g_matSystem->RegisterShader( factory );

#define DEFINE_SHADER(stringName, className) \
	static IMatSystemShader* C##className##Factory(IMaterial* material) { \
		IMatSystemShader* pShader = static_cast< IMatSystemShader * >(new className(material)); \
		return pShader;	\
	} \
	class C_ShaderClassFactoryFoo {	\
	public: \
		C_ShaderClassFactoryFoo() { \
			MatSysShaderFactory& factory = MatSysShaderFactory::Get().append(); \
			factory.vertexLayoutIds = GetSupportedVertexLayoutIds(); \
			factory.func = &C##className##Factory; \
			factory.shaderName = stringName; \
		} \
	}; \
	static C_ShaderClassFactoryFoo g_CShaderClassFactoryFoo;

#define DEFINE_SHADER_NOFACTORY( Name ) \
	class C_Shader ## Name ## FactoryFoo {	\
	public: \
		C_Shader ## Name ## FactoryFoo() { \
			MatSysShaderFactory& factory = MatSysShaderFactory::Get().append(); \
			factory.func = nullptr; \
			factory.shaderName = #Name; \
		} \
	}; \
	static C_Shader ## Name ## FactoryFoo g_CShader ## Name ## FactoryFoo;
