//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - the inspector panel: everything an EGF model holds, and its
//              highlights and vertex data drawn over the model
//////////////////////////////////////////////////////////////////////////////////

#include <SDL_messagebox.h>
#include <imgui.h>

#include "core/core_common.h"
#include "core/ConVar.h"
#include "imgui_backend/imgui_scale.h"
#include "studio/StudioCache.h"
#include "studio/StudioGeom.h"
#include "materialsystem1/IMaterialSystem.h"

#include "CAnimatedModel.h"
#include "egfman2_overlay.h"
#include "egfman2_viewer.h"

static constexpr ImGuiWindowFlags s_inspectorFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
	| ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
static constexpr ImGuiTableFlags s_inspectorTableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;

static const ImVec4 s_inspectorErrorColor(1.0f, 0.4f, 0.4f, 1.0f);
static constexpr float s_autoPreviewDelay = 0.5f;		// seconds from the last script edit to its preview

DECLARE_CVAR(egfman_autoPreview, "0", "Script tab: preview the script after the edits", CV_ARCHIVE);

//-------------------------------------------------------------------------------------------------

// a label and a formatted value row of a two column table
static void inspectorRow(const char* label, const char* fmt, ...)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(label);
	ImGui::TableNextColumn();

	va_list args;
	va_start(args, fmt);
	ImGui::TextV(fmt, args);
	va_end(args);
}

static EqString inspectorVertexStreams(int vertexType)
{
	EqString streams;
	if (vertexType & STUDIO_VERTFLAG_POS_UV)
		streams.Append("pos+uv ");
	if (vertexType & STUDIO_VERTFLAG_TBN)
		streams.Append("tbn ");
	if (vertexType & STUDIO_VERTFLAG_BONEWEIGHT)
		streams.Append("weights ");
	if (vertexType & STUDIO_VERTFLAG_COLOR)
		streams.Append("color ");
	return streams;
}

static int inspectorTriangleCount(const studioMeshDesc_t& mesh)
{
	if (mesh.primitiveType == STUDIO_PRIM_TRI_STRIP)
		return maMax(static_cast<int>(mesh.numIndices) - 2, 0);
	return mesh.numIndices / 3;
}

// the mesh group a body group draws at lod: a missing LOD falls back to a lower one, as the renderer does
static int inspectorBodyGroupMeshGroup(const studioHdr_t& studio, int bodyGroupIdx, int lod)
{
	const studioLodModel_t* lodModel = studio.pLodModel(studio.pBodyGroups(bodyGroupIdx)->lodModelIndex);
	for (int i = maClamp(lod, 0, MAX_MODEL_LODS - 1); i >= 0; --i)
	{
		if (lodModel->meshIndexes[i] != EGF_INVALID_IDX)
			return lodModel->meshIndexes[i];
	}
	return -1;
}

static const char* inspectorBoneName(const studioHdr_t& studio, int boneIdx)
{
	if (boneIdx < 0 || boneIdx >= studio.numBones)
		return "-";
	return studio.pBone(boneIdx)->name;
}

static const char* inspectorPhysObjectName(const StudioPhysData& physData, int objectIdx)
{
	if (!physData.objects.inRange(objectIdx))
		return "-";
	return physData.objects[objectIdx].name.Length() ? physData.objects[objectIdx].name.ToCString() : "(unnamed)";
}

//-------------------------------------------------------------------------------------------------

void CState_EGFViewer::DrawInspector(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);

	if (ImGui::Begin("##egfman2Inspector", nullptr, s_inspectorFlags))
	{
		if (!g_viewerModel.m_model && !m_script.IsOpen())
		{
			ImGui::TextDisabled("No model is open");
		}
		else if (ImGui::BeginTabBar("##egfman2Tabs"))
		{
			const ImGuiTabItemFlags scriptTabFlags = m_selectScriptTab ? ImGuiTabItemFlags_SetSelected : 0;
			m_selectScriptTab = false;
			if (m_script.IsOpen() && ImGui::BeginTabItem(m_script.HasUnsavedChanges() ? "Script *###script" : "Script###script", nullptr, scriptTabFlags))
			{
				DrawScriptTab();
				ImGui::EndTabItem();
			}

			if (g_viewerModel.m_model)
			{
				if (ImGui::BeginTabItem("Model"))
				{
					DrawModelTab();
					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem("Skeleton"))
				{
					DrawSkeletonTab();
					ImGui::EndTabItem();
				}

				const ImGuiTabItemFlags motionTabFlags = m_selectMotionTab ? ImGuiTabItemFlags_SetSelected : 0;
				m_selectMotionTab = false;
				if (ImGui::BeginTabItem("Motion", nullptr, motionTabFlags))
				{
					DrawMotionTab();
					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem("Physics"))
				{
					DrawPhysicsTab();
					ImGui::EndTabItem();
				}
			}
			ImGui::EndTabBar();
		}
	}
	ImGui::End();
}

//-------------------------------------------------------------------------------------------------
// Script tab

void CState_EGFViewer::DrawScriptTab()
{
	if (ImGui::BeginTable("##script", 2, s_inspectorTableFlags))
	{
		inspectorRow("File", "%s", m_script.fileName.ToCString());
		inspectorRow("Type", "%s", m_script.IsMotion() ? "motion script (animCa)" : "model script (egfCa)");

		// all scripts of the chain are in the directory of the script
		for (int i = m_script.chain.numElem() - 2; i >= 0; --i)
			inspectorRow(i == m_script.chain.numElem() - 2 ? "Base" : "", "%s", fnmPathExtractName(m_script.chain[i]).ToCString());

		if (m_script.IsBase())
			inspectorRow("Writes", "nothing: a base script, compiled through the scripts based on it");

		Array<EqString> outputs(PP_SL);
		m_script.GetOutputs(outputs);
		for (int i = 0; i < outputs.numElem(); ++i)
			inspectorRow(i ? "" : "Writes", "%s", outputs[i].ToCString());

		// BLINK: written with the script by Save
		Array<EqString> receivedSources(PP_SL);
		m_script.GetReceivedSources(receivedSources);
		for (int i = 0; i < receivedSources.numElem(); ++i)
			inspectorRow(i ? "" : "New sources", "%s (not saved)", receivedSources[i].ToCString());

		ImGui::EndTable();
	}

	ImGui::BeginDisabled(m_script.IsBase());
	if (ImGui::Button("Preview (F5)"))
		PreviewScript();
	ImGui::SameLine();
	bool autoPreview = egfman_autoPreview.GetBool();
	if (ImGui::Checkbox("Auto update", &autoPreview))
		egfman_autoPreview.SetBool(autoPreview);
	ImGui::SetItemTooltip("Preview the script %g s after the last edit", s_autoPreviewDelay);
	ImGui::SameLine();
	ImGui::BeginDisabled(m_script.HasUnsavedChanges());
	if (ImGui::Button("Compile to disk"))
		CompileScriptToDisk();
	ImGui::EndDisabled();
	if (m_script.HasUnsavedChanges() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("Save the script and the received source files before compiling it to disk");
	ImGui::EndDisabled();

	if (ImGui::Button("Save (Ctrl+S)"))
		SaveScript();

	ImGui::SameLine();
	if (ImGui::Button("Reload"))
		SwitchScript(m_script.fileName);

	ImGui::SameLine();
	if (ImGui::Button("Close script"))
		SwitchScript(nullptr);

	DrawScriptErrors();

	ImGui::Separator();

	// the G / R buttons of the editors move the gizmo, the viewer state is the one place it is kept
	EGFManScriptGizmo gizmo;
	gizmo.globalOffset = m_gizmoGlobalOffset;
	gizmo.mode = m_transformGizmo.GetMode();
	if (IsScriptModelShown())
		gizmo.attachment = GetSelectedTransformName();
	const EGFManScriptGizmo shownGizmo = gizmo;

	if (m_script.DrawUI(gizmo))
		ScriptEdited();

	if (gizmo.globalOffset != shownGizmo.globalOffset || gizmo.attachment != shownGizmo.attachment || gizmo.mode != shownGizmo.mode)
		SetScriptGizmo(gizmo);
}

// the errors of the last preview with their places, the editors below mark the places too
void CState_EGFViewer::DrawScriptErrors()
{
	const Array<EGFScriptError>& errors = m_script.errors;
	if (errors.isEmpty())
		return;

	int numErrors = 0;
	for (const EGFScriptError& error : errors)
		numErrors += !error.warning;
	const int numWarnings = errors.numElem() - numErrors;

	static const ImVec4 s_errorColor(1.0f, 0.4f, 0.4f, 1.0f);
	static const ImVec4 s_warningColor(1.0f, 0.8f, 0.3f, 1.0f);

	ImGui::PushStyleColor(ImGuiCol_Text, numErrors ? s_errorColor : s_warningColor);
	const bool open = ImGui::TreeNodeEx("##scriptErrors", ImGuiTreeNodeFlags_DefaultOpen, "Preview: %d error%s, %d warning%s",
		numErrors, numErrors == 1 ? "" : "s", numWarnings, numWarnings == 1 ? "" : "s");
	ImGui::PopStyleColor();
	if (!open)
		return;

	ImGui::PushTextWrapPos(0.0f);
	for (const EGFScriptError& error : errors)
	{
		EqString place;
		if (error.key.Length())
		{
			place = error.key;
			if (error.element.Length())
				place.AppendFmt(" \"%s\"", error.element.ToCString());
			if (error.field.Length())
				place.AppendFmt(" %s", error.field.ToCString());
			place.Append(": ");
		}
		ImGui::TextColored(error.warning ? s_warningColor : s_errorColor, "%s%s", place.ToCString(), error.message.ToCString());
	}
	ImGui::PopTextWrapPos();
	ImGui::TreePop();
}

void CState_EGFViewer::ScriptEdited()
{
	m_script.modified = true;
	if (egfman_autoPreview.GetBool() && !m_script.IsBase())
		m_autoPreviewTimer = s_autoPreviewDelay;
}

//-------------------------------------------------------------------------------------------------
// Model tab

void CState_EGFViewer::DrawModelTab()
{
	const CEqStudioGeom& geom = *g_viewerModel.m_model;
	const studioHdr_t& studio = geom.GetStudioHdr();
	const int drawnLod = g_viewerModel.GetDrawnLod();

	if (ImGui::CollapsingHeader("Summary", ImGuiTreeNodeFlags_DefaultOpen) && ImGui::BeginTable("##summary", 2, s_inspectorTableFlags))
	{
		// what is drawn now: the enabled body groups at the drawn LOD
		int drawnVertices = 0;
		int drawnTriangles = 0;
		for (int i = 0; i < studio.numBodyGroups; ++i)
		{
			const int meshGroupIdx = (g_viewerModel.m_bodyGroupFlags & (1 << i)) ? inspectorBodyGroupMeshGroup(studio, i, drawnLod) : -1;
			if (meshGroupIdx == -1)
				continue;

			const studioMeshGroupDesc_t* meshGroup = studio.pMeshGroupDesc(meshGroupIdx);
			for (int j = 0; j < meshGroup->numMeshes; ++j)
			{
				drawnVertices += meshGroup->pMesh(j)->numVertices;
				drawnTriangles += inspectorTriangleCount(*meshGroup->pMesh(j));
			}
		}

		const maBox& bbox = geom.GetBoundingBox();
		const maVec3 bboxSize = bbox.GetSize();
		inspectorRow("File", "%s", geom.GetName());
		inspectorRow("Name", "%s", studio.modelName);
		inspectorRow("Version", "%d", studio.version);
		inspectorRow("Bounds min", "%.3f %.3f %.3f", bbox.minPoint.x, bbox.minPoint.y, bbox.minPoint.z);
		inspectorRow("Bounds max", "%.3f %.3f %.3f", bbox.maxPoint.x, bbox.maxPoint.y, bbox.maxPoint.z);
		inspectorRow("Size", "%.3f %.3f %.3f", bboxSize.x, bboxSize.y, bboxSize.z);
		inspectorRow("Drawn", "LOD %d: %d vertices, %d triangles", drawnLod, drawnVertices, drawnTriangles);
		inspectorRow("Mesh groups", "%d", studio.numMeshGroups);
		inspectorRow("Body groups", "%d", studio.numBodyGroups);
		inspectorRow("LODs", "%d (%d LOD models)", studio.numLodParams, studio.numLods);
		inspectorRow("Materials", "%d, %d skins", geom.GetMaterials(0).numElem(), geom.GetSkinCount());
		inspectorRow("Bones", "%d", studio.numBones);
		int numAttachments = 0;
		for (int i = 0; i < studio.numTransforms; ++i)
			numAttachments += studio.pTransform(i)->attachBoneIdx != EGF_INVALID_IDX;
		inspectorRow("Transforms", "%d (%d attachments)", studio.numTransforms, numAttachments);
		inspectorRow("IK chains", "%d", studio.numIKChains);
		ImGui::EndTable();
	}

	if (ImGui::CollapsingHeader("Body groups and LODs", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("LOD");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGuiScaled(90.0f));
		if (ImGui::InputInt("##lod", &m_lod))
			m_lod = maClamp(m_lod, 0, MAX_MODEL_LODS - 1);
		ImGui::SameLine();
		ImGui::Checkbox("override", &m_lodOverride);
		ImGui::SameLine();
		ImGui::TextDisabled(m_lodOverride ? "(the LOD drawn)" : "(added to the distance LOD)");

		// a column per LOD: the mesh group of each body group, the drawn one highlighted
		const int numLods = maClamp(static_cast<int>(studio.numLodParams), 1, MAX_MODEL_LODS);

		// a scrolling table without a height fills the window: the header, the rows and the scroll bar
		const ImGuiStyle& style = ImGui::GetStyle();
		const float rowHeight = ImGui::GetFrameHeight() + style.CellPadding.y * 2.0f;
		const ImVec2 tableSize(0.0f, rowHeight * (studio.numBodyGroups + 1) + style.ScrollbarSize);
		if (ImGui::BeginTable("##bodyGroups", numLods + 1, s_inspectorTableFlags | ImGuiTableFlags_ScrollX, tableSize))
		{
			ImGui::TableSetupColumn("Body group", ImGuiTableColumnFlags_WidthFixed);
			for (int j = 0; j < numLods; ++j)
			{
				EqString header = EqString::Format("LOD %d", j);
				if (j < studio.numLodParams)
				{
					const studioLodParams_t* lodParams = studio.pLodParams(j);
					header.AppendFmt(" %g%s", lodParams->distance, (lodParams->flags & STUDIO_LOD_FLAG_MANUAL) ? " manual" : "");
				}
				ImGui::TableSetupColumn(header, ImGuiTableColumnFlags_WidthFixed);
			}
			ImGui::TableHeadersRow();

			for (int i = 0; i < studio.numBodyGroups; ++i)
			{
				ImGui::PushID(i);
				ImGui::TableNextRow();
				ImGui::TableNextColumn();

				bool enabled = (g_viewerModel.m_bodyGroupFlags & (1 << i)) != 0;
				if (ImGui::Checkbox(studio.pBodyGroups(i)->name, &enabled))
				{
					if (enabled)
						g_viewerModel.m_bodyGroupFlags |= (1 << i);
					else
						g_viewerModel.m_bodyGroupFlags &= ~(1 << i);
				}

				const studioLodModel_t* lodModel = studio.pLodModel(studio.pBodyGroups(i)->lodModelIndex);
				for (int j = 0; j < numLods; ++j)
				{
					ImGui::TableNextColumn();
					if (j == drawnLod && enabled)
						ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, ImGui::GetColorU32(ImGuiCol_HeaderActive));

					const int meshGroupIdx = lodModel->meshIndexes[j];
					if (meshGroupIdx == EGF_INVALID_IDX)
					{
						ImGui::TextDisabled("-");
						continue;
					}

					ImGui::PushID(j);
					if (ImGui::Selectable(EqString::Format("group %d", meshGroupIdx), m_selectedMeshGroup == meshGroupIdx && m_selectedMesh == -1))
					{
						m_selectedMeshGroup = meshGroupIdx;
						m_selectedMesh = -1;
					}
					ImGui::PopID();
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}

		if (geom.GetSkinCount() > 1)
		{
			// skin 0 is the default one, the named skins come from the .skin file
			auto skinLabel = [&geom](int skinIdx) {
				const char* name = geom.GetSkinName(skinIdx);
				return EqString(skinIdx == 0 ? "0: default" : name ? EqString::Format("%d: %s", skinIdx, name) : EqString::Format("%d", skinIdx));
			};

			const int skinIdx = maClamp(g_viewerModel.m_skinIdx, 0, geom.GetSkinCount() - 1);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("Skin");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::BeginCombo("##skin", skinLabel(skinIdx)))
			{
				for (int i = 0; i < geom.GetSkinCount(); ++i)
				{
					if (ImGui::Selectable(skinLabel(i), i == skinIdx))
						g_viewerModel.m_skinIdx = i;
				}
				ImGui::EndCombo();
			}
		}
	}

	if (ImGui::CollapsingHeader("Mesh groups"))
		DrawMeshGroups();

	if (ImGui::CollapsingHeader("Materials"))
		DrawMaterials();
}

void CState_EGFViewer::DrawMeshGroups()
{
	const CEqStudioGeom& geom = *g_viewerModel.m_model;
	const studioHdr_t& studio = geom.GetStudioHdr();

	ImGui::TextDisabled("A selected group or mesh is outlined in the scene");
	for (int i = 0; i < studio.numMeshGroups; ++i)
	{
		const studioMeshGroupDesc_t* meshGroup = studio.pMeshGroupDesc(i);

		int numVertices = 0;
		int numTriangles = 0;
		for (int j = 0; j < meshGroup->numMeshes; ++j)
		{
			numVertices += meshGroup->pMesh(j)->numVertices;
			numTriangles += inspectorTriangleCount(*meshGroup->pMesh(j));
		}

		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (m_selectedMeshGroup == i && m_selectedMesh == -1)
			flags |= ImGuiTreeNodeFlags_Selected;

		const bool open = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<intptr>(i)), flags, "Group %d: %d meshes, %d vertices, %d triangles",
			i, meshGroup->numMeshes, numVertices, numTriangles);
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
		{
			m_selectedMeshGroup = i;
			m_selectedMesh = -1;
		}

		// a mesh group placed by a transform (not written by the compiler yet)
		if (meshGroup->transformIdx < studio.numTransforms)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("on %s", studio.pTransform(meshGroup->transformIdx)->name);
		}

		if (!open)
			continue;

		for (int j = 0; j < meshGroup->numMeshes; ++j)
		{
			const studioMeshDesc_t* mesh = meshGroup->pMesh(j);
			const IMaterialPtr& material = geom.GetMaterial(mesh->materialIndex, maClamp(g_viewerModel.m_skinIdx, 0, maMax(0, geom.GetSkinCount() - 1)));

			ImGui::PushID(j);
			if (ImGui::Selectable(EqString::Format("%d: %s", j, material ? material->GetName() : "-"), m_selectedMeshGroup == i && m_selectedMesh == j))
			{
				m_selectedMeshGroup = i;
				m_selectedMesh = j;
			}
			ImGui::PopID();

			ImGui::Indent();
			ImGui::TextDisabled("%d vertices, %d triangles (%s), %s", mesh->numVertices, inspectorTriangleCount(*mesh),
				mesh->primitiveType == STUDIO_PRIM_TRI_STRIP ? "strip" : "list", inspectorVertexStreams(mesh->vertexType).ToCString());
			ImGui::Unindent();
		}
		ImGui::TreePop();
	}
}

void CState_EGFViewer::DrawMaterials()
{
	const CEqStudioGeom& geom = *g_viewerModel.m_model;
	const studioHdr_t& studio = geom.GetStudioHdr();
	const int skinIdx = maClamp(g_viewerModel.m_skinIdx, 0, maMax(0, geom.GetSkinCount() - 1));
	ArrayCRef<IMaterialPtr> materials = geom.GetMaterials(skinIdx);

	// the skins of the EGF follow the first one; the ones of a .skin file have no EGF names
	ImGui::TextDisabled("Skin %d", skinIdx);
	if (ImGui::BeginTable("##materials", 3, s_inspectorTableFlags))
	{
		ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("EGF name");
		ImGui::TableSetupColumn("Material");
		ImGui::TableHeadersRow();

		const IMaterialPtr errorMaterial = g_studioCache->GetErrorMaterial();
		for (int i = 0; i < materials.numElem(); ++i)
		{
			const int egfIdx = skinIdx * materials.numElem() + i;

			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::Text("%d", i);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(egfIdx < studio.numMaterials ? studio.pMaterial(egfIdx)->materialname : "-");
			ImGui::TableNextColumn();
			if (!materials[i] || materials[i] == errorMaterial)
				ImGui::TextColored(s_inspectorErrorColor, "not found");
			else
				ImGui::TextUnformatted(materials[i]->GetName());
		}
		ImGui::EndTable();
	}

	ImGui::TextUnformatted("Search paths");
	ImGui::Indent();
	for (int i = 0; i < studio.numMaterialSearchPaths; ++i)
		ImGui::Text("'%s'", studio.pMaterialSearchPath(i)->searchPath);
	ImGui::Unindent();
}

//-------------------------------------------------------------------------------------------------
// Skeleton tab

void CState_EGFViewer::DrawSkeletonTab()
{
	const CEqStudioGeom& geom = *g_viewerModel.m_model;
	const studioHdr_t& studio = geom.GetStudioHdr();
	ArrayCRef<StudioJoint> joints = geom.GetJoints();

	if (ImGui::CollapsingHeader("Bones", ImGuiTreeNodeFlags_DefaultOpen))
	{
		if (!studio.numBones)
			ImGui::TextDisabled("No bones");

		for (int i = 0; i < joints.numElem(); ++i)
		{
			if (joints[i].parent == -1)
				DrawBoneTree(i);
		}

		if (g_viewerModel.m_selectedBone >= 0 && g_viewerModel.m_selectedBone < studio.numBones && ImGui::BeginTable("##bone", 2, s_inspectorTableFlags))
		{
			const studioBoneDesc_t* bone = studio.pBone(g_viewerModel.m_selectedBone);
			const maVec3 rotation = bone->rotation * M_RAD2DEG;
			inspectorRow("Bone", "%d: %s", g_viewerModel.m_selectedBone, bone->name);
			inspectorRow("Parent", "%s", inspectorBoneName(studio, bone->parent));
			inspectorRow("Position", "%.3f %.3f %.3f", bone->position.x, bone->position.y, bone->position.z);
			inspectorRow("Rotation", "%.1f %.1f %.1f", rotation.x, rotation.y, rotation.z);
			if (joints.inRange(g_viewerModel.m_selectedBone) && joints[g_viewerModel.m_selectedBone].ikChainId != -1)
				inspectorRow("IK chain", "%s, link %d", studio.pIkChain(joints[g_viewerModel.m_selectedBone].ikChainId)->name, joints[g_viewerModel.m_selectedBone].ikLinkId);
			ImGui::EndTable();
			ImGui::TextDisabled("View > Weights of the selected bone shows its vertices");
		}
	}

	// the attachments are the transforms on a bone, the others are in the model space
	if (ImGui::CollapsingHeader("Transforms", ImGuiTreeNodeFlags_DefaultOpen))
	{
		if (!studio.numTransforms)
			ImGui::TextDisabled("No transforms");

		for (int i = 0; i < studio.numTransforms; ++i)
		{
			const studioTransform_t& transform = g_viewerModel.GetTransform(i);
			const maVec3 position = transform.transform.rows[3].xyz();
			const bool onBone = transform.attachBoneIdx != EGF_INVALID_IDX;

			ImGui::PushID(i);
			if (ImGui::Selectable(EqString::Format("%s (%s%s)%s", transform.name, onBone ? "attachment, bone " : "model", onBone ? inspectorBoneName(studio, transform.attachBoneIdx) : "",
				g_viewerModel.IsTransformEdited(i) ? " *" : ""), g_viewerModel.m_selectedAttachment == i))
			{
				m_transformGizmo.Cancel();
				m_gizmoGlobalOffset = false;
				g_viewerModel.m_selectedAttachment = (g_viewerModel.m_selectedAttachment == i) ? -1 : i;
			}
			ImGui::PopID();
			ImGui::SameLine();
			ImGui::TextDisabled("%.3f %.3f %.3f", position.x, position.y, position.z);
		}

		// the gizmo edits a copy of the transform; the model of the open script sets the attachment of
		// the same name in the script after the drag
		const int selected = g_viewerModel.m_selectedAttachment;
		if (selected >= 0 && selected < studio.numTransforms)
		{
			const maMat4& local = g_viewerModel.GetTransform(selected).transform;
			const maVec3 rotation = EGFManRotationAngles(maMat3(maNormalize(local.rows[0].xyz()), maNormalize(local.rows[1].xyz()), maNormalize(local.rows[2].xyz())));

			if (ImGui::BeginTable("##transform", 2, s_inspectorTableFlags))
			{
				inspectorRow("Position", "%.3f %.3f %.3f", local.rows[3].x, local.rows[3].y, local.rows[3].z);
				inspectorRow("Rotation", "%.1f %.1f %.1f", rotation.x, rotation.y, rotation.z);
				ImGui::EndTable();
			}

			int gizmoMode = static_cast<int>(m_transformGizmo.GetMode());
			ImGui::RadioButton("Move", &gizmoMode, static_cast<int>(EGizmoMode::TRANSLATE));
			ImGui::SameLine();
			ImGui::RadioButton("Rotate", &gizmoMode, static_cast<int>(EGizmoMode::ROTATE));
			if (gizmoMode != static_cast<int>(m_transformGizmo.GetMode()) && !m_transformGizmo.IsDragging())
				m_transformGizmo.SetMode(static_cast<EGizmoMode>(gizmoMode));

			ImGui::SameLine();
			ImGui::BeginDisabled(!g_viewerModel.IsTransformEdited(selected) || m_transformGizmo.IsDragging());
			if (ImGui::Button("Reset"))
				g_viewerModel.ResetTransform(selected);
			ImGui::EndDisabled();

			if (g_viewerModel.IsPhysicsEnabled())
				ImGui::TextDisabled("The gizmo is hidden while physics runs");
			else if (IsScriptModelShown() && m_script.model.FindAttachment(g_viewerModel.GetTransform(selected).name) != -1)
				ImGui::TextDisabled("A drag sets the attachment in the script; Esc cancels a drag");
			else
				ImGui::TextDisabled("Preview only, the edits are not saved; Esc cancels a drag");
		}
	}

	if (ImGui::CollapsingHeader("IK chains"))
	{
		if (!studio.numIKChains)
			ImGui::TextDisabled("No IK chains");

		for (int i = 0; i < studio.numIKChains; ++i)
		{
			const studioIkChain_t* chain = studio.pIkChain(i);
			if (!ImGui::TreeNodeEx(chain->name, ImGuiTreeNodeFlags_SpanAvailWidth, "%s: %d links", chain->name, chain->numLinks))
				continue;

			if (ImGui::BeginTable("##ikLinks", 4, s_inspectorTableFlags))
			{
				ImGui::TableSetupColumn("Bone");
				ImGui::TableSetupColumn("Min");
				ImGui::TableSetupColumn("Max");
				ImGui::TableSetupColumn("Damping");
				ImGui::TableHeadersRow();
				for (int j = 0; j < chain->numLinks; ++j)
				{
					const studioIkLink_t* link = chain->pLink(j);
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					if (ImGui::Selectable(inspectorBoneName(studio, link->bone), g_viewerModel.m_selectedBone == link->bone, ImGuiSelectableFlags_SpanAllColumns))
						g_viewerModel.m_selectedBone = link->bone;
					ImGui::TableNextColumn();
					ImGui::Text("%g %g %g", link->mins.x, link->mins.y, link->mins.z);
					ImGui::TableNextColumn();
					ImGui::Text("%g %g %g", link->maxs.x, link->maxs.y, link->maxs.z);
					ImGui::TableNextColumn();
					ImGui::Text("%g", link->damping);
				}
				ImGui::EndTable();
			}
			ImGui::TreePop();
		}
	}
}

void CState_EGFViewer::DrawBoneTree(int boneIdx)
{
	const CEqStudioGeom& geom = *g_viewerModel.m_model;
	const StudioJoint& joint = geom.GetJoints()[boneIdx];

	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
	if (joint.childs.isEmpty())
		flags |= ImGuiTreeNodeFlags_Leaf;
	if (g_viewerModel.m_selectedBone == boneIdx)
		flags |= ImGuiTreeNodeFlags_Selected;

	const bool open = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<intptr>(boneIdx)), flags, "%s", joint.bone->name);
	if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
		g_viewerModel.m_selectedBone = (g_viewerModel.m_selectedBone == boneIdx) ? -1 : boneIdx;

	if (!open)
		return;

	for (const int childIdx : joint.childs)
		DrawBoneTree(childIdx);
	ImGui::TreePop();
}

//-------------------------------------------------------------------------------------------------
// Motion tab

void CState_EGFViewer::DrawMotionTab()
{
	// the sequence timers play their sequences at once: slot 0 with the weight 1
	// (CAnimatingEGF::RecalcBoneTransforms), the others are blended over it by their weights
	if (ImGui::CollapsingHeader("Sequence timers", ImGuiTreeNodeFlags_DefaultOpen) && ImGui::BeginTable("##timers", 3, s_inspectorTableFlags))
	{
		ImGui::TableSetupColumn("##slot", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("Sequence", ImGuiTableColumnFlags_WidthStretch, 2.0f);
		ImGui::TableSetupColumn("Weight", ImGuiTableColumnFlags_WidthStretch, 1.0f);
		ImGui::TableHeadersRow();

		for (int slot = 0; slot < MAX_SEQUENCE_TIMERS; ++slot)
		{
			MotionTimer& motionTimer = m_motionTimers[slot];
			ImGui::PushID(slot);
			ImGui::TableNextRow();

			// the row selects the timer of the frame and the playback rate
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			const bool playing = motionTimer.selection != -1 && g_viewerModel.IsSequencePlaying(slot);
			if (ImGui::Selectable(EqString::Format("%d%s", slot, playing ? " >" : ""), m_motionSlot == slot, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
				m_motionSlot = slot;

			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::BeginCombo("##sequence", motionTimer.selection != -1 ? m_motionItems[motionTimer.selection].name.ToCString() : "None"))
			{
				int selection = motionTimer.selection;
				if (ImGui::Selectable("None", selection == -1))
					selection = -1;

				for (int i = 0; i < m_motionItems.numElem(); ++i)
				{
					ImGui::PushID(i);
					if (ImGui::Selectable(m_motionItems[i].name.ToCString(), i == motionTimer.selection))
						selection = i;
					ImGui::PopID();
				}
				ImGui::EndCombo();

				if (selection != motionTimer.selection)
				{
					motionTimer.selection = selection;
					m_motionSlot = slot;
					OnSequenceSelected(slot);
				}
			}

			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			float slot0Weight = 1.0f;
			ImGui::BeginDisabled(slot == 0 || motionTimer.selection == -1);
			if (ImGui::SliderFloat("##weight", slot == 0 ? &slot0Weight : &motionTimer.weight, 0.0f, 1.0f, "%.2f"))
				g_viewerModel.SetSequenceBlending(motionTimer.weight, slot);
			ImGui::EndDisabled();
			if (slot == 0 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
				ImGui::SetTooltip("Slot 0 always plays with the weight 1");

			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	// the frame and the playback rate of the selected timer
	const int slot = m_motionSlot;
	MotionTimer& motionTimer = m_motionTimers[slot];
	const AnimPoseController* timeController = motionTimer.selection != -1 ? g_viewerModel.m_sequencesList[motionTimer.selection]->timecontroller : nullptr;
	ImGui::BeginDisabled(motionTimer.selection == -1 || timeController);
	if (ImGui::BeginTable("##playback", 2, ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("##value");

		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();
		ImGui::Text("Frame (%d)", slot);
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::SliderInt("##timeline", &motionTimer.frame, 0, maMax(motionTimer.frameMax, 0)))
			g_viewerModel.SetSequenceTime(motionTimer.frame, slot);
		if (timeController && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("The frame is set by the pose controller '%s'", timeController->desc->name);

		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("FPS");
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(ImGuiScaled(60.0f));
		ImGui::InputText("##fps", motionTimer.framerate, sizeof(motionTimer.framerate), ImGuiInputTextFlags_CharsDecimal);
		ImGui::SameLine();
		if (ImGui::Button("Play"))
		{
			g_viewerModel.ResetSequenceTime(slot);
			g_viewerModel.PlaySequence(slot);
		}
		ImGui::SameLine();
		if (ImGui::Button("Stop"))
			g_viewerModel.StopSequence(slot);

		ImGui::EndTable();
	}
	ImGui::EndDisabled();

	ArrayCRef<AnimPoseController> poseControllers = g_viewerModel.GetPoseControllers();
	if (poseControllers.numElem() && ImGui::CollapsingHeader("Pose controllers", ImGuiTreeNodeFlags_DefaultOpen) && ImGui::BeginTable("##poseControllers", 2, s_inspectorTableFlags))
	{
		ImGui::TableSetupColumn("##name", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
		for (int i = 0; i < poseControllers.numElem(); ++i)
		{
			const posecontroller_t& desc = *poseControllers[i].desc;
			ImGui::PushID(i);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(desc.name);
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			float value = poseControllers[i].value;
			if (ImGui::SliderFloat("##value", &value, desc.blendRange[0], desc.blendRange[1]))
				g_viewerModel.SetPoseControllerValue(i, value);
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	if (m_motionTimers[m_motionSlot].selection != -1 && ImGui::CollapsingHeader("Sequence", ImGuiTreeNodeFlags_DefaultOpen))
		DrawSequenceInfo();

	if (ImGui::CollapsingHeader("Motion packages"))
	{
		const studioHdr_t& studio = g_viewerModel.m_model->GetStudioHdr();
		for (int i = 0; i < studio.numMotionPackages; ++i)
			ImGui::Text("%s (the model)", studio.pPackage(i)->packageName);

		for (const AnimDataProvider& animData : g_viewerModel.GetAnimData())
			ImGui::Text("%s: %d sequences, %d animations", animData.motionData->name.ToCString(), animData.sequences.numElem(), animData.animations.numElem());
	}
}

void CState_EGFViewer::DrawSequenceInfo()
{
	const int slot = m_motionSlot;
	MotionTimer& motionTimer = m_motionTimers[slot];
	const AnimSequence* seq = g_viewerModel.m_sequencesList[motionTimer.selection];
	const sequencedesc_t* desc = seq->desc;
	ArrayCRef<AnimPoseController> poseControllers = g_viewerModel.GetPoseControllers();

	if (ImGui::BeginTable("##sequence", 2, s_inspectorTableFlags))
	{
		EqString flags;
		if (desc->flags & SEQFLAG_LOOP)
			flags.Append("loop ");
		if (desc->flags & SEQFLAG_SLOTBLEND)
			flags.Append("slot blend ");

		inspectorRow("Name", "%s", desc->name);
		inspectorRow("Activity", "%s, slot %d", desc->activity[0] ? desc->activity : "-", desc->activityslot);
		inspectorRow("Flags", "%s", flags.Length() ? flags.ToCString() : "-");
		inspectorRow("Frame rate", "%g", desc->framerate);
		inspectorRow("Transition", "%g s", desc->transitiontime);
		inspectorRow("Time controller", "%s", seq->timecontroller ? seq->timecontroller->desc->name : "-");
		inspectorRow("Pose controller", "%s", poseControllers.inRange(desc->posecontroller) ? poseControllers[desc->posecontroller].desc->name : "-");
		ImGui::EndTable();
	}

	ImGui::TextUnformatted("Animations (weights)");
	ImGui::Indent();
	for (int i = 0; i < desc->numAnimations; ++i)
	{
		if (seq->animations[i])
			ImGui::Text("%d: %s, %d frames", i, seq->animations[i]->desc->name, seq->animations[i]->numFrames);
	}
	ImGui::Unindent();

	if (desc->numSequenceBlends)
	{
		ImGui::TextUnformatted("Layers");
		ImGui::Indent();
		for (int i = 0; i < desc->numSequenceBlends; ++i)
		{
			if (seq->blends[i])
				ImGui::Text("%d: %s", i, seq->blends[i]->desc->name);
		}
		ImGui::Unindent();
	}

	ImGui::TextUnformatted("Events");
	if (!desc->numEvents)
	{
		ImGui::Indent();
		ImGui::TextDisabled("None");
		ImGui::Unindent();
	}
	else if (ImGui::BeginTable("##events", 3, s_inspectorTableFlags))
	{
		// the events the sequence time has passed are highlighted, RaiseSequenceEvents raised them
		const float seqTime = g_viewerModel.GetSequenceTimer(slot).seqTime;

		ImGui::TableSetupColumn("Frame", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("Command");
		ImGui::TableSetupColumn("Parameter");
		ImGui::TableHeadersRow();
		for (int i = 0; i < desc->numEvents; ++i)
		{
			const sequenceevent_t* event = seq->events[i];
			if (!event)
				continue;

			ImGui::TableNextRow();
			if (event->frame <= seqTime)
				ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImGuiCol_Header));
			ImGui::TableNextColumn();
			if (ImGui::Selectable(EqString::Format("%g##event%d", event->frame, i), static_cast<int>(event->frame) == motionTimer.frame, ImGuiSelectableFlags_SpanAllColumns))
			{
				motionTimer.frame = static_cast<int>(event->frame);
				g_viewerModel.SetSequenceTime(event->frame, slot);
			}
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(event->command);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(event->parameter);
		}
		ImGui::EndTable();
	}
}

//-------------------------------------------------------------------------------------------------
// Physics tab

void CState_EGFViewer::DrawRagdollSettings()
{
	const ArrayCRef<StudioJoint> joints = g_viewerModel.m_model->GetJoints();
	int ragdollBone = g_viewerModel.GetRagdollBone();
	float weight = g_viewerModel.GetRagdollWeight();
	bool changed = false;

	const char* boneName = ragdollBone != -1 ? joints[ragdollBone].bone->name : "whole body";
	if (ImGui::BeginCombo("Simulated", boneName))
	{
		if (ImGui::Selectable("whole body", ragdollBone == -1))
		{
			ragdollBone = -1;
			changed = true;
		}

		for (auto [i, joint] : arrayEnumerate(joints))
		{
			const char* jointBoneName = joint.bone->name;
			const bool hasPart = arrayFindIndexF(g_viewerModel.m_model->GetPhysData().joints, [=](const physjoint_t& physJoint) {
				return !CString::CompareCaseIns(physJoint.name, jointBoneName);
			}) != -1;
			if (!hasPart)
				continue;

			if (ImGui::Selectable(jointBoneName, ragdollBone == i))
			{
				ragdollBone = i;
				changed = true;
			}
		}
		ImGui::EndCombo();
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("The bone and the ones below it are simulated, the others follow the animation");

	changed |= ImGui::SliderFloat("Weight", &weight, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Weight of physics in the pose, 0 returns to the animation");

	if (changed)
		g_viewerModel.SetRagdollSimulation(ragdollBone, weight);

	ImGui::SliderFloat("Muscles", &g_viewerModel.m_ragdollMuscles, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Strength with which the falling or hanging body repeats the animation.\n0 is a limp body, the animation stands still under it");

	ImGui::SliderFloat("Extra joint friction", &g_viewerModel.m_ragdollExtraFriction, 0.0f, 0.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Added to the joint friction of the .pod, to try it: a loose body swings for longer, a stiff one falls like a doll.\nThe friction is set in the physics section of the script: jointFriction");

	ImGui::DragFloat("Fade time", &g_viewerModel.m_ragdollFadeTime, 0.01f, 0.0f, 5.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
	ImGui::DragFloat3("Velocity", &g_viewerModel.m_ragdollVelocity.x, 0.1f, -50.0f, 50.0f, "%.1f");
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Velocity of the character added to the motion of the animation by Run and Reset, m/s");
}

void CState_EGFViewer::DrawPhysicsTab()
{
	const StudioPhysData& physData = g_viewerModel.m_model->GetPhysData();

	static const char* s_usageNames[] = { "none", "rigid (compound)", "ragdoll", "dynamic" };
	static const char* s_shapeTypeNames[] = { "concave", "movable concave", "convex" };

	if (m_shapeEditor.IsOpen())
		DrawShapeEditor();

	if (physData.objects.isEmpty())
	{
		ImGui::TextDisabled("No physics objects");
		if (!m_shapeEditor.IsOpen() && ImGui::Button("Make a shape"))
			OpenShapeEditor(-1);
		return;
	}

	ImGui::Text("Usage: %s", physData.usageType >= 0 && physData.usageType < elementsOf(s_usageNames) ? s_usageNames[physData.usageType] : "unknown");
	ImGui::Text("%d objects, %d shapes, %d joints", physData.objects.numElem(), physData.shapes.numElem(), physData.joints.numElem());

	ImGui::TextUnformatted("Simulation");
	ImGui::SameLine();
	if (ImGui::Button(g_viewerModel.IsPhysicsEnabled() ? "Pause" : "Run"))
		g_viewerModel.TogglePhysicsState();
	ImGui::SameLine();
	if (ImGui::Button("Reset"))
		g_viewerModel.ResetPhysics();
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::SliderFloat("##timescale", &m_simTimescale, 0.0f, 2.0f, "timescale %.2f");

	if (g_viewerModel.IsRagdoll() && ImGui::CollapsingHeader("Ragdoll", ImGuiTreeNodeFlags_DefaultOpen))
		DrawRagdollSettings();

	if (ImGui::CollapsingHeader("Objects", ImGuiTreeNodeFlags_DefaultOpen) && ImGui::BeginTable("##physObjects", 4, s_inspectorTableFlags))
	{
		ImGui::TableSetupColumn("Object");
		ImGui::TableSetupColumn("Mass", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("Surface");
		ImGui::TableSetupColumn("Shapes");
		ImGui::TableHeadersRow();

		for (int i = 0; i < physData.objects.numElem(); ++i)
		{
			const physobject_t& desc = physData.objects[i].desc;

			EqString shapes = EqString::Format("%d", desc.numShapes);
			for (int j = 0; j < desc.numShapes; ++j)
			{
				const int shapeType = physData.shapes[desc.shapeIndex[j]].desc.type;
				shapes.AppendFmt("%s%s", j ? ", " : ": ", shapeType >= 0 && shapeType < elementsOf(s_shapeTypeNames) ? s_shapeTypeNames[shapeType] : "?");
			}

			ImGui::PushID(i);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if (ImGui::Selectable(inspectorPhysObjectName(physData, i), g_viewerModel.m_selectedPhysObject == i, ImGuiSelectableFlags_SpanAllColumns))
				g_viewerModel.m_selectedPhysObject = (g_viewerModel.m_selectedPhysObject == i) ? -1 : i;
			ImGui::TableNextColumn();
			ImGui::Text("%g", desc.mass);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(desc.surfaceprops);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(shapes);
			ImGui::PopID();
		}
		ImGui::EndTable();

		if (physData.objects.inRange(g_viewerModel.m_selectedPhysObject) && ImGui::BeginTable("##physObject", 2, s_inspectorTableFlags))
		{
			const physobject_t& desc = physData.objects[g_viewerModel.m_selectedPhysObject].desc;
			inspectorRow("Offset", "%.3f %.3f %.3f", desc.offset.x, desc.offset.y, desc.offset.z);
			inspectorRow("Mass center", "%.3f %.3f %.3f", desc.massCenter.x, desc.massCenter.y, desc.massCenter.z);
			inspectorRow("Body part", "%d", desc.bodyPartId);

			EqString ignored;
			for (int i = 0; i < physData.objects.numElem(); ++i)
			{
				if (desc.IsObjectIgnored(i))
					ignored.AppendFmt("%s%s", ignored.Length() ? ", " : "", inspectorPhysObjectName(physData, i));
			}
			inspectorRow("No collision", "%s", ignored.Length() ? ignored.ToCString() : "-");
			ImGui::EndTable();
			ImGui::TextDisabled("View > Show physics objects draws the others dimmed");

			if (!m_shapeEditor.IsOpen())
			{
				const char* error = GetShapeEditError(g_viewerModel.m_selectedPhysObject);
				ImGui::BeginDisabled(error != nullptr);
				if (ImGui::Button("Edit shape"))
					OpenShapeEditor(g_viewerModel.m_selectedPhysObject);
				ImGui::EndDisabled();
				if (error && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
					ImGui::SetTooltip("%s", error);
			}
		}
	}

	if (physData.joints.numElem() && ImGui::CollapsingHeader("Joints", ImGuiTreeNodeFlags_DefaultOpen) && ImGui::BeginTable("##physJoints", 5, s_inspectorTableFlags))
	{
		ImGui::TableSetupColumn("Joint");
		ImGui::TableSetupColumn("Objects");
		ImGui::TableSetupColumn("Min");
		ImGui::TableSetupColumn("Max");
		ImGui::TableSetupColumn("Friction");
		ImGui::TableHeadersRow();

		for (const physjoint_t& joint : physData.joints)
		{
			const maVec3 minLimit = joint.minLimit * M_RAD2DEG;
			const maVec3 maxLimit = joint.maxLimit * M_RAD2DEG;

			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(joint.name);
			ImGui::TableNextColumn();
			ImGui::Text("%s - %s", inspectorPhysObjectName(physData, joint.objA), inspectorPhysObjectName(physData, joint.objB));
			ImGui::TableNextColumn();
			ImGui::Text("%.0f %.0f %.0f", minLimit.x, minLimit.y, minLimit.z);
			ImGui::TableNextColumn();
			ImGui::Text("%.0f %.0f %.0f", maxLimit.x, maxLimit.y, maxLimit.z);
			ImGui::TableNextColumn();
			ImGui::Text("%.2f", joint.friction);
		}
		ImGui::EndTable();
	}
}

int CState_EGFViewer::FindScriptPhysics(int physObjectIdx) const
{
	const Array<PhysObjectDesc>& physics = m_script.model.physics;
	const StudioPhysData& physData = g_viewerModel.m_model->GetPhysData();

	// an object per section in their order, a section of several objects breaks the order
	if (physics.numElem() == physData.objects.numElem())
		return physObjectIdx;

	const EqString& name = physData.objects[physObjectIdx].name;
	return name.Length() ? arrayFindIndexF(physics, [&](const PhysObjectDesc& desc) { return !desc.name.CompareCaseIns(name); }) : -1;
}

const char* CState_EGFViewer::GetShapeEditError(int physObjectIdx) const
{
	const StudioPhysData& physData = g_viewerModel.m_model->GetPhysData();
	if (physData.usageType == PHYSMODEL_USAGE_RAGDOLL || physData.usageType == PHYSMODEL_USAGE_DYNAMIC)
		return "The shapes of ragdolls can't be edited";

	const physobject_t& object = physData.objects[physObjectIdx].desc;
	for (int i = 0; i < object.numShapes && object.numShapes > 1; ++i)
	{
		if (physData.shapes[object.shapeIndex[i]].desc.type != PHYSSHAPE_TYPE_CONVEX)
			return "A compound object with concave shapes can't be edited";
	}
	if (IsScriptModelShown() && FindScriptPhysics(physObjectIdx) == -1)
		return "The script makes several objects from one physics section, edit its source model";
	return nullptr;
}

void CState_EGFViewer::OpenShapeEditor(int physObjectIdx)
{
	const StudioPhysData& physData = g_viewerModel.m_model->GetPhysData();
	const bool inScript = IsScriptModelShown();

	m_transformGizmo.Cancel();
	m_shapeObjectIdx = physObjectIdx;
	m_shapePhysIdx = -1;
	m_shapeModified = false;

	Array<EGFManShapePart> parts(PP_SL);
	if (physObjectIdx != -1)
	{
		if (inScript)
			m_shapePhysIdx = FindScriptPhysics(physObjectIdx);

		// the compiled shapes have the vertices of every triangle
		bool concave = false;
		const physobject_t& object = physData.objects[physObjectIdx].desc;
		for (int i = 0; i < object.numShapes; ++i)
		{
			const physgeominfo_t& shape = physData.shapes[object.shapeIndex[i]].desc;
			EGFManShapePart& part = parts.append();
			EGFManWeldPoints(physData.vertices, ArrayCRef<int>(physData.indices.ptr() + shape.startIndices, shape.numIndices), part.points, part.indices);
			concave = shape.type != PHYSSHAPE_TYPE_CONVEX;
		}
		m_shapeEditor.Open(parts, concave);
		return;
	}

	// a model without physics starts from its bounds
	Array<maVec3> triangles(PP_SL);
	GetModelTriangles(triangles);
	EGFManShapePart& box = parts.append();
	EGFManMakeBoxShape(triangles, box.points);
	if (!EGFManBuildHullPoints(box.points, box.indices))
	{
		ErrorMsg("The model has no volume to make a shape from");
		return;
	}

	if (inScript)
	{
		if (m_script.model.physics.isEmpty())
			m_script.model.physics.append();
		m_shapePhysIdx = 0;
	}
	m_shapeEditor.Open(parts, false);
	ShapeEdited();
}

void CState_EGFViewer::CloseShapeEditor()
{
	if (!m_shapeEditor.IsOpen())
		return;

	// the last edit may not be taken yet
	if (m_shapeEditor.PopEdited())
		ShapeEdited();

	if (m_shapeModified)
	{
		const EqString message(EqString::Format("Save the edited collision shape of %s?", g_viewerModel.m_model->GetName()));
		const SDL_MessageBoxButtonData buttons[] = {
			{ SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Yes" },
			{ SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No" },
		};

		SDL_MessageBoxData msgBox{};
		msgBox.flags = SDL_MESSAGEBOX_WARNING;
		msgBox.title = "Unsaved collision shape";
		msgBox.message = message.ToCString();
		msgBox.numbuttons = elementsOf(buttons);
		msgBox.buttons = buttons;

		int buttonId = 0;
		if (SDL_ShowMessageBox(&msgBox, &buttonId) == 0 && buttonId == 1)
			SavePhysShape();
	}

	m_shapeEditor.Close();
	m_shapeObjectIdx = -1;
	m_shapePhysIdx = -1;
	m_shapeModified = false;
}

void CState_EGFViewer::ShapeEdited()
{
	if (!IsShapeInScript())
	{
		m_shapeModified = true;
		return;
	}

	Array<EGFManShapePart> parts(PP_SL);
	if (!m_shapeEditor.GetShape(parts))
		return;

	EqString error;
	if (!m_script.SetPhysShape(m_shapePhysIdx, m_shapeEditor.IsConcave(), parts, error))
	{
		ErrorMsg("Can't set the shape of the script: %s", error.ToCString());
		return;
	}
	ScriptEdited();
}

bool CState_EGFViewer::SavePhysShape()
{
	Array<EGFManShapePart> parts(PP_SL);
	if (!m_shapeEditor.GetShape(parts))
	{
		ErrorMsg("The collision shape is empty, it is not saved");
		return false;
	}

	const CEqStudioGeom* model = g_viewerModel.m_model;
	const EqString fileName(fnmPathApplyExt(model->GetName(), s_egfPhysicsObjectExt));
	if (!EGFManSavePhysShape(fileName, model->GetPhysData(), m_shapeObjectIdx, m_shapeEditor.IsConcave() ? PHYSSHAPE_TYPE_CONCAVE : PHYSSHAPE_TYPE_CONVEX, parts))
	{
		ErrorMsg("Can't write %s, see the console", fileName.ToCString());
		return false;
	}
	m_shapeModified = false;
	return true;
}

void CState_EGFViewer::DrawShapeEditor()
{
	// the section may be removed in the Script tab
	if (IsShapeInScript() && !m_script.model.physics.inRange(m_shapePhysIdx))
	{
		CloseShapeEditor();
		return;
	}

	ImGui::SeparatorText("Collision shape");
	ImGui::PushTextWrapPos(0.0f);
	if (IsShapeInScript())
		ImGui::TextDisabled("Source model %s of the script, saved with it", m_script.model.physics[m_shapePhysIdx].model.ToCString());
	else
		ImGui::TextDisabled("Saved into the .pod. If the model has a script, open the script instead: its next compile writes the .pod again");
	ImGui::PopTextWrapPos();

	bool close = false;
	if (IsShapeInScript())
	{
		if (ImGui::Button("Preview (F5)"))
			PreviewScript();
	}
	else
	{
		ImGui::BeginDisabled(!m_shapeModified);
		if (ImGui::Button("Save .pod (Ctrl+S)") && SavePhysShape())
		{
			// the physics runs with the saved shape
			const EqString modelName(g_viewerModel.m_model->GetName());
			const int bodyGroupFlags = g_viewerModel.m_bodyGroupFlags;
			LoadModel(modelName, true);
			RefreshGUI();
			g_viewerModel.m_bodyGroupFlags = bodyGroupFlags;
			m_shapeObjectIdx = maMax(m_shapeObjectIdx, 0);
		}
		ImGui::EndDisabled();
	}
	ImGui::SameLine();
	if (ImGui::Button("Close shape"))
		close = true;

	ImGui::SameLine();
	if (ImGui::Button("Front"))
		SetCameraView(CAMERA_VIEW_FRONT);
	ImGui::SameLine();
	if (ImGui::Button("Side"))
		SetCameraView(CAMERA_VIEW_SIDE);
	ImGui::SameLine();
	if (ImGui::Button("Top"))
		SetCameraView(CAMERA_VIEW_TOP);
	ImGui::SameLine();
	if (ImGui::Button("3D"))
		SetCameraView(CAMERA_VIEW_PERSPECTIVE);

	Array<maVec3> triangles(PP_SL);
	GetModelTriangles(triangles);
	m_shapeEditor.DrawUI(triangles);
	ImGui::Separator();

	if (close)
		CloseShapeEditor();
}

//-------------------------------------------------------------------------------------------------
// Overlays

// a studio mesh moved by the skinning matrices of the current pose, as the renderer draws it
struct InspectorSkinnedVertex
{
	maVec3	position;
	maVec3	normal;
	maVec3	tangent;
	maVec3	binormal;
};

static InspectorSkinnedVertex inspectorSkinVertex(const studioMeshDesc_t& mesh, int vertexIdx, ArrayCRef<maMat4> skinning)
{
	InspectorSkinnedVertex result;
	const maVec3 position = mesh.pPosUvs(vertexIdx)->point;
	const bool hasTBN = mesh.vertexType & STUDIO_VERTFLAG_TBN;
	const studioVertexTBN_t* tbn = hasTBN ? mesh.pTBNs(vertexIdx) : nullptr;

	const studioBoneWeight_t* weights = (mesh.vertexType & STUDIO_VERTFLAG_BONEWEIGHT) ? mesh.pBoneWeight(vertexIdx) : nullptr;
	if (!weights || !weights->numweights || skinning.isEmpty())
	{
		result.position = position;
		result.normal = tbn ? tbn->normal : vec3_zero;
		result.tangent = tbn ? tbn->tangent : vec3_zero;
		result.binormal = tbn ? tbn->binormal : vec3_zero;
		return result;
	}

	result.position = result.normal = result.tangent = result.binormal = vec3_zero;
	for (int i = 0; i < weights->numweights; ++i)
	{
		if (!skinning.inRange(weights->bones[i]))
			continue;

		const maMat4& matrix = skinning[weights->bones[i]];
		const float weight = weights->weight[i];
		result.position += maTransformPoint(position, matrix) * weight;
		if (tbn)
		{
			result.normal += maRotateVector(tbn->normal, matrix) * weight;
			result.tangent += maRotateVector(tbn->tangent, matrix) * weight;
			result.binormal += maRotateVector(tbn->binormal, matrix) * weight;
		}
	}
	return result;
}

// the triangles of a studio mesh as vertex index triples, the strips flipped every second one
template<typename F>
static void inspectorForEachTriangle(const studioMeshDesc_t& mesh, F func)
{
	const uint32* indices = mesh.pVertexIdx(0);
	const bool strip = mesh.primitiveType == STUDIO_PRIM_TRI_STRIP;
	const int numIndices = static_cast<int>(mesh.numIndices);
	for (int k = 0; k + 2 < numIndices; k += strip ? 1 : 3)
	{
		const uint32 a = indices[k], b = indices[k + 1], c = indices[k + 2];
		if (a == b || a == c || b == c)
			continue;

		const bool flip = strip && (k % 2);
		func(flip ? c : a, b, flip ? a : c);
	}
}

static float inspectorBoneWeight(const studioMeshDesc_t& mesh, int vertexIdx, int boneIdx)
{
	if (!(mesh.vertexType & STUDIO_VERTFLAG_BONEWEIGHT))
		return 0.0f;

	const studioBoneWeight_t* weights = mesh.pBoneWeight(vertexIdx);
	float weight = 0.0f;
	for (int i = 0; i < weights->numweights; ++i)
	{
		if (weights->bones[i] == boneIdx)
			weight += weights->weight[i];
	}
	return weight;
}

static ColorRGBA inspectorVertexColor(const studioMeshDesc_t& mesh, int vertexIdx, int display, int boneIdx)
{
	if (display == VERTEX_DISPLAY_WEIGHTS)
	{
		const float weight = inspectorBoneWeight(mesh, vertexIdx, boneIdx);
		return weight > 0.0f ? ColorRGBA(weight, 0.2f, 1.0f - weight, 1.0f) : ColorRGBA(0.15f, 0.15f, 0.15f, 1.0f);
	}

	if (!(mesh.vertexType & STUDIO_VERTFLAG_COLOR))
		return ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f);
	return maColor(mesh.pColor(vertexIdx)->color).v;
}

void CState_EGFViewer::GetModelTriangles(Array<maVec3>& triangles) const
{
	if (!g_viewerModel.m_model)
		return;

	const studioHdr_t& studio = g_viewerModel.m_model->GetStudioHdr();
	for (int i = 0; i < studio.numBodyGroups; ++i)
	{
		const int meshGroupIdx = (g_viewerModel.m_bodyGroupFlags & (1 << i)) ? inspectorBodyGroupMeshGroup(studio, i, 0) : -1;
		if (meshGroupIdx == -1)
			continue;

		const studioMeshGroupDesc_t* meshGroup = studio.pMeshGroupDesc(meshGroupIdx);
		for (int j = 0; j < meshGroup->numMeshes; ++j)
		{
			const studioMeshDesc_t& mesh = *meshGroup->pMesh(j);
			inspectorForEachTriangle(mesh, [&](uint32 a, uint32 b, uint32 c) {
				for (const uint32 vertexIdx : { a, b, c })
					triangles.append(mesh.pPosUvs(vertexIdx)->point);
			});
		}
	}
}

void CState_EGFViewer::RenderOverlays(IGPURenderPassRecorder* rendPassRecorder)
{
	if (!g_viewerModel.m_model)
		return;

	const CEqStudioGeom& geom = *g_viewerModel.m_model;
	const studioHdr_t& studio = geom.GetStudioHdr();
	ArrayCRef<StudioJoint> joints = geom.GetJoints();
	const maMat4* boneMatrices = g_viewerModel.GetBoneMatrices();

	// the matrices of ConvertBoneMatricesToQuaternions: the bind pose to the current one
	Array<maMat4> skinning(PP_SL);
	if (boneMatrices)
	{
		skinning.setNum(joints.numElem());
		for (int i = 0; i < joints.numElem(); ++i)
			skinning[i] = joints[i].invAbsTrans * boneMatrices[i];
	}

	g_matSystem->SetMatrix(MATRIXMODE_WORLD, g_viewerModel.GetWorldMatrix());

	const float vectorLength = maLength(geom.GetBoundingBox().GetSize()) * 0.01f;
	const float colorOffset = vectorLength * 0.05f;		// the colored triangles are moved out of the model surface

	// vertex data of the drawn meshes: the enabled body groups at the drawn LOD
	if (m_vertexDisplay != VERTEX_DISPLAY_NONE)
	{
		const bool lines = m_vertexDisplay == VERTEX_DISPLAY_NORMALS || m_vertexDisplay == VERTEX_DISPLAY_TANGENTS;
		CEGFManOverlay overlay(rendPassRecorder, lines ? PRIM_LINES : PRIM_TRIANGLES, lines ? 2 : 3, !lines);

		for (int i = 0; i < studio.numBodyGroups; ++i)
		{
			const int meshGroupIdx = (g_viewerModel.m_bodyGroupFlags & (1 << i)) ? inspectorBodyGroupMeshGroup(studio, i, g_viewerModel.GetDrawnLod()) : -1;
			if (meshGroupIdx == -1)
				continue;

			const studioMeshGroupDesc_t* meshGroup = studio.pMeshGroupDesc(meshGroupIdx);
			for (int j = 0; j < meshGroup->numMeshes; ++j)
			{
				const studioMeshDesc_t& mesh = *meshGroup->pMesh(j);
				if (lines)
				{
					for (int k = 0; k < mesh.numVertices; ++k)
					{
						const InspectorSkinnedVertex vertex = inspectorSkinVertex(mesh, k, skinning);
						if (m_vertexDisplay == VERTEX_DISPLAY_NORMALS)
						{
							overlay.Vertex(vertex.position, ColorRGBA(0.2f, 1.0f, 0.2f, 1.0f));
							overlay.Vertex(vertex.position + vertex.normal * vectorLength, ColorRGBA(0.2f, 1.0f, 0.2f, 1.0f));
							continue;
						}
						overlay.Vertex(vertex.position, ColorRGBA(1.0f, 0.2f, 0.2f, 1.0f));
						overlay.Vertex(vertex.position + vertex.tangent * vectorLength, ColorRGBA(1.0f, 0.2f, 0.2f, 1.0f));
						overlay.Vertex(vertex.position, ColorRGBA(0.2f, 0.4f, 1.0f, 1.0f));
						overlay.Vertex(vertex.position + vertex.binormal * vectorLength, ColorRGBA(0.2f, 0.4f, 1.0f, 1.0f));
					}
					continue;
				}

				inspectorForEachTriangle(mesh, [&](uint32 a, uint32 b, uint32 c) {
					for (const uint32 vertexIdx : { a, b, c })
					{
						const InspectorSkinnedVertex vertex = inspectorSkinVertex(mesh, vertexIdx, skinning);
						overlay.Vertex(vertex.position + vertex.normal * colorOffset, inspectorVertexColor(mesh, vertexIdx, m_vertexDisplay, g_viewerModel.m_selectedBone));
					}
				});
			}
		}
	}

	// the selected mesh group or mesh outlined, whatever the LOD and the body groups
	if (m_selectedMeshGroup >= 0 && m_selectedMeshGroup < studio.numMeshGroups)
	{
		CEGFManOverlay overlay(rendPassRecorder, PRIM_TRIANGLES, 3, false);
		overlay.SetWireframe();
		const ColorRGBA outlineColor(1.0f, 0.9f, 0.1f, 0.6f);

		const studioMeshGroupDesc_t* meshGroup = studio.pMeshGroupDesc(m_selectedMeshGroup);
		for (int j = 0; j < meshGroup->numMeshes; ++j)
		{
			if (m_selectedMesh != -1 && m_selectedMesh != j)
				continue;

			const studioMeshDesc_t& mesh = *meshGroup->pMesh(j);
			inspectorForEachTriangle(mesh, [&](uint32 a, uint32 b, uint32 c) {
				for (const uint32 vertexIdx : { a, b, c })
					overlay.Vertex(inspectorSkinVertex(mesh, vertexIdx, skinning).position, outlineColor);
			});
		}
	}
}
