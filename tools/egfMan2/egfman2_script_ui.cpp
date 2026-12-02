//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - the editing UI of the model and motion script descriptions
//////////////////////////////////////////////////////////////////////////////////

#include <imgui.h>

#include "core/core_common.h"
#include "egfman2_script.h"

static constexpr ImGuiTableFlags s_scriptUITableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;
static constexpr ImGuiTreeNodeFlags s_scriptUITreeFlags = ImGuiTreeNodeFlags_AllowOverlap;
static constexpr int s_scriptUITextLength = 512;

// why an element can't be removed (see KeyValues WriteDesc)
static constexpr const char* s_scriptUIInherited = "Added by a base script: a derived script can't remove it";
static constexpr const char* s_scriptUIBaseList = "A base script sets this list: a derived script can't make it empty";

// the label column of a row, the next widget fills the value column
static void ScriptUILabel(const char* label)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(label);
	ImGui::TableNextColumn();
	ImGui::SetNextItemWidth(-FLT_MIN);
}

static bool ScriptUIBeginTable(const char* id)
{
	if (!ImGui::BeginTable(id, 2, s_scriptUITableFlags))
		return false;

	ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 8.0f);
	ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
	return true;
}

static bool ScriptUIInput(const char* id, EqString& value)
{
	char buffer[s_scriptUITextLength];
	strncpy(buffer, value.ToCString(), sizeof(buffer) - 1);
	buffer[sizeof(buffer) - 1] = 0;

	if (!ImGui::InputText(id, buffer, sizeof(buffer)))
		return false;

	value = buffer;
	return true;
}

static bool ScriptUIInput(const char* id, float& value)
{
	return ImGui::DragFloat(id, &value, 0.01f);
}

static bool ScriptUIInput(const char* id, Vector3D& value)
{
	return ImGui::DragFloat3(id, &value.x, 0.01f);
}

// a labelled row of a ScriptUIBeginTable table
template<typename T>
static bool ScriptUIField(const char* label, T& value)
{
	ScriptUILabel(label);
	ImGui::PushID(label);
	const bool changed = ScriptUIInput("##value", value);
	ImGui::PopID();
	return changed;
}

// a field that can't be edited, the id of an inherited element
template<typename T>
static bool ScriptUIField(const char* label, T& value, bool readOnly)
{
	ImGui::BeginDisabled(readOnly);
	const bool changed = ScriptUIField(label, value);
	ImGui::EndDisabled();
	return changed;
}

// a cell of a ScriptUIRowList row
template<typename T>
static bool ScriptUICell(const char* id, T& value, bool readOnly = false)
{
	ImGui::TableNextColumn();
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::BeginDisabled(readOnly);
	const bool changed = ScriptUIInput(id, value);
	ImGui::EndDisabled();
	return changed;
}

// an optional flag: not set (the compiler default), yes or no
static bool ScriptUIOptionalBool(const char* label, KVOptional<bool>& value)
{
	static const char* const s_optionalBoolNames[] = { "default", "yes", "no" };

	ScriptUILabel(label);
	int item = value.set ? (value.value ? 1 : 2) : 0;

	ImGui::PushID(label);
	const bool changed = ImGui::Combo("##value", &item, s_optionalBoolNames, elementsOf(s_optionalBoolNames));
	ImGui::PopID();

	if (changed)
	{
		value.set = item != 0;
		value.value = item == 1;
	}
	return changed;
}

// the remove button of a list element, disabled with the reason in the tooltip
static bool ScriptUIRemoveButton(const char* reason)
{
	ImGui::BeginDisabled(reason != nullptr);
	const bool pressed = ImGui::SmallButton("Remove");
	ImGui::EndDisabled();
	if (reason && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", reason);
	return pressed;
}

// removes the element picked during the drawing and appends a new one
template<typename T>
static bool ScriptUIApplyListEdit(Array<T>& list, int removeIdx)
{
	bool changed = false;
	if (removeIdx != -1)
	{
		list.removeIndex(removeIdx);
		changed = true;
	}

	if (ImGui::SmallButton("Add"))
	{
		list.append();
		changed = true;
	}
	return changed;
}

template<typename T, typename ID>
static bool ScriptUIInBase(const Array<T>& base, ID T::*idField, const T& element)
{
	return arrayFindIndexF(base, [&](const T& baseElement) { return baseElement.*idField == element.*idField; }) != -1;
}

// a list not keyed by id is written whole, only making it empty is lost when the base sets it
template<typename T>
static const char* ScriptUIListRemoveReason(const Array<T>& list, const Array<T>& base)
{
	return list.numElem() == 1 && base.numElem() ? s_scriptUIBaseList : nullptr;
}

// a table row per element; drawRow(element, index) draws a cell per column
template<typename T, int N, typename DRAW, typename REASON>
static bool ScriptUIRowList(const char* id, Array<T>& list, const char* const (&columns)[N], DRAW drawRow, REASON removeReason)
{
	bool changed = false;
	int removeIdx = -1;

	ImGui::PushID(id);
	if (list.numElem() && ImGui::BeginTable("##rows", N + 1, s_scriptUITableFlags))
	{
		for (const char* column : columns)
			ImGui::TableSetupColumn(column, ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("##remove", ImGuiTableColumnFlags_WidthFixed);
		if (N > 1)
			ImGui::TableHeadersRow();

		for (int i = 0; i < list.numElem(); ++i)
		{
			ImGui::PushID(i);
			ImGui::TableNextRow();
			changed |= drawRow(list[i], i);

			ImGui::TableNextColumn();
			if (ScriptUIRemoveButton(removeReason(list[i])))
				removeIdx = i;
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	changed |= ScriptUIApplyListEdit(list, removeIdx);
	ImGui::PopID();
	return changed;
}

// a list of strings, not keyed
static bool ScriptUIStringList(const char* id, Array<EqString>& list, const Array<EqString>& base)
{
	static const char* const s_columns[] = { "##value" };
	return ScriptUIRowList(id, list, s_columns,
		[](EqString& value, int) { return ScriptUICell("##value", value); },
		[&](const EqString&) { return ScriptUIListRemoveReason(list, base); });
}

// a tree node per element: openNode(element, index) draws the node and returns whether it is open,
// drawElement(element, index) draws the open node
template<typename T, typename OPEN, typename DRAW, typename REASON>
static bool ScriptUITreeList(const char* id, Array<T>& list, OPEN openNode, DRAW drawElement, REASON removeReason)
{
	bool changed = false;
	int removeIdx = -1;

	ImGui::PushID(id);
	for (int i = 0; i < list.numElem(); ++i)
	{
		ImGui::PushID(i);
		const bool open = openNode(list[i], i);
		ImGui::SameLine();
		if (ScriptUIRemoveButton(removeReason(list[i])))
			removeIdx = i;

		if (open)
		{
			changed |= drawElement(list[i], i);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	changed |= ScriptUIApplyListEdit(list, removeIdx);
	ImGui::PopID();
	return changed;
}

static const char* ScriptUIName(const EqString& name)
{
	return name.Length() ? name.ToCString() : "(unnamed)";
}

//-------------------------------------------------------------------------------------------------

static bool ScriptUIModels(Array<EGFModelRefDesc>& models, const Array<EGFModelRefDesc>& base)
{
	return ScriptUITreeList("##models", models,
		[](EGFModelRefDesc& model, int) { return ImGui::TreeNodeEx("##model", s_scriptUITreeFlags, "%s", ScriptUIName(model.name)); },
		[&](EGFModelRefDesc& model, int) {
			bool changed = false;
			if (ScriptUIBeginTable("##fields"))
			{
				changed |= ScriptUIField("Name", model.name, ScriptUIInBase(base, &EGFModelRefDesc::name, model));
				changed |= ScriptUIField("Shape by", model.shapeBy);
				ScriptUILabel("Files");
				changed |= ScriptUIStringList("##files", model.files, Array<EqString>(PP_SL));
				ImGui::EndTable();
			}
			return changed;
		},
		[&](const EGFModelRefDesc& model) { return ScriptUIInBase(base, &EGFModelRefDesc::name, model) ? s_scriptUIInherited : nullptr; });
}

static bool ScriptUIFBXSources(Array<EGFFBXSourceDesc>& sources, const Array<EGFFBXSourceDesc>& base)
{
	static const char* const s_modelColumns[] = { "Name", "FBX model", "Shape by" };

	return ScriptUITreeList("##fbxSources", sources,
		[](EGFFBXSourceDesc& source, int) { return ImGui::TreeNodeEx("##source", s_scriptUITreeFlags, "%s", ScriptUIName(source.file)); },
		[&](EGFFBXSourceDesc& source, int) {
			// the models of a base source are merged by name
			const int baseIdx = arrayFindIndexF(base, [&](const EGFFBXSourceDesc& baseSource) { return baseSource.file == source.file; });
			const Array<EGFFBXModelDesc> noModels(PP_SL);
			const Array<EGFFBXModelDesc>& baseModels = baseIdx != -1 ? base[baseIdx].models : noModels;

			bool changed = false;
			if (ScriptUIBeginTable("##fields"))
			{
				changed |= ScriptUIField("File", source.file, baseIdx != -1);
				ImGui::EndTable();
			}

			changed |= ScriptUIRowList("##models", source.models, s_modelColumns,
				[&](EGFFBXModelDesc& model, int) {
					bool modelChanged = ScriptUICell("##name", model.name, ScriptUIInBase(baseModels, &EGFFBXModelDesc::name, model));
					modelChanged |= ScriptUICell("##fbxModel", model.fbxModel);
					modelChanged |= ScriptUICell("##shapeBy", model.shapeBy);
					return modelChanged;
				},
				[&](const EGFFBXModelDesc& model) { return ScriptUIInBase(baseModels, &EGFFBXModelDesc::name, model) ? s_scriptUIInherited : nullptr; });
			return changed;
		},
		[&](const EGFFBXSourceDesc& source) { return ScriptUIInBase(base, &EGFFBXSourceDesc::file, source) ? s_scriptUIInherited : nullptr; });
}

static bool ScriptUILods(Array<EGFLodDesc>& lods, const Array<EGFLodDesc>& base)
{
	static const char* const s_replaceColumns[] = { "Target", "Replace by" };
	static const char* const s_simplifyColumns[] = { "Target", "Threshold" };

	// the LOD list is written whole, its nested lists are a part of it
	return ScriptUITreeList("##lods", lods,
		[](EGFLodDesc& lod, int index) { return ImGui::TreeNodeEx("##lod", s_scriptUITreeFlags, "LOD %d: %g", index, lod.distance); },
		[](EGFLodDesc& lod, int) {
			bool changed = false;
			if (ScriptUIBeginTable("##fields"))
			{
				changed |= ScriptUIField("Distance", lod.distance);
				changed |= ScriptUIField("Flag", lod.flag);
				ImGui::EndTable();
			}

			ImGui::TextUnformatted("Replace");
			changed |= ScriptUIRowList("##replace", lod.replace, s_replaceColumns,
				[](EGFLodReplaceDesc& replace, int) {
					bool rowChanged = ScriptUICell("##target", replace.target);
					rowChanged |= ScriptUICell("##replaceBy", replace.replaceBy);
					return rowChanged;
				},
				[](const EGFLodReplaceDesc&) { return nullptr; });

			ImGui::TextUnformatted("Simplify");
			changed |= ScriptUIRowList("##simplify", lod.simplify, s_simplifyColumns,
				[](EGFLodSimplifyDesc& simplify, int) {
					bool rowChanged = ScriptUICell("##target", simplify.target);
					rowChanged |= ScriptUICell("##threshold", simplify.threshold);
					return rowChanged;
				},
				[](const EGFLodSimplifyDesc&) { return nullptr; });
			return changed;
		},
		[&](const EGFLodDesc&) { return ScriptUIListRemoveReason(lods, base); });
}

static bool ScriptUIBodyGroups(Array<EGFBodyGroupDesc>& bodyGroups, const Array<EGFBodyGroupDesc>& base)
{
	static const char* const s_columns[] = { "Name", "Model" };

	return ScriptUIRowList("##bodyGroups", bodyGroups, s_columns,
		[&](EGFBodyGroupDesc& bodyGroup, int) {
			bool changed = ScriptUICell("##name", bodyGroup.name, ScriptUIInBase(base, &EGFBodyGroupDesc::name, bodyGroup));
			changed |= ScriptUICell("##model", bodyGroup.model);
			return changed;
		},
		[&](const EGFBodyGroupDesc& bodyGroup) { return ScriptUIInBase(base, &EGFBodyGroupDesc::name, bodyGroup) ? s_scriptUIInherited : nullptr; });
}

static bool ScriptUISkins(Array<Array<EqString>>& skins, const Array<Array<EqString>>& base)
{
	// the skin list is written whole, a skin has a material per model material in their order
	return ScriptUITreeList("##skins", skins,
		[](Array<EqString>& skin, int index) { return ImGui::TreeNodeEx("##skin", s_scriptUITreeFlags, "Skin %d (%d materials)", index, skin.numElem()); },
		[](Array<EqString>& skin, int) { return ScriptUIStringList("##materials", skin, Array<EqString>(PP_SL)); },
		[&](const Array<EqString>&) { return ScriptUIListRemoveReason(skins, base); });
}

static bool ScriptUIIKChains(Array<EGFIKChainDesc>& ikChains, const Array<EGFIKChainDesc>& base)
{
	static const char* const s_dampingColumns[] = { "Bone", "Damping" };
	static const char* const s_limitsColumns[] = { "Bone", "Mins", "Maxs" };

	return ScriptUITreeList("##ikChains", ikChains,
		[](EGFIKChainDesc& ikChain, int) { return ImGui::TreeNodeEx("##ikChain", s_scriptUITreeFlags, "%s", ScriptUIName(ikChain.name)); },
		[&](EGFIKChainDesc& ikChain, int) {
			bool changed = false;
			if (ScriptUIBeginTable("##fields"))
			{
				changed |= ScriptUIField("Name", ikChain.name, ScriptUIInBase(base, &EGFIKChainDesc::name, ikChain));
				changed |= ScriptUIField("Effector", ikChain.effector);
				ImGui::EndTable();
			}

			ImGui::TextUnformatted("Damping");
			changed |= ScriptUIRowList("##damping", ikChain.damping, s_dampingColumns,
				[](EGFIKDampingDesc& damping, int) {
					bool rowChanged = ScriptUICell("##bone", damping.bone);
					rowChanged |= ScriptUICell("##damping", damping.damping);
					return rowChanged;
				},
				[](const EGFIKDampingDesc&) { return nullptr; });

			ImGui::TextUnformatted("Link limits");
			changed |= ScriptUIRowList("##linkLimits", ikChain.linkLimits, s_limitsColumns,
				[](EGFIKLimitsDesc& limits, int) {
					bool rowChanged = ScriptUICell("##bone", limits.bone);
					rowChanged |= ScriptUICell("##mins", limits.mins);
					rowChanged |= ScriptUICell("##maxs", limits.maxs);
					return rowChanged;
				},
				[](const EGFIKLimitsDesc&) { return nullptr; });
			return changed;
		},
		[&](const EGFIKChainDesc& ikChain) { return ScriptUIInBase(base, &EGFIKChainDesc::name, ikChain) ? s_scriptUIInherited : nullptr; });
}

//-------------------------------------------------------------------------------------------------

bool EGFManModelScript::DrawUI(const ModelScriptDesc& base)
{
	bool changed = false;
	if (ImGui::CollapsingHeader("General", ImGuiTreeNodeFlags_DefaultOpen) && ScriptUIBeginTable("##modelGeneral"))
	{
		changed |= ScriptUIField("Model file", modelFileName);
		changed |= ScriptUIField("Source path", sourcePath);
		changed |= ScriptUIField("Global scale", globalScale);
		changed |= ScriptUIField("Global offset", globalOffset);
		changed |= ScriptUIOptionalBool("No textures", noTextures);
		changed |= ScriptUIOptionalBool("No materials", noMaterials);
		ImGui::EndTable();
	}

	if (ImGui::CollapsingHeader("FBX sources"))
		changed |= ScriptUIFBXSources(fbxSources, base.fbxSources);

	if (ImGui::CollapsingHeader("Models"))
		changed |= ScriptUIModels(models, base.models);

	if (ImGui::CollapsingHeader("LODs"))
		changed |= ScriptUILods(lods, base.lods);

	if (ImGui::CollapsingHeader("Body groups"))
		changed |= ScriptUIBodyGroups(bodyGroups, base.bodyGroups);

	if (ImGui::CollapsingHeader("Skins"))
		changed |= ScriptUISkins(materialGroups, base.materialGroups);

	if (ImGui::CollapsingHeader("Material paths"))
		changed |= ScriptUIStringList("##materialPaths", materialPaths, base.materialPaths);

	if (ImGui::CollapsingHeader("Motion packages"))
		changed |= ScriptUIStringList("##motionPackages", motionPackages, base.motionPackages);

	if (ImGui::CollapsingHeader("IK chains"))
		changed |= ScriptUIIKChains(ikChains, base.ikChains);

	if (ImGui::CollapsingHeader("Physics"))
	{
		ImGui::TextDisabled("Edited in the script file");
		for (const PhysObjectDesc& physObject : physics)
			ImGui::BulletText("%s (model %s)", ScriptUIName(physObject.name), ScriptUIName(physObject.model));
	}
	return changed;
}

bool EGFManMotionScript::DrawUI()
{
	bool changed = false;
	if (ImGui::CollapsingHeader("General", ImGuiTreeNodeFlags_DefaultOpen) && ScriptUIBeginTable("##motionGeneral"))
	{
		changed |= ScriptUIField("Package", package);
		changed |= ScriptUIField("Model", model);
		changed |= ScriptUIField("FBX source", fbxSource.file);
		changed |= ScriptUIField("Mesh filter", fbxSource.meshFilter);
		ImGui::EndTable();
	}
	return changed;
}
