//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2021
//////////////////////////////////////////////////////////////////////////////////
// Description: Full screen anti-aliasing (FXAA, SMAA 1x)
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "materialsystem1/IMaterialVar.h"

class ConVar;
class IGPURenderPassRecorder;
class IGPUComputePipeline;
class IGPURenderPipeline;
class IGPUBuffer;
using IGPUComputePipelinePtr = CRefPtr<IGPUComputePipeline>;
using IGPURenderPipelinePtr = CRefPtr<IGPURenderPipeline>;
using IGPUBufferPtr = CRefPtr<IGPUBuffer>;

enum EEdgeAAMode : int
{
	EDGEAA_NONE = 0,
	EDGEAA_FXAA,
	EDGEAA_SMAA,
};

class CRenderFullScreenEdgeAA
{
public:
	// the resources of several instances need different names
	CRenderFullScreenEdgeAA(const char* nameSuffix = "") : m_nameSuffix(nameSuffix) {}

	bool			Init(EEdgeAAMode mode);
	void			Shutdown();

	// re-creates resources for the new mode if initialized
	void			SetMode(EEdgeAAMode mode);
	bool			IsEnabled() const;

	// source is the back buffer by default. It can be the target of Render
	void			PreRender(IGPUCommandRecorder* cmdRecorder, ITexture* source = nullptr);
	void			Render(IGPURenderPassRecorder* rendPassRecorder);

	// PreRender and Render of the scene before it is stretched to the back buffer.
	// The host skips its own pass in this frame
	void			RenderScene(IGPUCommandRecorder* cmdRecorder, ITexture* scene);
	bool			TakeSceneRendered();

protected:
	EEdgeAAMode		GetMode() const;

	maIntVec2		CopySource(IGPUCommandRecorder* cmdRecorder, ITexture* source);

	void			PreRenderFXAA(IGPUCommandRecorder* cmdRecorder, ITexture* source);
	void			RenderFXAA(IGPURenderPassRecorder* rendPassRecorder);

	bool			InitSMAA(const maIntVec2& screenSize);
	void			PreRenderSMAA(IGPUCommandRecorder* cmdRecorder, ITexture* source);
	void			RenderSMAA(IGPURenderPassRecorder* rendPassRecorder);

	const char*				m_nameSuffix;
	EEdgeAAMode				m_mode{ EDGEAA_NONE };
	bool					m_initialized{ false };
	bool					m_sceneRendered{ false };

	IMaterialPtr			m_edgeAAMat;
	MatVec4Proxy			m_edgeAASettings;
	ITexturePtr				m_lumaFramebuffer;
	IGPUComputePipelinePtr	m_edgeAALumaPipeline;

	// SMAA 1x
	ITexturePtr				m_smaaEdgesTarget;
	ITexturePtr				m_smaaBlendTarget;
	ITexturePtr				m_smaaAreaTex;
	ITexturePtr				m_smaaSearchTex;
	IGPUBufferPtr			m_smaaParamsBuffer;
	IGPURenderPipelinePtr	m_smaaEdgesPipeline;
	IGPURenderPipelinePtr	m_smaaWeightsPipeline;
	IGPURenderPipelinePtr	m_smaaBlendPipeline;
	ETextureFormat			m_smaaBlendTargetFormat{ FORMAT_NONE };
};

// the one of the host, its mode is r_aa
extern CStaticAutoPtr<CRenderFullScreenEdgeAA> g_fullScreenEdgeAA;
