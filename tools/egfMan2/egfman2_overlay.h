//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - colored lines and triangles drawn over the model
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/MeshBuilder.h"

// dynamic mesh draws of one primitive type, split before the dynamic mesh is full
class CEGFManOverlay
{
public:
	static constexpr int BATCH_VERTICES = 30000;		// vertices of one dynamic mesh draw (it holds 32767)

	CEGFManOverlay(IGPURenderPassRecorder* recorder, EPrimTopology topology, int primitiveVertices, bool depthTest)
		: m_meshBuilder(g_matSystem->GetDynamicMesh())
		, m_topology(topology)
		, m_primitiveVertices(primitiveVertices)
		, m_recorder(recorder)
	{
		m_drawCmd.SetMaterial(g_matSystem->GetDefaultMaterial());
		m_renderPass.blendMode = depthTest ? SHADER_BLEND_NONE : SHADER_BLEND_TRANSLUCENT;
		m_renderPass.depthTest = depthTest;
		m_renderPass.depthWrite = depthTest;
		m_meshBuilder.Begin(m_topology);
	}

	// translucent triangles behind the drawn model are hidden, they do not hide each other
	void SetTranslucent()
	{
		m_renderPass.blendMode = SHADER_BLEND_TRANSLUCENT;
		m_renderPass.cullMode = CULL_NONE;
		m_renderPass.depthWrite = false;
	}

	// only the edges of the triangles
	void SetWireframe()
	{
		m_renderPass.wireframe = true;
	}

	~CEGFManOverlay()
	{
		Flush(false);
	}

	void Vertex(const maVec3& position, const ColorRGBA& color)
	{
		m_meshBuilder.Color4fv(color);
		m_meshBuilder.Position3fv(position);
		m_meshBuilder.AdvanceVertex();

		if (++m_vertexCount >= BATCH_VERTICES && m_vertexCount % m_primitiveVertices == 0)
			Flush(true);
	}

private:
	void Flush(bool restart)
	{
		if (m_vertexCount && m_meshBuilder.End(m_drawCmd))
			g_matSystem->SetupDrawCommand(m_drawCmd, RenderPassContext(m_recorder, &m_renderPass));
		else
			m_meshBuilder.End();

		m_vertexCount = 0;
		if (restart)
			m_meshBuilder.Begin(m_topology);
	}

	CMeshBuilder			m_meshBuilder;
	RenderDrawCmd			m_drawCmd;
	MatSysDefaultRenderPass	m_renderPass;
	EPrimTopology			m_topology;
	int						m_primitiveVertices;
	int						m_vertexCount{ 0 };
	IGPURenderPassRecorder*	m_recorder;
};
