//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Debug text drawer system
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ConVar.h"
#include "math/Utility.h"
#include "math/Rectangle.h"
#include "utils/KeyValues.h"
#include "DebugOverlay.h"

#include "font/IFontCache.h"

#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/MeshBuilder.h"

DECLARE_CVAR(r_debugDrawFrameStats, "0", nullptr, CV_ARCHIVE);
DECLARE_CVAR(r_debugDrawGraphs, "0", nullptr, CV_ARCHIVE);
DECLARE_CVAR(r_debugShowTextureScale, "1.0", nullptr, CV_ARCHIVE);

static constexpr const int DRAW_MAX_VERTS = 8192;

static constexpr const int BOXES_DRAW_SUBDIV = 4096 / 16;
static constexpr const int LINES_DRAW_SUBDIV = 2048;
static constexpr const int THICK_LINES_DRAW_SUBDIV = DRAW_MAX_VERTS / 4;	// a thick line is a quad of 4 vertices
static constexpr const int FILLED_SPHERE_SIDES = 12;
static constexpr const int FILLED_SPHERES_DRAW_SUBDIV = DRAW_MAX_VERTS / (FILLED_SPHERE_SIDES * (FILLED_SPHERE_SIDES - 1) * 6 + FILLED_SPHERE_SIDES * 3);
static constexpr const int POLYS_DRAW_SUBDIV = 256;
static constexpr const int POINT_SIDES = 16;
static constexpr const int POINT_RINGS = 4;
static constexpr const int POINT_INDICES = POINT_SIDES * (3 + (POINT_RINGS - 1) * 6);
static constexpr const int POINTS_DRAW_SUBDIV = 32766 / POINT_INDICES;	// by the size of a dynamic mesh
static constexpr const int GRAPH_MAX_VALUES = 400;

// lines with a width up to this value are drawn as regular lines
static constexpr const float THICK_LINE_MIN_WIDTH = 1.0f;

static constexpr const int MAX_MINICON_MESSAGES = 32;

static CDebugOverlay g_DebugOverlays;
IDebugOverlay* debugoverlay = (IDebugOverlay*)&g_DebugOverlays;

#ifdef ENABLE_DEBUG_DRAWING_PROFILE
static Threading::CEqMutex	s_debugOverlayMutex;

void CDebugOverlay::OnShowTextureChanged(ConVar* pVar,char const* pszOldValue)
{
	if (!g_renderAPI)
		return;

	g_DebugOverlays.m_dbgTexture = g_renderAPI->FindTexture( pVar->GetString() );
}

DECLARE_CVAR_CHANGE(r_debugShowTexture, "", &CDebugOverlay::OnShowTextureChanged, "input texture name to show texture. To hide view input anything else.", CV_CHEAT);

static void GUIDrawWindow(const maRect &rect, const maColor& color1, IGPURenderPassRecorder* rendPassRecorder)
{
	maColor color2(0.2f,0.2f,0.2f,0.8f);

	const maVec2 r0[] = { MAKE_QUAD(rect.leftTop.x, rect.leftTop.y,rect.leftTop.x, rect.rightBottom.y, -0.5f) };
	const maVec2 r1[] = { MAKE_QUAD(rect.rightBottom.x, rect.leftTop.y,rect.rightBottom.x, rect.rightBottom.y, -0.5f) };
	const maVec2 r2[] = { MAKE_QUAD(rect.leftTop.x, rect.rightBottom.y,rect.rightBottom.x, rect.rightBottom.y, -0.5f) };
	const maVec2 r3[] = { MAKE_QUAD(rect.leftTop.x, rect.leftTop.y,rect.rightBottom.x, rect.leftTop.y, -0.5f) };

	// draw all rectangles with just single draw call
	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(g_matSystem->GetDefaultMaterial());

	MatSysDefaultRenderPass defaultRenderPass;
	defaultRenderPass.blendMode = SHADER_BLEND_TRANSLUCENT;
	defaultRenderPass.depthTest = false;
	defaultRenderPass.depthWrite = false;

	meshBuilder.Begin(PRIM_TRIANGLE_STRIP);
		// put main rectangle
		meshBuilder.Color4fv(color1);
		meshBuilder.Quad2(rect.GetLeftBottom(), rect.GetRightBottom(), rect.GetLeftTop(), rect.GetRightTop());

		// put borders
		meshBuilder.Color4fv(color2);
		meshBuilder.Quad2(r0[0], r0[1], r0[2], r0[3]);
		meshBuilder.Quad2(r1[0], r1[1], r1[2], r1[3]);
		meshBuilder.Quad2(r2[0], r2[1], r2[2], r2[3]);
		meshBuilder.Quad2(r3[0], r3[1], r3[2], r3[3]);
	if(meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(rendPassRecorder, &defaultRenderPass));
}
#endif // ENABLE_DEBUG_DRAWING_PROFILE

void CDebugOverlay::Init(bool hidden)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	if (!hidden)
	{
		r_debugDrawFrameStats.SetBool(true);
		r_debugDrawGraphs.SetBool(true);
	}
#endif // ENABLE_DEBUG_DRAWING_PROFILE

	m_debugFont = g_fontCache->GetFont("debug", 0);
	m_debugFont2 = g_fontCache->GetFont("default", 0);
}

void CDebugOverlay::Shutdown()
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	m_dbgTexture = nullptr;
	m_debugMaterial = nullptr;
	Clear();
#endif // ENABLE_DEBUG_DRAWING_PROFILE
}

void CDebugOverlay::Text(const maColor& color, char const *fmt,...)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	if(!r_debugDrawFrameStats.GetBool())
		return;

	Threading::CScopedMutex m(s_debugOverlayMutex);

	DebugTextNode_t& textNode = m_TextArray.append();
	textNode.color = color.pack();

	va_list		argptr;
	va_start (argptr,fmt);
	textNode.text = EqString::FormatV(fmt, argptr);
	va_end (argptr);
#endif // ENABLE_DEBUG_DRAWING_PROFILE
}

void CDebugOverlay::TextFadeOut(int position, const maColor& color, float fFadeTime, char const* fmt, ...)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	if (position == 1)
	{
		if (!r_debugDrawFrameStats.GetBool())
			return;
	}

	Threading::CScopedMutex m(s_debugOverlayMutex);

	DebugFadingTextNode_t textNode;
	textNode.color = color.pack();
	textNode.lifetime = fFadeTime;
	textNode.initialLifetime = fFadeTime;

	va_list		argptr;
	va_start(argptr, fmt);
	textNode.text = EqString::FormatV(fmt, argptr);
	va_end(argptr);
	if (position == 0)
	{
		m_LeftTextFadeArray.append(std::move(textNode));

		if (m_LeftTextFadeArray.getCount() > MAX_MINICON_MESSAGES)
			m_LeftTextFadeArray.popFront();
	}
	else
		m_RightTextFadeArray.append(std::move(textNode));
#endif // ENABLE_DEBUG_DRAWING_PROFILE
}

void CDebugOverlay::Add(DDText3D& prim)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	if (prim.nameHash != 0)
		m_newNames.insert(prim.nameHash, m_frameId);
	prim.frameindex = m_frameId;
	m_Text3DArray.append(prim);
#endif
}

void CDebugOverlay::Add(DDLine& prim)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	if (prim.nameHash != 0)
		m_newNames.insert(prim.nameHash, m_frameId);
	prim.frameindex = m_frameId;
	m_LineList.append(prim);
#endif
}

void CDebugOverlay::Add(DDBox& prim)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	if (prim.nameHash != 0)
		m_newNames.insert(prim.nameHash, m_frameId);
	prim.frameindex = m_frameId;
	m_BoxList.append(prim);
#endif
}

void CDebugOverlay::Add(DDCylinder& prim)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	if (prim.nameHash != 0)
		m_newNames.insert(prim.nameHash, m_frameId);
	prim.frameindex = m_frameId;
	m_CylinderList.append(prim);
#endif
}

void CDebugOverlay::Add(DDOrientedBox& prim)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	if (prim.nameHash != 0)
		m_newNames.insert(prim.nameHash, m_frameId);
	prim.frameindex = m_frameId;
	m_OrientedBoxList.append(prim);
#endif
}

void CDebugOverlay::Add(DDSphere& prim)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	if (prim.nameHash != 0)
		m_newNames.insert(prim.nameHash, m_frameId);
	prim.frameindex = m_frameId;
	m_SphereList.append(prim);
#endif
}

void CDebugOverlay::Add(DDPoly& prim)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	if (prim.nameHash != 0)
		m_newNames.insert(prim.nameHash, m_frameId);
	prim.frameindex = m_frameId;
	m_polygons.append(prim);
#endif
}

void CDebugOverlay::Add(DDVolume& prim)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	if (prim.nameHash != 0)
		m_newNames.insert(prim.nameHash, m_frameId);
	prim.frameindex = m_frameId;
	m_volumes.append(prim);
#endif
}

void CDebugOverlay::Add(DDPoint& prim)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	if (prim.nameHash != 0)
		m_newNames.insert(prim.nameHash, m_frameId);
	prim.frameindex = m_frameId;
	m_points.append(prim);
#endif
}

void CDebugOverlay::Draw2DFunc(const OnDebugDrawFn& func, float fTime, int hashId)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);

	DebugDrawFunc_t fn(PP_SL);
	fn.func = func;
	fn.lifetime = fTime;

	fn.frameindex = m_frameId;
	fn.nameHash = hashId;

	if (hashId != 0)
		m_newNames.insert(hashId, m_frameId);

	m_draw2DFuncs.appendEmplace(fn);
#endif // ENABLE_DEBUG_DRAWING_PROFILE
}

void CDebugOverlay::Draw3DFunc(const OnDebugDrawFn& func, float fTime, int hashId)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);

	DebugDrawFunc_t fn(PP_SL);
	fn.func = func;
	fn.lifetime = fTime;

	fn.frameindex = m_frameId;
	fn.nameHash = hashId;

	if (hashId != 0)
		m_newNames.insert(hashId, m_frameId);

	m_draw3DFuncs.append(fn);
#endif // ENABLE_DEBUG_DRAWING_PROFILE
}

#ifdef ENABLE_DEBUG_DRAWING_PROFILE

// a 3D drawing pass of the debug overlay: the visible parts of the primitives,
// or the occluded parts of the primitives with DDEffect::occluded
struct DbgDrawPass
{
	IGPURenderPassRecorder*	recorder{ nullptr };
	IMaterial*				material{ nullptr };
	const maVolume&			frustum;
	float					frameTime{ 0.0f };	// zero in the occluded pass, the lifetime is spent once a frame
	bool					occluded{ false };
};

static MatSysDefaultRenderPass DbgRenderPassData(const DbgDrawPass& pass, ECullMode cullMode = CULL_NONE)
{
	MatSysDefaultRenderPass renderPass;
	renderPass.blendMode = SHADER_BLEND_TRANSLUCENT;
	renderPass.cullMode = cullMode;
	renderPass.depthTest = true;
	renderPass.depthWrite = false;
	if (pass.occluded)
		renderPass.depthFunc = COMPFUNC_LESS;	// behind the scene geometry, the depth is reversed
	return renderPass;
}

// sets up the effect of the next vertices for the DebugDraw shader (source_DebugDraw.fx),
// false when the primitive is not drawn in this pass
static bool DbgSetupEffect(CMeshBuilder& meshBuilder, const DbgDrawPass& pass, const DDEffect& effect, bool lit = false)
{
	if (pass.occluded && !effect.occluded)
		return false;

	// the pattern and its whole pixel size are exact in half
	const EDbgPattern pattern = pass.occluded ? effect.occludedPattern : effect.pattern;
	const float patternSize = maClamp(maRound(effect.patternSize), 1.0f, 255.0f);
	meshBuilder.TexCoord2f(pattern * 256.0f + patternSize, effect.gapAlpha);
	meshBuilder.Normal4fv(maVec4(0.0f, 0.0f, 0.0f, lit ? 1.0f : 0.0f));
	return true;
}

// a line end vertex, the shader clips the line by the camera, expands it by the width and draws the dashes;
// side is the quad side of a thick line, the dash sign tells the start from the end
static void DbgLineVertex(CMeshBuilder& meshBuilder, const DDLine& line, bool atStart, float side)
{
	const maVec3& position = atStart ? line.start : line.end;
	const maVec3& other = atStart ? line.end : line.start;

	meshBuilder.Color4(maColor(atStart ? line.color1 : line.color2));
	meshBuilder.Normal4fv(maVec4(other - position, atStart ? line.dash : -line.dash));
	meshBuilder.Position4fv(maVec4(position, line.width * side));
}

// a regular line
static void DrawThinLine(CMeshBuilder& meshBuilder, const DDLine& line)
{
	DbgLineVertex(meshBuilder, line, true, 0.0f);
	meshBuilder.AdvanceVertex();

	DbgLineVertex(meshBuilder, line, false, 0.0f);
	meshBuilder.AdvanceVertex();
}

// a quad expanded across the line in screen space by the shader, so the width stays in pixels
static void DrawThickLine(CMeshBuilder& meshBuilder, const DDLine& line)
{
	// the side is from the direction to the other end, so it is mirrored at the end
	DbgLineVertex(meshBuilder, line, true, -1.0f);
	const int firstVert = meshBuilder.AdvanceVertex();

	DbgLineVertex(meshBuilder, line, true, 1.0f);
	meshBuilder.AdvanceVertex();

	DbgLineVertex(meshBuilder, line, false, 1.0f);
	meshBuilder.AdvanceVertex();

	DbgLineVertex(meshBuilder, line, false, -1.0f);
	meshBuilder.AdvanceVertex();

	// two triangles, same vertex order as Quad3
	static const int quadIndices[] = { 0, 1, 2, 2, 1, 3 };
	for (int idx : quadIndices)
		meshBuilder.AdvanceVertexIndex(firstVert + idx);
}

static void DrawLineArray(ArrayRef<DDLine> lines, const DbgDrawPass& pass)
{
	if(!lines.numElem())
		return;

	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(pass.material);

	MatSysDefaultRenderPass defaultRenderPass = DbgRenderPassData(pass);

	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	meshBuilder.Begin(PRIM_LINES);
		for(DDLine& line : lines)
		{
			line.lifetime -= pass.frameTime;
			if (line.width > THICK_LINE_MIN_WIDTH)
				continue;

			if (!pass.frustum.IsBoxInside(line.start, line.end))
				continue;

			if (!DbgSetupEffect(meshBuilder, pass, line.effect))
				continue;

			DrawThinLine(meshBuilder, line);
		}

	if(meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));

	// thick lines are drawn as screen-facing quads
	meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	meshBuilder.Begin(PRIM_TRIANGLES);

	int thickLinesDrawn = 0;
	for (DDLine& line : lines)
	{
		if (line.width <= THICK_LINE_MIN_WIDTH)
			continue;

		if (!pass.frustum.IsBoxInside(line.start, line.end))
			continue;

		if (thickLinesDrawn > 0 && (thickLinesDrawn % THICK_LINES_DRAW_SUBDIV) == 0)
		{
			if (meshBuilder.End(drawCmd))
				g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));

			// start with new mesh
			meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
			meshBuilder.Begin(PRIM_TRIANGLES);
		}

		if (!DbgSetupEffect(meshBuilder, pass, line.effect))
			continue;

		DrawThickLine(meshBuilder, line);
		++thickLinesDrawn;
	}

	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));
}

static void DrawBoxWire(CMeshBuilder& meshBuilder, const maVec3& position, const maVec3& mins, const maVec3& maxs, const maColor& color, const maQuat& orientation)
{
	const maVec3 verts[] = {
		maVec3(mins.x, maxs.y, mins.z),
		maVec3(mins.x, maxs.y, maxs.z),
		maVec3(maxs.x, maxs.y, maxs.z),
		maVec3(maxs.x, maxs.y, mins.z),
		maVec3(maxs.x, mins.y, mins.z),
		maVec3(maxs.x, mins.y, maxs.z),
		maVec3(mins.x, mins.y, maxs.z),
		maVec3(mins.x, mins.y, mins.z),
	};

	static const int boxWireIdxs[] = {
		0, 1,
		2, 3,
		4, 5,
		6, 7,
		6, 1,
		5, 2,
		7, 0,
		4, 3,
		0, 3,
		1, 2,
		7, 4,
		6, 5
	};

	meshBuilder.Color4(color);

	int firstVert = -1;
	for (const maVec3& v : verts)
	{
		meshBuilder.Position3fv(position + maRotateVector(v, orientation));
		const int vIdx = meshBuilder.AdvanceVertex();
		if (firstVert < 0)
			firstVert = vIdx;
	}

	for (int idx : boxWireIdxs)
		meshBuilder.AdvanceVertexIndex(firstVert + idx);
}

// use PRIM_TRIANGLES
static void DrawBoxFilled(CMeshBuilder& meshBuilder, const maVec3& position, const maVec3& mins, const maVec3& maxs, const maColor& color, const maQuat& orientation)
{
	const maVec3 verts[] = {
		maVec3(mins.x, maxs.y, mins.z),
		maVec3(mins.x, maxs.y, maxs.z),
		maVec3(maxs.x, maxs.y, maxs.z),
		maVec3(maxs.x, maxs.y, mins.z),
		maVec3(maxs.x, mins.y, mins.z),
		maVec3(maxs.x, mins.y, maxs.z),
		maVec3(mins.x, mins.y, maxs.z),
		maVec3(mins.x, mins.y, mins.z),
	};

	static const int boxTriIndices[] = {
		// Top face
		1, 2, 0,
		0, 2, 3,
		// Front face
		0, 3, 7,
		7, 3, 4,
		// Right face
		7, 4, 6,
		6, 4, 5,
		// Back face
		4, 3, 5,
		5, 3, 2,
		// Left face
		5, 2, 6,
		6, 2, 1,
		// Bottom face
		6, 1, 7,
		7, 1, 0
	};

	meshBuilder.Color4(color);

	int firstVert = -1;
	for (const maVec3& v : verts)
	{
		meshBuilder.Position3fv(position + maRotateVector(v, orientation));
		const int vIdx = meshBuilder.AdvanceVertex();
		if (firstVert < 0)
			firstVert = vIdx;
	}

	for (int idx : boxTriIndices)
		meshBuilder.AdvanceVertexIndex(firstVert + idx);
}

static void DrawOrientedBoxArray(ArrayRef<DDOrientedBox> boxes, const DbgDrawPass& pass)
{
	if (!boxes.numElem())
		return;

	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(pass.material);

	MatSysDefaultRenderPass defaultRenderPass = DbgRenderPassData(pass);

	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	{
		meshBuilder.Begin(PRIM_LINES);

		for (int i = 0; i < boxes.numElem(); i++)
		{
			DDOrientedBox& node = boxes[i];
			if (node.fill)
				continue;

			node.lifetime -= pass.frameTime;

			if (!pass.frustum.IsBoxInside(node.position + node.mins, node.position + node.maxs, 1.0f))
				continue;

			if (i > 0 && (i % BOXES_DRAW_SUBDIV) == 0)
			{
				if (meshBuilder.End(drawCmd))
					g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));

				// start with new mesh
				meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
				meshBuilder.Begin(PRIM_LINES);
			}

			if (!DbgSetupEffect(meshBuilder, pass, node.effect))
				continue;

			DrawBoxWire(meshBuilder, node.position, node.mins, node.maxs, node.color, node.rotation);
		}

		if (meshBuilder.End(drawCmd))
			g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));
	}

	meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	{
		meshBuilder.Begin(PRIM_TRIANGLES);

		for (int i = 0; i < boxes.numElem(); i++)
		{
			DDOrientedBox& node = boxes[i];
			if (!node.fill)
				continue;

			node.lifetime -= pass.frameTime;

			if (!pass.frustum.IsBoxInside(node.position + node.mins, node.position + node.maxs, 1.0f))
				continue;

			if (!DbgSetupEffect(meshBuilder, pass, node.effect, node.lit))
				continue;

			DrawBoxFilled(meshBuilder, node.position, node.mins, node.maxs, node.color, node.rotation);
		}

		if (meshBuilder.End(drawCmd))
			g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));
	}
}

static void DrawBoxArray(ArrayRef<DDBox> boxes, const DbgDrawPass& pass)
{
	if(!boxes.numElem())
		return;

	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(pass.material);

	MatSysDefaultRenderPass defaultRenderPass = DbgRenderPassData(pass);

	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	{
		meshBuilder.Begin(PRIM_LINES);

		for (int i = 0; i < boxes.numElem(); i++)
		{
			DDBox& node = boxes[i];
			if (node.fill)
				continue;

			node.lifetime -= pass.frameTime;

			if (!pass.frustum.IsBoxInside(node.mins, node.maxs, 1.0f))
				continue;

			if (i > 0 && (i % BOXES_DRAW_SUBDIV) == 0)
			{
				if (meshBuilder.End(drawCmd))
					g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));

				// start with new mesh
				meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
				meshBuilder.Begin(PRIM_LINES);
			}

			if (!DbgSetupEffect(meshBuilder, pass, node.effect))
				continue;

			DrawBoxWire(meshBuilder, vec3_zero, node.mins, node.maxs, node.color, qidentity);
		}

		if (meshBuilder.End(drawCmd))
			g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));
	}

	meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	{
		meshBuilder.Begin(PRIM_TRIANGLES);

		for (int i = 0; i < boxes.numElem(); i++)
		{
			DDBox& node = boxes[i];
			if (!node.fill)
				continue;

			node.lifetime -= pass.frameTime;

			if (!pass.frustum.IsBoxInside(node.mins, node.maxs, 1.0f))
				continue;

			if (!DbgSetupEffect(meshBuilder, pass, node.effect, node.lit))
				continue;

			DrawBoxFilled(meshBuilder, vec3_zero, node.mins, node.maxs, node.color, qidentity);
		}

		if (meshBuilder.End(drawCmd))
			g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));
	}
}

static void DrawCylinder(CMeshBuilder& meshBuilder, DDCylinder& cylinder)
{
	static const int NUM_SEG = 8;
	static float dir[NUM_SEG * 2];
	static bool init = false;
	if (!init)
	{
		init = true;
		for (int i = 0; i < NUM_SEG; ++i)
		{
			const float a = (float)i / (float)NUM_SEG * M_PI_F * 2;
			dir[i * 2] = maCos(a);
			dir[i * 2 + 1] = maSin(a);
		}
	}

	maVec3 min, max;
	min = cylinder.origin + maVec3(-cylinder.radius, -cylinder.height * 0.5f, -cylinder.radius);
	max = cylinder.origin + maVec3(cylinder.radius, cylinder.height * 0.5f, cylinder.radius);

	const float cx = (max.x + min.x) / 2;
	const float cz = (max.z + min.z) / 2;
	const float rx = (max.x - min.x) / 2;
	const float rz = (max.z - min.z) / 2;

	meshBuilder.Color4(cylinder.color);

	for (int i = 0, j = NUM_SEG - 1; i < NUM_SEG; j = i++)
	{
		meshBuilder.Line3fv(
			maVec3(cx + dir[j * 2 + 0] * rx, min.y, cz + dir[j * 2 + 1] * rz), 
			maVec3(cx + dir[i * 2 + 0] * rx, min.y, cz + dir[i * 2 + 1] * rz));

		meshBuilder.Line3fv(
			maVec3(cx + dir[j * 2 + 0] * rx, max.y, cz + dir[j * 2 + 1] * rz),
			maVec3(cx + dir[i * 2 + 0] * rx, max.y, cz + dir[i * 2 + 1] * rz));
	}

	for (int i = 0; i < NUM_SEG; i += NUM_SEG / 4)
	{
		meshBuilder.Line3fv(
			maVec3(cx + dir[i * 2 + 0] * rx, min.y, cz + dir[i * 2 + 1] * rz),
			maVec3(cx + dir[i * 2 + 0] * rx, max.y, cz + dir[i * 2 + 1] * rz));
	}
}

static void DrawCylinderArray(ArrayRef<DDCylinder> cylArray, const DbgDrawPass& pass)
{
	if (!cylArray.numElem())
		return;

	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));

	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(pass.material);

	MatSysDefaultRenderPass defaultRenderPass = DbgRenderPassData(pass);

	meshBuilder.Begin(PRIM_LINES);

	for (int i = 0; i < cylArray.numElem(); ++i)
	{
		DDCylinder& node = cylArray[i];
		node.lifetime -= pass.frameTime;

		if (!pass.frustum.IsSphereInside(node.origin, maMax(node.radius, node.height)))
			continue;

		if (i > 0 && (i % BOXES_DRAW_SUBDIV) == 0)
		{
			if (meshBuilder.End(drawCmd))
				g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));

			// start with new mesh
			meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
			meshBuilder.Begin(PRIM_LINES);
		}

		if (!DbgSetupEffect(meshBuilder, pass, node.effect))
			continue;

		DrawCylinder(meshBuilder, node);
	}

	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(pass.recorder, &defaultRenderPass));
}

static void DrawGraph(DDGraphBucket* graph, int position, IEqFont* pFont, float frame_time, IGPURenderPassRecorder* rendPassRecorder)
{
	const float GRAPH_HEIGHT = 100;
	const float GRAPH_Y_OFFSET = 50;

	float x_pos = 15;
	float y_pos = GRAPH_Y_OFFSET + GRAPH_HEIGHT + position*110;

	const Vertex2D lines[] =
	{
		Vertex2D(maVec2(x_pos, y_pos), vec2_zero),
		Vertex2D(maVec2(x_pos, y_pos - GRAPH_HEIGHT), vec2_zero),

		Vertex2D(maVec2(x_pos, y_pos), vec2_zero),
		Vertex2D(maVec2(x_pos+400, y_pos), vec2_zero),

		Vertex2D(maVec2(x_pos, y_pos - GRAPH_HEIGHT *0.75f), vec2_zero),
		Vertex2D(maVec2(x_pos+32, y_pos - GRAPH_HEIGHT *0.75f), vec2_zero),

		Vertex2D(maVec2(x_pos, y_pos - GRAPH_HEIGHT *0.50f), vec2_zero),
		Vertex2D(maVec2(x_pos+32, y_pos - GRAPH_HEIGHT *0.50f), vec2_zero),

		Vertex2D(maVec2(x_pos, y_pos - GRAPH_HEIGHT *0.25f), vec2_zero),
		Vertex2D(maVec2(x_pos+32, y_pos - GRAPH_HEIGHT *0.25f), vec2_zero),
	};

	FontStyleParam textStl;
	textStl.styleFlag = TEXT_STYLE_SHADOW | TEXT_STYLE_FROM_CAP;

	pFont->SetupRenderText(graph->name, maVec2(x_pos + 5, y_pos - GRAPH_HEIGHT - 16), textStl, rendPassRecorder);
	pFont->SetupRenderText("0", maVec2(x_pos + 5, y_pos), textStl, rendPassRecorder);
	pFont->SetupRenderText(EqString::Format("%.2f", graph->maxValue).ToCString(), maVec2(x_pos + 5, y_pos - GRAPH_HEIGHT), textStl, rendPassRecorder);

	MatSysDefaultRenderPass defaultRender;
	defaultRender.blendMode = SHADER_BLEND_TRANSLUCENT;
	RenderPassContext defaultPassContext(rendPassRecorder, &defaultRender);

	g_matSystem->SetupDrawDefaultUP(PRIM_LINES, lines, defaultPassContext);

	pFont->SetupRenderText(EqString::Format("%.2f", (graph->maxValue*0.75f)).ToCString(), maVec2(x_pos + 5, y_pos - GRAPH_HEIGHT *0.75f), textStl, rendPassRecorder);
	pFont->SetupRenderText(EqString::Format("%.2f", (graph->maxValue*0.50f)).ToCString(), maVec2(x_pos + 5, y_pos - GRAPH_HEIGHT *0.50f), textStl, rendPassRecorder);
	pFont->SetupRenderText(EqString::Format("%.2f", (graph->maxValue*0.25f)).ToCString(), maVec2(x_pos + 5, y_pos - GRAPH_HEIGHT *0.25f), textStl, rendPassRecorder);

	int valId = 0;

	FixedArray<Vertex2D, GRAPH_MAX_VALUES * 2> graphVerts;
	float graphMaxVal = 1.0f;

	maVec2 lastPoint(-1);
	int length = graph->values.numElem();
	while(length-- > 0)
	{
		const int graphIdx = (graph->cursor + length) % graph->values.numElem();
		DDGraphBucket::DbgGraphValue& graphVal = graph->values[graphIdx];

		// get a value of it.
		float value = maClamp(graphVal.value, 0.0f, graph->maxValue);

		if(graphVal.value > graphMaxVal )
			graphMaxVal = graphVal.value;

		value /= graph->maxValue;
		value *= GRAPH_HEIGHT;

		const maVec2 point(x_pos + GRAPH_MAX_VALUES - valId, y_pos - value);

		if(valId > 0 && !graphVerts.isFull())
		{
			graphVerts.appendEmplace(lastPoint, vec2_zero, maColor(graphVal.color));
			graphVerts.appendEmplace(point, vec2_zero, maColor(graphVal.color));
		}
		valId++;

		lastPoint = point;
	}

	if(graph->dynamic)
		graph->maxValue = graphMaxVal;

	defaultRender.blendMode = SHADER_BLEND_NONE;
	g_matSystem->SetupDrawDefaultUP(PRIM_LINES, graphVerts, defaultPassContext);

	graph->remainingTime -= frame_time;

	if(graph->remainingTime <= 0)
		graph->remainingTime = 0.0f;

}

static void DrawPolygons(ArrayRef<DDPoly> polygons, const DbgDrawPass& pass)
{
	if(!polygons.numElem())
		return;

	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(pass.material);

	MatSysDefaultRenderPass defaultRenderPass = DbgRenderPassData(pass, CULL_BACK);

	RenderPassContext defaultPassContext(pass.recorder, &defaultRenderPass);

	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	meshBuilder.Begin(PRIM_TRIANGLES);

		for(int i = 0; i < polygons.numElem(); i++)
		{
			DDPoly& node = polygons[i];
			if (!node.fill)
				continue;
			node.lifetime -= pass.frameTime;

			if (i > 0 && (i % POLYS_DRAW_SUBDIV) == 0)
			{
				if (meshBuilder.End(drawCmd))
					g_matSystem->SetupDrawCommand(drawCmd, defaultPassContext);

				// start with new mesh
				meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
				meshBuilder.Begin(PRIM_TRIANGLES);
			}

			if (!DbgSetupEffect(meshBuilder, pass, node.effect, node.lit))
				continue;

			meshBuilder.Color4(node.color);

			for(int j = 0; j < node.verts.numElem()-2; ++j)
				meshBuilder.Triangle3(node.verts[0], node.verts[j+1], node.verts[j+2]);
		}

	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, defaultPassContext);

	meshBuilder.Begin(PRIM_LINES);
		for(int i = 0; i < polygons.numElem(); i++)
		{
			DDPoly& node = polygons[i];
			if (!node.outline)
				continue;
			node.lifetime -= pass.frameTime;

			if (i > 0 && (i % LINES_DRAW_SUBDIV) == 0)
			{
				if (meshBuilder.End(drawCmd))
					g_matSystem->SetupDrawCommand(drawCmd, defaultPassContext);

				// start with new mesh
				meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
				meshBuilder.Begin(PRIM_LINES);
			}

			if (!DbgSetupEffect(meshBuilder, pass, node.effect))
				continue;

			meshBuilder.Color4(node.color);

			for (int j = 0; j < node.verts.numElem(); ++j)
				meshBuilder.Line3fv(node.verts[j], node.verts[(j+1) % node.verts.numElem()]);
		}
	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, defaultPassContext);
}

static bool SortWindingIndices(ArrayCRef<maVec3> vertices, ArrayRef<int> indices, const maPlane& plane)
{
	if (indices.numElem() < 3)
		return false;

	// get the center of that poly
	const float countFac = 1.0f / (float)indices.numElem();

	maVec3 center(0);
	for (int i = 0; i < indices.numElem(); i++)
		center += vertices[indices[i]] * countFac;

	// sort them now
	for (int i = 0; i < indices.numElem() - 2; i++)
	{
		const maVec3 iVert = vertices[indices[i]];

		float smallestAngle = -1;
		int smallestIdx = -1;

		maVec3 a = maNormalize(iVert - center);
		maPlane p(iVert, center, center + plane.normal, true);

		for (int j = i + 1; j < indices.numElem(); j++)
		{
			const maVec3 jVert = vertices[indices[j]];

			// the vertex is in front or lies on the plane
			if (p.ClassifyPoint(jVert) != CP_BACK)
			{
				const maVec3 b = maNormalize(jVert - center);
				const float cosAngle = maDot(b, a);
				if (cosAngle > smallestAngle)
				{
					smallestAngle = cosAngle;
					smallestIdx = j;
				}
			}
		}

		if (smallestIdx == -1)
			return false;

		// swap the indices
		QuickSwap(indices[smallestIdx], indices[i + 1]);
	}

	return true;
}

const void DebugDrawVolume(const ArrayCRef<maPlane>& volume, const maColor& color)
{
	Array<maVec3> tempVerts(PP_SL);
	Map<int, Set<int>> intersectedWindings(PP_SL);

	const int numPlanes = volume.numElem();

	for (int i = 0; i < numPlanes; ++i)
	{
		const maPlane& iPlane = volume[i];
		for (int j = i + 1; j < numPlanes; ++j)
		{
			const maPlane& jPlane = volume[j];
			for (int k = j + 1; k < numPlanes; ++k)
			{
				const maPlane& kPlane = volume[k];

				maVec3 point;
				if (!iPlane.GetIntersectionWithPlanes(jPlane, kPlane, point))
					continue;

				const int vertexId = tempVerts.addUnique(point, [](const maVec3& a, const maVec3& b) {
					constexpr float VERTEX_PRECISION = 0.001f;
					return maSimilar(a, b, VERTEX_PRECISION);
				});

				Set<int>& windingIDs = intersectedWindings[vertexId];
				windingIDs.insert(i);
				windingIDs.insert(j);
				windingIDs.insert(k);
			}
		}
	}

	struct Winding
	{
		Array<int> indices{ PP_SL };
	};

	Array<maVec3> windingVerts(PP_SL);
	Array<Winding> windings(PP_SL);
	windings.setNum(numPlanes);

	for (int i = 0; i < tempVerts.numElem(); ++i)
	{
		const maVec3 point = tempVerts[i];
		if (!maVolume::IsSphereInside(volume, point, 0.01f))
			continue;

		const int vertexId = windingVerts.numElem();
		windingVerts.append(point);

		const Set<int>& windingIDs = intersectedWindings[i];
		for (auto it = windingIDs.begin(); !it.atEnd(); ++it)
		{
			Winding& wnd = windings[it.key()];
			wnd.indices.append(vertexId);
		}
	}

	int planeIdx = 0;
	for (Winding& wnd : windings)
	{
		SortWindingIndices(windingVerts, wnd.indices, volume[planeIdx++]);
		if (wnd.indices.numElem() < 3)
			continue;

		DDPoly poly(PP_SL);
		poly.Color(color);
		poly.Outline();

		for (int i = 0; i < wnd.indices.numElem(); ++i)
			poly.Point(windingVerts[wnd.indices[i]]);
	}
}

static void DrawVolumes(ArrayRef<DDVolume> volumes, float frameTime, IGPURenderPassRecorder* rendPassRecorder)
{
	if (!volumes.numElem())
		return;

	for (int i = 0; i < volumes.numElem(); i++)
	{
		DebugDrawVolume(volumes[i].planes, volumes[i].color);
		volumes[i].lifetime -= frameTime;
	}
}

static maVec3 v3sphere(float theta, float phi)
{
	return maVec3(
		maCos(static_cast<double>(theta)) * maCos(static_cast<double>(phi)),
		maSin(static_cast<double>(theta)) * maCos(static_cast<double>(phi)),
		maSin(static_cast<double>(phi)));
}

// use PRIM_LINES
static void DrawSphereWireframe(CMeshBuilder& meshBuilder, DDSphere& sphere, int sides)
{
	if (sphere.radius <= 0)
		return;

	meshBuilder.Color4(sphere.color);

	sides = sides + (sides % 2);

	const double oneBySides = 1.0 / sides;

	{
		for (int i = 0; i < sides; i++)
		{
			const double ds = maSin((i * 2 * M_PI_D) * oneBySides);
			const double dc = maCos((i * 2 * M_PI_D) * oneBySides);

			meshBuilder.Position3f(
						static_cast<float>(sphere.origin.x + sphere.radius * dc),
						static_cast<float>(sphere.origin.y + sphere.radius * ds),
						sphere.origin.z
						);

			meshBuilder.AdvanceVertex();
		}
	}

	{
		for (int i = 0; i < sides; i++)
		{
			const double ds = maSin((i * 2 * M_PI_D) * oneBySides);
			const double dc = maCos((i * 2 * M_PI_D) * oneBySides);

			meshBuilder.Position3f(
						static_cast<float>(sphere.origin.x + sphere.radius * dc),
						sphere.origin.y,
						static_cast<float>(sphere.origin.z + sphere.radius * ds)
						);

			meshBuilder.AdvanceVertex();
		}
	}

	{
		for (int i = 0; i < sides; i++)
		{
			const double ds = maSin((i * 2 * M_PI_D) * oneBySides);
			const double dc = maCos((i * 2 * M_PI_D) * oneBySides);

			meshBuilder.Position3f(
						sphere.origin.x,
						static_cast<float>(sphere.origin.y + sphere.radius * dc),
						static_cast<float>(sphere.origin.z + sphere.radius * ds)
						);

			meshBuilder.AdvanceVertex();
		}
	}
}

// use PRIM_TRIANGLES
static void DrawSphereFilled(CMeshBuilder& meshBuilder, DDSphere& sphere, int sides)
{
	if (sphere.radius <= 0)
		return;

	const float dt = M_PI_D *2.0f / float(sides);
	const float dp = M_PI_D / float(sides);

	meshBuilder.Color4(sphere.color);

	for (int i = 0; i <= sides - 1; i++)
	{
		for (int j = 0; j <= sides - 2; j++)
		{
			const double t = i * dt;
			const double p = (j * dp) - (M_PI_D * 0.5f);

			{
				maVec3 v(sphere.origin + (v3sphere(t, p) * sphere.radius));
				meshBuilder.Position3fv(v);
				meshBuilder.AdvanceVertex();
			}

			{
				maVec3 v(sphere.origin + (v3sphere(t, p + dp) * sphere.radius));
				meshBuilder.Position3fv(v);
				meshBuilder.AdvanceVertex();
			}

			{
				maVec3 v(sphere.origin + (v3sphere(t + dt, p + dp) * sphere.radius));
				meshBuilder.Position3fv(v);
				meshBuilder.AdvanceVertex();
			}

			{
				maVec3 v(sphere.origin + (v3sphere(t, p) * sphere.radius));
				meshBuilder.Position3fv(v);
				meshBuilder.AdvanceVertex();
			}

			{
				maVec3 v(sphere.origin + (v3sphere(t + dt, p + dp) * sphere.radius));
				meshBuilder.Position3fv(v);
				meshBuilder.AdvanceVertex();
			}

			{
				maVec3 v(sphere.origin + (v3sphere(t + dt, p) * sphere.radius));
				meshBuilder.Position3fv(v);
				meshBuilder.AdvanceVertex();
			}
		}
	}

	{
		const double p = (sides - 1) * dp - (M_PI_D * 0.5f);
		for (int i = 0; i <= sides - 1; i++)
		{
			const double t = i * dt;

			{
				maVec3 v(sphere.origin + (v3sphere(t, p) * sphere.radius));
				meshBuilder.Position3fv(v);
				meshBuilder.AdvanceVertex();
			}

			{
				maVec3 v(sphere.origin + (v3sphere(t + dt, p + dp) * sphere.radius));
				meshBuilder.Position3fv(v);
				meshBuilder.AdvanceVertex();
			}

			{
				maVec3 v(sphere.origin + (v3sphere(t + dt, p) * sphere.radius));
				meshBuilder.Position3fv(v);
				meshBuilder.AdvanceVertex();
			}
		}
	}
}

static void DrawSphereArray(ArrayRef<DDSphere> spheres, const DbgDrawPass& pass)
{
	if(!spheres.numElem())
		return;

	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(pass.material);

	MatSysDefaultRenderPass defaultRenderPass = DbgRenderPassData(pass);

	RenderPassContext defaultPassContext(pass.recorder, &defaultRenderPass);

	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	meshBuilder.Begin(PRIM_LINES);

	for (int i = 0; i < spheres.numElem(); i++)
	{
		DDSphere& sphere = spheres[i];
		if (sphere.fill)
			continue;

		sphere.lifetime -= pass.frameTime;

		if (!pass.frustum.IsSphereInside(sphere.origin, sphere.radius))
			continue;

		if (!DbgSetupEffect(meshBuilder, pass, sphere.effect))
			continue;

		DrawSphereWireframe(meshBuilder, sphere, 20);
	}

	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, defaultPassContext);

	meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
	meshBuilder.Begin(PRIM_TRIANGLES);

	int numFilled = 0;
	for (int i = 0; i < spheres.numElem(); i++)
	{
		DDSphere& sphere = spheres[i];
		if (!sphere.fill)
			continue;

		sphere.lifetime -= pass.frameTime;

		if (!pass.frustum.IsSphereInside(sphere.origin, sphere.radius))
			continue;

		if (numFilled == FILLED_SPHERES_DRAW_SUBDIV)
		{
			if (meshBuilder.End(drawCmd))
				g_matSystem->SetupDrawCommand(drawCmd, defaultPassContext);

			// start with new mesh
			meshBuilder.Init(g_matSystem->GetDynamicMesh(DRAW_MAX_VERTS));
			meshBuilder.Begin(PRIM_TRIANGLES);
			numFilled = 0;
		}

		if (!DbgSetupEffect(meshBuilder, pass, sphere.effect, sphere.lit))
			continue;

		DrawSphereFilled(meshBuilder, sphere, FILLED_SPHERE_SIDES);
		++numFilled;
	}

	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, defaultPassContext);
}

// a circle facing the screen; the edges are smooth as there is no multisampling
static void DrawPoint(CMeshBuilder& meshBuilder, const maVec3& origin, const maVec3& right, const maVec3& up, float radius, float pixelSize, const maColor& color, bool occluded)
{
	// the occluded point has only the outline, the scene is seen inside
	const maColor outlineColor(0.0f, 0.0f, 0.0f, color.a);
	const maColor clearColor(0.0f, 0.0f, 0.0f, 0.0f);
	const maColor fillColor = occluded ? clearColor : color;

	const float outlineRadius = radius * 0.75f;
	const float smooth = pixelSize * 0.5f;
	const struct
	{
		float	radius;
		maColor	color;
	} rings[] = {
		{ outlineRadius - smooth, fillColor },
		{ outlineRadius + smooth, outlineColor },
		{ radius - smooth, outlineColor },
		{ radius + smooth, clearColor },
	};
	constexpr int numRings = elementsOf(rings);
	static_assert(numRings == POINT_RINGS, "POINT_INDICES depends on it");

	meshBuilder.Color4(fillColor);
	meshBuilder.Position3fv(origin);
	const int firstVert = meshBuilder.AdvanceVertex();

	for (int i = 0; i < POINT_SIDES; ++i)
	{
		float sine, cosine;
		maSinCos(i * M_PI_2_F / POINT_SIDES, &sine, &cosine);
		const maVec3 direction = right * cosine + up * sine;
		for (const auto& ring : rings)
		{
			meshBuilder.Color4(ring.color);
			meshBuilder.Position3fv(origin + direction * ring.radius);
			meshBuilder.AdvanceVertex();
		}
	}

	for (int i = 0; i < POINT_SIDES; ++i)
	{
		const int vert = firstVert + 1 + i * numRings;
		const int nextVert = firstVert + 1 + (i + 1) % POINT_SIDES * numRings;
		for (const int idx : { firstVert, vert, nextVert })
			meshBuilder.AdvanceVertexIndex(idx);

		for (int j = 0; j < numRings - 1; ++j)
		{
			for (const int idx : { vert + j, vert + j + 1, nextVert + j, nextVert + j, vert + j + 1, nextVert + j + 1 })
				meshBuilder.AdvanceVertexIndex(idx);
		}
	}
}

static void DrawPointArray(ArrayRef<DDPoint> points, const DbgDrawPass& pass, const maMat4& proj, const maMat4& view, const maVec3& viewPos, float screenHeight)
{
	if (!points.numElem())
		return;

	const maVec3 right = view.rows[0].xyz();
	const maVec3 up = view.rows[1].xyz();
	const maVec4 depthRow = (proj * view).rows[3];
	const bool isPerspective = maAbs(proj.rows[3].z) > 0.0f;

	// size of a pixel at the clip w = 1
	const float pixelScale = 2.0f / (maAbs(proj.rows[1].y) * screenHeight);

	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(pass.material);
	MatSysDefaultRenderPass defaultRenderPass = DbgRenderPassData(pass);
	const RenderPassContext passContext(pass.recorder, &defaultRenderPass);

	// a point has more indices than vertices, so the space is asked for the indices
	const int meshSize = maMin(points.numElem(), POINTS_DRAW_SUBDIV) * POINT_INDICES;

	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh(meshSize));
	meshBuilder.Begin(PRIM_TRIANGLES);

	int numDrawn = 0;
	for (DDPoint& point : points)
	{
		point.lifetime -= pass.frameTime;

		if (!pass.frustum.IsSphereInside(point.origin, 0.0f))
			continue;

		// a point on a surface is visible: it is moved to the camera, at the same place of the screen
		const maVec3 toCamera = isPerspective ? maNormalize(viewPos - point.origin) : -view.rows[2].xyz();
		const float pointPixel = maDot(depthRow, maVec4(point.origin, 1.0f)) * pixelScale;
		const maVec3 origin = point.origin + toCamera * (pointPixel * point.radius * 3.0f);
		const float pixelSize = maDot(depthRow, maVec4(origin, 1.0f)) * pixelScale;
		if (pixelSize <= 0.0f)
			continue;

		if (numDrawn == POINTS_DRAW_SUBDIV)
		{
			if (meshBuilder.End(drawCmd))
				g_matSystem->SetupDrawCommand(drawCmd, passContext);

			// start with new mesh
			meshBuilder.Init(g_matSystem->GetDynamicMesh(meshSize));
			meshBuilder.Begin(PRIM_TRIANGLES);
			numDrawn = 0;
		}

		DDEffect effect;
		effect.occluded = true;
		DbgSetupEffect(meshBuilder, pass, effect);
		DrawPoint(meshBuilder, origin, right, up, point.radius * pixelSize, pixelSize, maColor(point.color), pass.occluded && !point.onTop);
		++numDrawn;
	}

	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, passContext);
}

#endif // ENABLE_DEBUG_DRAWING_PROFILE

void CDebugOverlay::SetMatrices( const maMat4 &proj, const maMat4 &view )
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	m_projMat = proj;
	m_viewMat = view;

	m_viewPos = maInverse(m_viewMat).getTranslationComponentTransposed();

	maMat4 viewProj = m_projMat*m_viewMat;
	m_frustum.LoadAsFrustum(viewProj);
#endif // ENABLE_DEBUG_DRAWING_PROFILE
}

void CDebugOverlay::Draw(int winWide, int winTall, float timescale, ITexture* colorTarget, ITexture* depthTarget)
{
	m_frameTime = m_timer.GetTime(true) * timescale;

#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	if (!colorTarget)
		return;

	IGPURenderPassRecorderPtr rendPassRecorder = g_renderAPI->BeginRenderPass(
		Builder<RenderPassDesc>()
		.ColorTarget(colorTarget)
		.DepthStencilTarget(depthTarget)
		.End()
	);

	rendPassRecorder->DbgPushGroup("Debug Overlays");

	g_matSystem->SetMatrix(MATRIXMODE_PROJECTION, m_projMat);
	g_matSystem->SetMatrix(MATRIXMODE_VIEW, m_viewMat);
	g_matSystem->SetMatrix(MATRIXMODE_WORLD, identity4);

	CleanOverlays();

	// draw custom stuff
	{
		Threading::CScopedMutex m(s_debugOverlayMutex);

		for (int i = 0; i < m_draw3DFuncs.numElem(); i++)
		{
			if (!m_draw3DFuncs[i].func(rendPassRecorder))
			{
				m_draw3DFuncs.fastRemoveIndex(i--);
				continue;
			}
			m_draw3DFuncs[i].lifetime -= m_frameTime;
		}
	}

	// may need a reset again
	g_matSystem->SetMatrix(MATRIXMODE_PROJECTION, m_projMat);
	g_matSystem->SetMatrix(MATRIXMODE_VIEW, m_viewMat);
	g_matSystem->SetMatrix(MATRIXMODE_WORLD, identity4);

	// draw all of 3d stuff
	{
		Threading::CScopedMutex m(s_debugOverlayMutex);
		DrawVolumes(m_volumes, m_frameTime, rendPassRecorder);
	}

	if (!m_debugMaterial)
	{
		KVSection debugParams;
		debugParams.SetName("DebugDraw");
		m_debugMaterial = g_matSystem->CreateMaterial("_debugDraw", &debugParams);
		m_debugMaterial->LoadShaderAndTextures();
	}

	DbgDrawPass pass{ rendPassRecorder.Ptr(), m_debugMaterial.Ptr(), m_frustum, m_frameTime, false };

	// the visible parts, then the occluded parts of the primitives that have them (without the depth all are visible)
	const int numPasses = depthTarget ? 2 : 1;
	for (int i = 0; i < numPasses; ++i)
	{
		Threading::CScopedMutex m(s_debugOverlayMutex);
		DrawBoxArray(m_BoxList, pass);
		DrawCylinderArray(m_CylinderList, pass);
		DrawOrientedBoxArray(m_OrientedBoxList, pass);
		DrawSphereArray(m_SphereList, pass);
		DrawLineArray(m_LineList, pass);
		DrawPolygons(m_polygons, pass);

		pass.frameTime = 0.0f;
		pass.occluded = true;
	}

	// over the other primitives, the visible points over the occluded ones
	{
		Threading::CScopedMutex m(s_debugOverlayMutex);
		DrawPointArray(m_points, pass, m_projMat, m_viewMat, m_viewPos, winTall);

		pass.frameTime = m_frameTime;
		pass.occluded = false;
		DrawPointArray(m_points, pass, m_projMat, m_viewMat, m_viewPos, winTall);
	}

	// now rendering 2D stuff
	g_matSystem->Setup2D(winWide, winTall);

	const maVec2 drawFadedTextBoxPosition = maVec2(15, 80);
	const maVec2 drawTextBoxPosition = maVec2(15, 45);

	FontStyleParam textStl;
	textStl.styleFlag = TEXT_STYLE_SHADOW | TEXT_STYLE_FROM_CAP;

	{
		Threading::CScopedMutex m(s_debugOverlayMutex);

		using TextIterator = List< DebugFadingTextNode_t>::Iterator;
		Array<TextIterator> deletedNodes(PP_SL);

		int n = 0;
		for(auto it = m_LeftTextFadeArray.begin(); !it.atEnd(); ++it)
		{
			DebugFadingTextNode_t& current = *it;
			if (current.lifetime < 0.0f)
			{
				deletedNodes.append(it);
				continue;
			}
			current.lifetime -= m_frameTime;

			maColor curColor(current.color);
			if (current.initialLifetime > 0.05f)
				curColor.a = maClamp(current.lifetime, 0.0f, 1.0f);
			else
				curColor.a = 1.0f;

			textStl.textColor = curColor;

			const maVec2 textPos = drawFadedTextBoxPosition + maVec2(0, (n * m_debugFont2->GetLineHeight(textStl)));
			m_debugFont2->SetupRenderText(current.text, textPos, textStl, rendPassRecorder);

			++n;
		}

		for (TextIterator it : deletedNodes)
			m_LeftTextFadeArray.remove(it);
	}

	{
		Threading::CScopedMutex m(s_debugOverlayMutex);

		for (DDText3D& current : m_Text3DArray)
		{
			current.lifetime -= m_frameTime;

			if (!m_frustum.IsSphereInside(current.origin, 1.0f))
				continue;

			maVec3 screen(0);
			const bool behind = maPointToScreen(current.origin, screen, m_projMat * m_viewMat, maVec2(winWide, winTall));
			if (behind)
				continue;

			if (current.dist > 0 && maDistanceSqr(current.origin, m_viewPos) > maSqr(current.dist))
				continue;

			textStl.textColor = current.color;
			m_debugFont2->SetupRenderText(current.text, screen.xy(), textStl, rendPassRecorder);
		}
	}

	if(r_debugDrawFrameStats.GetBool())
	{
		{
			Threading::CScopedMutex m(s_debugOverlayMutex);
			if (m_TextArray.numElem())
			{
				GUIDrawWindow(maRect(drawTextBoxPosition.x, drawTextBoxPosition.y, drawTextBoxPosition.x + 380, drawTextBoxPosition.y + (m_TextArray.numElem() * m_debugFont->GetLineHeight(textStl))), maColor(0.5f, 0.5f, 0.5f, 0.5f), rendPassRecorder);

				int n = 0;
				for (DebugTextNode_t& current : m_TextArray)
				{
					const maVec2 textPos(drawTextBoxPosition.x, drawTextBoxPosition.y + (n * m_debugFont->GetLineHeight(textStl)));

					textStl.textColor = current.color;
					m_debugFont->SetupRenderText(current.text, textPos, textStl, rendPassRecorder);
					++n;
				}
			}
			m_TextArray.clear();
		}

		FontStyleParam rTextFadeStyle = textStl;
		rTextFadeStyle.align = TEXT_ALIGN_RIGHT;

		{
			Threading::CScopedMutex m(s_debugOverlayMutex);

			int n = 0;
			for (DebugFadingTextNode_t& current : m_RightTextFadeArray)
			{
				current.lifetime -= m_frameTime;

				maColor curColor(current.color);
				if (current.initialLifetime > 0.05f)
					curColor.a = maClamp(current.lifetime, 0.0f, 1.0f);
				else
					curColor.a = 1.0f;

				rTextFadeStyle.textColor = curColor;

				const float textLen = m_debugFont->GetStringWidth(current.text, textStl);
				const maVec2 textPos(winWide - (textLen * m_debugFont->GetLineHeight(textStl)), 45 + (n * m_debugFont->GetLineHeight(textStl)));

				m_debugFont->SetupRenderText(current.text, textPos, rTextFadeStyle, rendPassRecorder);
				++n;
			}
		}
	}

	if(r_debugDrawGraphs.GetBool())
	{
		Threading::CScopedMutex m(s_debugOverlayMutex);

		for(int i = 0; i < m_graphbuckets.numElem(); i++)
			DrawGraph( m_graphbuckets[i], i, m_debugFont, m_frameTime, rendPassRecorder);

		m_graphbuckets.clear(false);
	}

	// draw custom stuff
	{
		Threading::CScopedMutex m(s_debugOverlayMutex);

		for (int i = 0; i < m_draw2DFuncs.numElem(); i++)
		{
			DebugDrawFunc_t& drawFunc = m_draw2DFuncs[i];
			if (!drawFunc.func(rendPassRecorder))
			{
				m_draw2DFuncs.fastRemoveIndex(i--);
				continue;
			}
			drawFunc.lifetime -= m_frameTime;
		}
	}

	if(m_dbgTexture)
	{
		// destroy texture if debug overlay is the only one owning it
		if (m_dbgTexture->Ref_Count() == 1)
		{
			m_dbgTexture = nullptr;
			return;
		}

		g_matSystem->Setup2D( winWide, winTall );

		float w = (float)m_dbgTexture->GetWidth() * r_debugShowTextureScale.GetFloat();
		float h = (float)m_dbgTexture->GetHeight() * r_debugShowTextureScale.GetFloat();

		if(h > winTall)
		{
			float fac = (float)winTall / h;
			w *= fac;
			h *= fac;
		}

		const Vertex2D rect[] = { MAKE_QUAD_UVS(0, 0, w, h, 0) };

		const int flags = m_dbgTexture->GetFlags();
		const bool isCubemap = (flags & TEXFLAG_CUBEMAP);

		const int cubeOrArrayIndex = (m_frameId / 30) % (isCubemap ? 6 : m_dbgTexture->GetArraySize());
		const int viewIndex = isCubemap ? ITexture::ViewArraySlice(cubeOrArrayIndex) : ITexture::DEFAULT_VIEW;

		MatSysDefaultRenderPass defaultRender;
		defaultRender.texture = TextureView(m_dbgTexture, viewIndex);
		g_matSystem->SetupDrawDefaultUP(PRIM_TRIANGLE_STRIP, rect, RenderPassContext(rendPassRecorder, &defaultRender));

		FontStyleParam textStl;
		textStl.styleFlag = TEXT_STYLE_SHADOW | TEXT_STYLE_FROM_CAP;

		EqString str = EqString::Format("%dx%d (array size %d)\n%s\nrefcnt %d", m_dbgTexture->GetWidth(), m_dbgTexture->GetHeight(), m_dbgTexture->GetArraySize(), m_dbgTexture->GetName(), m_dbgTexture->Ref_Count());
		m_debugFont2->SetupRenderText(str, maVec2(10, 10), textStl, rendPassRecorder);
	}

	++m_frameId;

	rendPassRecorder->DbgPopGroup();
	g_matSystem->QueueCommandBuffer(rendPassRecorder->End());
#endif
}

bool CDebugOverlay::CheckNodeLifetime(DDNodeBase& node)
{
	// don't touch newly added nodes
	if (node.frameindex == m_frameId)
		return true;

	// expired.
	if (node.lifetime <= 0.0f)
		return false;

	if (node.nameHash == 0)
		return true;

	// check if it's been replaced
	auto found = m_newNames.find(node.nameHash);
	if (found.atEnd())
		return true;

	// check node time stamp, we allow to put different objects under similar name in one frame
	return found.value() == node.frameindex;
}

void CDebugOverlay::Clear()
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);
	m_TextArray.clear();
	m_Text3DArray.clear();

	m_LeftTextFadeArray.clear();
	m_RightTextFadeArray.clear();

	m_LineList.clear();
	m_BoxList.clear();
	m_CylinderList.clear();
	m_OrientedBoxList.clear();
	m_SphereList.clear();

	m_graphbuckets.clear();
	m_polygons.clear();
	m_volumes.clear();
	m_points.clear();

	m_draw2DFuncs.clear();
	m_draw3DFuncs.clear();

	m_newNames.clear();
#endif
}

void CDebugOverlay::CleanOverlays()
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	Threading::CScopedMutex m(s_debugOverlayMutex);

	for (int i = 0; i < m_draw2DFuncs.numElem(); i++)
	{
		if (!CheckNodeLifetime(m_draw2DFuncs[i]))
			m_draw2DFuncs.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_draw3DFuncs.numElem(); i++)
	{
		if (!CheckNodeLifetime(m_draw3DFuncs[i]))
			m_draw3DFuncs.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_RightTextFadeArray.numElem(); i++)
	{
		if (m_RightTextFadeArray[i].lifetime <= 0)
			m_RightTextFadeArray.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_Text3DArray.numElem(); i++)
	{
		if(!CheckNodeLifetime(m_Text3DArray[i]))
			m_Text3DArray.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_LineList.numElem(); i++)
	{
		if(!CheckNodeLifetime(m_LineList[i]))
			m_LineList.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_BoxList.numElem(); i++)
	{
		if(!CheckNodeLifetime(m_BoxList[i]))
			m_BoxList.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_CylinderList.numElem(); i++)
	{
		if (!CheckNodeLifetime(m_CylinderList[i]))
			m_CylinderList.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_OrientedBoxList.numElem(); i++)
	{
		if (!CheckNodeLifetime(m_OrientedBoxList[i]))
			m_OrientedBoxList.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_SphereList.numElem(); i++)
	{
		if(!CheckNodeLifetime(m_SphereList[i]))
			m_SphereList.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_polygons.numElem(); i++)
	{
		if(!CheckNodeLifetime(m_polygons[i]))
			m_polygons.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_volumes.numElem(); i++)
	{
		if (!CheckNodeLifetime(m_volumes[i]))
			m_volumes.fastRemoveIndex(i--);
	}

	for (int i = 0; i < m_points.numElem(); i++)
	{
		if (!CheckNodeLifetime(m_points[i]))
			m_points.fastRemoveIndex(i--);
	}
#endif
}

void CDebugOverlay::Graph_DrawBucket(DDGraphBucket* pBucket)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	if (!r_debugDrawGraphs.GetBool())
		return;

	Threading::CScopedMutex m(s_debugOverlayMutex);

	m_graphbuckets.addUnique(pBucket);
#endif
}

void CDebugOverlay::Graph_AddValue(DDGraphBucket* bucket, float value)
{
#ifdef ENABLE_DEBUG_DRAWING_PROFILE
	if(!r_debugDrawGraphs.GetBool())
		return;

	Threading::CScopedMutex m(s_debugOverlayMutex);

	if(bucket->remainingTime <= 0)
	{
		int index;
		if (bucket->values.numElem() < GRAPH_MAX_VALUES)
		{
			index = bucket->values.append(DDGraphBucket::DbgGraphValue{ value, maColor(bucket->color).pack() });
		}
		else
		{
			index = bucket->cursor;
			bucket->values[index] = DDGraphBucket::DbgGraphValue{ value, maColor(bucket->color).pack() };
		}
		index++;
		bucket->cursor = index % GRAPH_MAX_VALUES;

		bucket->remainingTime = bucket->updateTime;
	}
#endif
}

IEqFont* CDebugOverlay::GetFont()
{
	return m_debugFont;
}

