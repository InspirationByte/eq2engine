//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium material
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "materialsystem1/IMaterial.h"

class IMaterialProxy;
class IShaderAPI;
struct KVSection;

class CMaterial : public IMaterial
{
public:
	friend class			CBaseShader;
	friend class			CMaterialSystem;
	friend class			CEqMatSystemThreadedLoader;

	// constructor, destructor
	CMaterial(const char* materialName, int instanceFormatId, bool loadFromDisk);
	~CMaterial();

	void					Ref_DeleteObject();

	const char*				GetName() const { return m_name.GetData(); }
	const char*				GetShaderName() const;
	CTextureAtlas*			GetAtlas() const { return m_atlas; }

	EMaterialLoadingState	GetState() const {return (EMaterialLoadingState)m_state;}
	bool					IsError() const {return (m_state == MATERIAL_LOAD_ERROR);}
	int						GetFlags() const;
	uint					GetPipelineKey() const;

	uint					GetLastBoundFrameId() const { return m_frameBound; }

// init + shutdown

	// initializes material from file
	void					Init(IShaderAPI* renderAPI);
	
	// initializes material from keyvalues
	void					Init(IShaderAPI* renderAPI, const KVSection* shaderRoot);

	void					Cleanup(bool dropVars = true, bool dropShader = true);

	// drops the shader but keeps vars and proxies; material is loaded again on next use.
	// Returns the detached shader, its GPU resources are freed when it is deleted (on any thread)
	IMatSystemShader*		Flush();

	bool					LoadShaderAndTextures();
	void					WaitForLoading() const;

	// waits until Init is done by the thread that requested the material first, there are no vars, flags and shader before that
	void					WaitForInit() const;

// material var operations
	MatVarProxyUnk			FindMaterialVar(const char* pszVarName) const;
	MatVarProxyUnk			GetMaterialVar(const char* pszVarName, const char* defaultValue);
	const MaterialVarBlock&	GetMaterialVars() const { return m_vars; }

// render-time operations
	void					UpdateProxy(float fDt);
	const ITexturePtr&		GetBaseTexture(int stage = 0);

	const MatStoragePtr&	GetStorage(int id) const;
	void					SetStorage(int id, const MatStoragePtr& ptr);
private:

	void					InitVars(const KVSection* kvs, const char* renderAPIName);
	MatVarData&				VarAt(int idx) const;

	void					InitShader(IShaderAPI* renderAPI);
	void					InitMaterialVars(const KVSection* kvs, const char* prefix = nullptr);
	void					InitMaterialProxy(const KVSection* kvs);

protected:
	bool					DoLoadShaderAndTextures();
	void					OnVarUpdated();
	static void 			OnMatVarChanged(int varIdx, void* userData);

	EqString				m_name;
	EqString				m_shaderName;

	// TODO: multiple shaders using same material
	// for compatibility between vertex formats using same material
	IMatSystemShader*		m_shader{ nullptr };
	MaterialVarBlock		m_vars;
	Array<IMaterialProxy*>	m_proxies{ PP_SL };
	Map<int, MatStoragePtr>	m_storage{ PP_SL };

	CTextureAtlas*			m_atlas{ nullptr };

	volatile int			m_state{ MATERIAL_LOAD_ERROR };	// FIXME: may be interlocked?
	volatile int			m_isInitialized{ 0 };
	uint					m_frameBound{ 0 };
	int						m_instanceFormatId{ 0 };
	int						m_nameHash{ 0 };
	bool					m_loadFromDisk{ false };
	bool					m_needUpdateGPUProxies{ true };
};