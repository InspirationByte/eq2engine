//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - the editing UI of the model and motion script descriptions
//////////////////////////////////////////////////////////////////////////////////

#include <imgui.h>

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "egfman2_filedialog.h"
#include "egfman2_script.h"

static constexpr ImGuiTableFlags s_scriptUITableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;
static constexpr ImGuiTreeNodeFlags s_scriptUITreeFlags = ImGuiTreeNodeFlags_AllowOverlap;
static constexpr int s_scriptUITextLength = 512;
static const ImVec4 s_scriptUIErrorColor(1.0f, 0.4f, 0.4f, 1.0f);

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

// A reference field: the text input and a dropdown of the known names. unknownText (nullptr: not
// validated) is the tooltip of a name the list doesn't have, the name is shown red.
static bool ScriptUIRefInput(const char* id, EqString& value, const Array<EqString>& names, const char* unknownText)
{
	ImGui::PushID(id);
	const float width = ImGui::GetContentRegionAvail().x;
	const bool unknown = unknownText && value.Length() && !EGFManHasName(names, value);

	if (unknown)
		ImGui::PushStyleColor(ImGuiCol_Text, s_scriptUIErrorColor);
	ImGui::SetNextItemWidth(max(1.0f, width - ImGui::GetFrameHeight()));
	bool changed = ScriptUIInput("##value", value);
	if (unknown)
	{
		ImGui::PopStyleColor();
		ImGui::SetItemTooltip("%s", unknownText);
	}

	ImGui::SameLine(0.0f, 0.0f);
	ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(FLT_MAX, ImGui::GetTextLineHeightWithSpacing() * 16.0f));
	if (ImGui::BeginCombo("##names", nullptr, ImGuiComboFlags_NoPreview))
	{
		if (names.isEmpty())
			ImGui::TextDisabled("No names");

		for (const EqString& name : names)
		{
			if (ImGui::Selectable(name, !name.CompareCaseIns(value)))
			{
				value = name;
				changed = true;
			}
		}
		ImGui::EndCombo();
	}
	ImGui::PopID();
	return changed;
}

// a source file field relative to refsDir: the text input, red when the file can't be loaded, and
// the file dialog button
static bool ScriptUIFileInput(const char* id, EqString& value, const EGFManScriptRefs& refs)
{
	ImGui::PushID(id);
	const ImGuiStyle& style = ImGui::GetStyle();
	const float buttonWidth = ImGui::CalcTextSize("...").x + style.FramePadding.x * 2.0f;
	const bool missing = value.Length() && !refs.sources.Get(refs.refsDir, value);

	if (missing)
		ImGui::PushStyleColor(ImGuiCol_Text, s_scriptUIErrorColor);
	ImGui::SetNextItemWidth(max(1.0f, ImGui::GetContentRegionAvail().x - buttonWidth - style.ItemSpacing.x));
	bool changed = ScriptUIInput("##value", value);
	if (missing)
	{
		ImGui::PopStyleColor();
		ImGui::SetItemTooltip("Can't load %s from %s", value.ToCString(), refs.refsDir.ToCString());
	}

	ImGui::SameLine();
	if (ImGui::Button("..."))
	{
		const EqString refsDir(g_fileSystem->GetAbsoluteFullPath(SP_ROOT, refs.refsDir));
		EqString filePath;
		if (FileDialogOpen(filePath, "Select source model", "Source model", "fbx,esx,esm,obj", refsDir))
		{
			// the compiler looks the files up in the source directory
			fnmPathFixSeparators(filePath);
			EqString refsPrefix = refsDir;
			fnmPathFixSeparators(refsPrefix);
			if (refsPrefix.Length() && refsPrefix[refsPrefix.Length() - 1] != CORRECT_PATH_SEPARATOR)
				refsPrefix = EqString::Format("%s%c", refsPrefix.ToCString(), CORRECT_PATH_SEPARATOR);

			if (filePath.Length() > refsPrefix.Length() && !filePath.Left(refsPrefix.Length()).CompareCaseIns(refsPrefix))
				value = filePath.Mid(refsPrefix.Length(), filePath.Length() - refsPrefix.Length());
			else
			{
				MsgWarning("%s is not in the source directory %s\n", filePath.ToCString(), refsDir.ToCString());
				value = filePath;
			}
			changed = true;
		}
	}
	ImGui::PopID();
	return changed;
}

static bool ScriptUIRefCell(const char* id, EqString& value, const Array<EqString>& names, const char* unknownText)
{
	ImGui::TableNextColumn();
	return ScriptUIRefInput(id, value, names, unknownText);
}

static bool ScriptUIRefField(const char* label, EqString& value, const Array<EqString>& names, const char* unknownText)
{
	ScriptUILabel(label);
	return ScriptUIRefInput(label, value, names, unknownText);
}

static bool ScriptUIFileField(const char* label, EqString& value, const EGFManScriptRefs& refs, bool readOnly = false)
{
	ScriptUILabel(label);
	ImGui::BeginDisabled(readOnly);
	const bool changed = ScriptUIFileInput(label, value, refs);
	ImGui::EndDisabled();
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

// a vector field with a button that puts the viewer gizmo on it (G moves, R rotates), the button is
// highlighted while the gizmo is there; gizmoPressed is set when it is pressed
static bool ScriptUIGizmoField(const char* label, Vector3D& value, const char* button, bool active, const char* tooltip, bool& gizmoPressed)
{
	ScriptUILabel(label);
	ImGui::PushID(label);
	const ImGuiStyle& style = ImGui::GetStyle();
	ImGui::SetNextItemWidth(-(ImGui::GetFrameHeight() + style.ItemInnerSpacing.x));
	const bool changed = ScriptUIInput("##value", value);

	ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
	if (active)
		ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
	gizmoPressed = ImGui::Button(button, ImVec2(ImGui::GetFrameHeight(), 0.0f));
	if (active)
		ImGui::PopStyleColor();
	ImGui::SetItemTooltip("%s", tooltip);
	ImGui::PopID();
	return changed;
}

static const char* ScriptUIName(const EqString& name)
{
	return name.Length() ? name.ToCString() : "(unnamed)";
}

//-------------------------------------------------------------------------------------------------

static constexpr const char* s_scriptUIUnknownModel = "No such model in the script";

// the model ref names: the models and the FBX source models
static void ScriptUIModelNames(const ModelScriptDesc& script, Array<EqString>& names)
{
	for (const EGFModelRefDesc& model : script.models)
		EGFManAddUniqueName(names, model.name);

	for (const EGFFBXSourceDesc& source : script.fbxSources)
	{
		for (const EGFFBXModelDesc& model : source.models)
			EGFManAddUniqueName(names, model.name);
	}
}

// the source models the script uses in the order the compiler loads them: the FBX models of the
// FBX sources, the files of the models, the LOD replacements that are files; false when none is loaded
template<typename FUNC>
static bool ScriptUIForEachSourceModel(const ModelScriptDesc& script, const EGFManScriptRefs& refs, const Array<EqString>& modelNames, FUNC func)
{
	bool anyLoaded = false;
	for (const EGFFBXSourceDesc& source : script.fbxSources)
	{
		const EGFManSourceFile* file = refs.sources.Get(refs.refsDir, source.file);
		if (!file)
			continue;

		anyLoaded = true;
		for (const EGFFBXModelDesc& model : source.models)
		{
			for (const EGFManSourceModel& sourceModel : file->models)
			{
				if (!sourceModel.name.CompareCaseIns(model.fbxModel))
					func(sourceModel);
			}
		}
	}

	auto forEachFileModel = [&](const EqString& fileName) {
		const EGFManSourceFile* file = refs.sources.Get(refs.refsDir, fileName);
		if (!file)
			return;

		anyLoaded = true;
		for (const EGFManSourceModel& sourceModel : file->models)
			func(sourceModel);
	};

	for (const EGFModelRefDesc& model : script.models)
	{
		for (const EqString& fileName : model.files)
			forEachFileModel(fileName);
	}

	for (const EGFLodDesc& lod : script.lods)
	{
		for (const EGFLodReplaceDesc& replace : lod.replace)
		{
			if (!EGFManHasName(modelNames, replace.replaceBy))
				forEachFileModel(replace.replaceBy);
		}
	}
	return anyLoaded;
}

// the shape keys of the models of the files; false when none is loaded
static bool ScriptUIFileShapeKeys(const Array<EqString>& fileNames, const EGFManScriptRefs& refs, Array<EqString>& shapeKeys)
{
	bool anyLoaded = false;
	for (const EqString& fileName : fileNames)
	{
		const EGFManSourceFile* file = refs.sources.Get(refs.refsDir, fileName);
		if (!file)
			continue;

		anyLoaded = true;
		for (const EGFManSourceModel& sourceModel : file->models)
		{
			for (const EqString& shapeKey : sourceModel.shapeKeys)
				EGFManAddUniqueName(shapeKeys, shapeKey);
		}
	}
	return anyLoaded;
}

static bool ScriptUIModels(Array<EGFModelRefDesc>& models, const EGFManScriptRefs& refs)
{
	static const char* const s_fileColumns[] = { "##file" };
	const Array<EGFModelRefDesc>& base = refs.base.models;

	return ScriptUITreeList("##models", models,
		[](EGFModelRefDesc& model, int) { return ImGui::TreeNodeEx("##model", s_scriptUITreeFlags, "%s", ScriptUIName(model.name)); },
		[&](EGFModelRefDesc& model, int) {
			Array<EqString> shapeKeys(PP_SL);
			const bool loaded = ScriptUIFileShapeKeys(model.files, refs, shapeKeys);

			bool changed = false;
			if (ScriptUIBeginTable("##fields"))
			{
				changed |= ScriptUIField("Name", model.name, ScriptUIInBase(base, &EGFModelRefDesc::name, model));
				changed |= ScriptUIRefField("Shape by", model.shapeBy, shapeKeys, loaded ? "No such shape key in the files" : nullptr);
				ScriptUILabel("Files");
				changed |= ScriptUIRowList("##files", model.files, s_fileColumns,
					[&](EqString& fileName, int) {
						ImGui::TableNextColumn();
						return ScriptUIFileInput("##file", fileName, refs);
					},
					[](const EqString&) { return nullptr; });
				ImGui::EndTable();
			}
			return changed;
		},
		[&](const EGFModelRefDesc& model) { return ScriptUIInBase(base, &EGFModelRefDesc::name, model) ? s_scriptUIInherited : nullptr; });
}

static bool ScriptUIFBXSources(Array<EGFFBXSourceDesc>& sources, const EGFManScriptRefs& refs)
{
	static const char* const s_modelColumns[] = { "Name", "FBX model", "Shape by" };
	const Array<EGFFBXSourceDesc>& base = refs.base.fbxSources;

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
				changed |= ScriptUIFileField("File", source.file, refs, baseIdx != -1);
				ImGui::EndTable();
			}

			const EGFManSourceFile* file = refs.sources.Get(refs.refsDir, source.file);
			Array<EqString> fbxModelNames(PP_SL);
			if (file)
			{
				for (const EGFManSourceModel& sourceModel : file->models)
					EGFManAddUniqueName(fbxModelNames, sourceModel.name);
			}

			changed |= ScriptUIRowList("##models", source.models, s_modelColumns,
				[&](EGFFBXModelDesc& model, int) {
					const int sourceModelIdx = file ? arrayFindIndexF(file->models, [&](const EGFManSourceModel& sourceModel) { return !sourceModel.name.CompareCaseIns(model.fbxModel); }) : -1;
					const Array<EqString> noShapeKeys(PP_SL);
					const Array<EqString>& shapeKeys = sourceModelIdx != -1 ? file->models[sourceModelIdx].shapeKeys : noShapeKeys;

					bool modelChanged = ScriptUICell("##name", model.name, ScriptUIInBase(baseModels, &EGFFBXModelDesc::name, model));
					modelChanged |= ScriptUIRefCell("##fbxModel", model.fbxModel, fbxModelNames, file ? "No such model in the FBX file" : nullptr);
					modelChanged |= ScriptUIRefCell("##shapeBy", model.shapeBy, shapeKeys, sourceModelIdx != -1 ? "No such shape key in the FBX model" : nullptr);
					return modelChanged;
				},
				[&](const EGFFBXModelDesc& model) { return ScriptUIInBase(baseModels, &EGFFBXModelDesc::name, model) ? s_scriptUIInherited : nullptr; });
			return changed;
		},
		[&](const EGFFBXSourceDesc& source) { return ScriptUIInBase(base, &EGFFBXSourceDesc::file, source) ? s_scriptUIInherited : nullptr; });
}

static bool ScriptUILods(Array<EGFLodDesc>& lods, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	static const char* const s_replaceColumns[] = { "Target", "Replace by" };
	static const char* const s_simplifyColumns[] = { "Target", "Threshold" };

	// the LOD list is written whole, its nested lists are a part of it
	return ScriptUITreeList("##lods", lods,
		[](EGFLodDesc& lod, int index) { return ImGui::TreeNodeEx("##lod", s_scriptUITreeFlags, "LOD %d: %g", index, lod.distance); },
		[&](EGFLodDesc& lod, int) {
			bool changed = false;
			if (ScriptUIBeginTable("##fields"))
			{
				changed |= ScriptUIField("Distance", lod.distance);
				changed |= ScriptUIField("Flag", lod.flag);
				ImGui::EndTable();
			}

			// replaceBy is a model or a source file
			ImGui::TextUnformatted("Replace");
			changed |= ScriptUIRowList("##replace", lod.replace, s_replaceColumns,
				[&](EGFLodReplaceDesc& replace, int) {
					bool rowChanged = ScriptUIRefCell("##target", replace.target, modelNames, s_scriptUIUnknownModel);
					rowChanged |= ScriptUIRefCell("##replaceBy", replace.replaceBy, modelNames, nullptr);
					return rowChanged;
				},
				[](const EGFLodReplaceDesc&) { return nullptr; });

			ImGui::TextUnformatted("Simplify");
			changed |= ScriptUIRowList("##simplify", lod.simplify, s_simplifyColumns,
				[&](EGFLodSimplifyDesc& simplify, int) {
					bool rowChanged = ScriptUIRefCell("##target", simplify.target, modelNames, s_scriptUIUnknownModel);
					rowChanged |= ScriptUICell("##threshold", simplify.threshold);
					return rowChanged;
				},
				[](const EGFLodSimplifyDesc&) { return nullptr; });
			return changed;
		},
		[&](const EGFLodDesc&) { return ScriptUIListRemoveReason(lods, refs.base.lods); });
}

static bool ScriptUIBodyGroups(Array<EGFBodyGroupDesc>& bodyGroups, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	static const char* const s_columns[] = { "Name", "Model" };
	const Array<EGFBodyGroupDesc>& base = refs.base.bodyGroups;

	return ScriptUIRowList("##bodyGroups", bodyGroups, s_columns,
		[&](EGFBodyGroupDesc& bodyGroup, int) {
			bool changed = ScriptUICell("##name", bodyGroup.name, ScriptUIInBase(base, &EGFBodyGroupDesc::name, bodyGroup));
			changed |= ScriptUIRefCell("##model", bodyGroup.model, modelNames, s_scriptUIUnknownModel);
			return changed;
		},
		[&](const EGFBodyGroupDesc& bodyGroup) { return ScriptUIInBase(base, &EGFBodyGroupDesc::name, bodyGroup) ? s_scriptUIInherited : nullptr; });
}

static bool ScriptUISkins(EGFManModelScript& script, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	static const char* const s_columns[] = { "##material" };

	// the default skin: the materials of the source models in the order the compiler finds them;
	// a skin replaces them one by one, the compiler writes the skins into the .skin file of the model
	Array<EqString> materials(PP_SL);
	const bool loaded = ScriptUIForEachSourceModel(script, refs, modelNames, [&materials](const EGFManSourceModel& sourceModel) {
		for (const EqString& material : sourceModel.materials)
			EGFManAddUniqueName(materials, material);
	});

	if (loaded && ImGui::TreeNodeEx("##defaultSkin", ImGuiTreeNodeFlags_None, "Default skin (%d materials)", materials.numElem()))
	{
		ImGui::SetItemTooltip("The materials of the source models, the skins replace them in this order");
		for (int i = 0; i < materials.numElem(); ++i)
			ImGui::TextDisabled("%d: %s", i, materials[i].ToCString());
		ImGui::TreePop();
	}

	Array<EGFSkinDesc>& skins = script.skins;
	const int numSkins = skins.numElem();
	const bool changed = ScriptUITreeList("##skins", skins,
		[&](EGFSkinDesc& skin, int index) {
			const bool countMismatch = loaded && skin.materials.numElem() != materials.numElem();
			if (countMismatch)
				ImGui::PushStyleColor(ImGuiCol_Text, s_scriptUIErrorColor);
			const bool open = ImGui::TreeNodeEx("##skin", s_scriptUITreeFlags, "Skin %d: %s (%d materials)", index + 1, ScriptUIName(skin.name), skin.materials.numElem());
			if (countMismatch)
			{
				ImGui::PopStyleColor();
				ImGui::SetItemTooltip("A skin needs %d materials, one per material of the default skin", materials.numElem());
			}
			return open;
		},
		[&](EGFSkinDesc& skin, int) {
			bool skinChanged = false;
			if (ScriptUIBeginTable("##fields"))
			{
				skinChanged |= ScriptUIField("Name", skin.name);
				ImGui::EndTable();
			}

			skinChanged |= ScriptUIRowList("##materials", skin.materials, s_columns,
				[&](EqString& material, int) { return ScriptUIRefCell("##material", material, materials, nullptr); },
				[](const EqString&) { return nullptr; });
			return skinChanged;
		},
		[&](const EGFSkinDesc&) { return ScriptUIListRemoveReason(skins, refs.base.skins); });

	// a new skin starts as a copy of the default one, named by its index
	if (skins.numElem() > numSkins)
	{
		skins.back().name = EqString::Format("skin%d", skins.numElem());
		skins.back().materials = materials;
	}
	return changed;
}

// the bones of the source models; the text of an unknown bone, nullptr when a source model is not loaded
static const char* ScriptUISourceBones(const ModelScriptDesc& script, const Array<EqString>& modelNames, const EGFManScriptRefs& refs, Array<EqString>& bones)
{
	const bool loaded = ScriptUIForEachSourceModel(script, refs, modelNames, [&bones](const EGFManSourceModel& sourceModel) {
		for (const EqString& bone : sourceModel.bones)
			EGFManAddUniqueName(bones, bone);
	});
	return loaded ? "No such bone in the source models" : nullptr;
}

static bool ScriptUIIKChains(EGFManModelScript& script, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	static const char* const s_dampingColumns[] = { "Bone", "Damping" };
	static const char* const s_limitsColumns[] = { "Bone", "Mins", "Maxs" };
	const Array<EGFIKChainDesc>& base = refs.base.ikChains;

	Array<EqString> bones(PP_SL);
	const char* unknownBone = ScriptUISourceBones(script, modelNames, refs, bones);

	return ScriptUITreeList("##ikChains", script.ikChains,
		[](EGFIKChainDesc& ikChain, int) { return ImGui::TreeNodeEx("##ikChain", s_scriptUITreeFlags, "%s", ScriptUIName(ikChain.name)); },
		[&](EGFIKChainDesc& ikChain, int) {
			bool changed = false;
			if (ScriptUIBeginTable("##fields"))
			{
				changed |= ScriptUIField("Name", ikChain.name, ScriptUIInBase(base, &EGFIKChainDesc::name, ikChain));
				changed |= ScriptUIRefField("Effector", ikChain.effector, bones, unknownBone);
				ImGui::EndTable();
			}

			ImGui::TextUnformatted("Damping");
			changed |= ScriptUIRowList("##damping", ikChain.damping, s_dampingColumns,
				[&](EGFIKDampingDesc& damping, int) {
					bool rowChanged = ScriptUIRefCell("##bone", damping.bone, bones, unknownBone);
					rowChanged |= ScriptUICell("##damping", damping.damping);
					return rowChanged;
				},
				[](const EGFIKDampingDesc&) { return nullptr; });

			ImGui::TextUnformatted("Link limits");
			changed |= ScriptUIRowList("##linkLimits", ikChain.linkLimits, s_limitsColumns,
				[&](EGFIKLimitsDesc& limits, int) {
					bool rowChanged = ScriptUIRefCell("##bone", limits.bone, bones, unknownBone);
					rowChanged |= ScriptUICell("##mins", limits.mins);
					rowChanged |= ScriptUICell("##maxs", limits.maxs);
					return rowChanged;
				},
				[](const EGFIKLimitsDesc&) { return nullptr; });
			return changed;
		},
		[&](const EGFIKChainDesc& ikChain) { return ScriptUIInBase(base, &EGFIKChainDesc::name, ikChain) ? s_scriptUIInherited : nullptr; });
}

// the attachments: a transform in the model space ("none") or in the space of a bone; the viewer
// gizmo sets the position and rotation of the attachment of the shown transform
static bool ScriptUIAttachments(EGFManModelScript& script, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	const Array<EGFAttachmentDesc>& base = refs.base.attachments;

	Array<EqString> bones(PP_SL);
	bones.append("none");
	const char* unknownBone = ScriptUISourceBones(script, modelNames, refs, bones);

	EGFManScriptGizmo& gizmo = refs.gizmo;
	const int numAttachments = script.attachments.numElem();
	const bool changed = ScriptUITreeList("##attachments", script.attachments,
		[](EGFAttachmentDesc& attachment, int) { return ImGui::TreeNodeEx("##attachment", s_scriptUITreeFlags, "%s", ScriptUIName(attachment.name)); },
		[&](EGFAttachmentDesc& attachment, int) {
			bool fieldsChanged = false;
			if (ScriptUIBeginTable("##fields"))
			{
				fieldsChanged |= ScriptUIField("Name", attachment.name, ScriptUIInBase(base, &EGFAttachmentDesc::name, attachment));
				fieldsChanged |= ScriptUIRefField("Bone", attachment.bone, bones, unknownBone);

				// the gizmo on the transform of the attachment in the shown model (a new one after the preview)
				const bool shown = attachment.name.Length() && !gizmo.attachment.CompareCaseIns(attachment.name);
				const EGizmoMode modes[] = { EGizmoMode::TRANSLATE, EGizmoMode::ROTATE };
				bool pressed[2];
				fieldsChanged |= ScriptUIGizmoField("Position", attachment.position, "G", shown && gizmo.mode == modes[0], "Move the attachment with the gizmo", pressed[0]);
				fieldsChanged |= ScriptUIGizmoField("Rotation", attachment.rotation, "R", shown && gizmo.mode == modes[1], "Rotate the attachment with the gizmo", pressed[1]);
				for (int i = 0; i < 2; ++i)
				{
					if (!pressed[i])
						continue;
					const bool active = shown && gizmo.mode == modes[i];
					gizmo.attachment = active ? EqString::EmptyStr : attachment.name;
					gizmo.globalOffset = false;
					gizmo.mode = modes[i];
				}
				ImGui::EndTable();
			}
			return fieldsChanged;
		},
		[&](const EGFAttachmentDesc& attachment) { return ScriptUIInBase(base, &EGFAttachmentDesc::name, attachment) ? s_scriptUIInherited : nullptr; });

	// a new attachment is in the model space
	if (script.attachments.numElem() > numAttachments)
		script.attachments.back().bone = "none";
	return changed;
}

//-------------------------------------------------------------------------------------------------

bool EGFManModelScript::DrawUI(const EGFManScriptRefs& refs)
{
	const ModelScriptDesc& base = refs.base;

	bool changed = false;
	if (ImGui::CollapsingHeader("General", ImGuiTreeNodeFlags_DefaultOpen) && ScriptUIBeginTable("##modelGeneral"))
	{
		changed |= ScriptUIField("Model file", modelFileName);
		changed |= ScriptUIField("Source path", sourcePath);
		changed |= ScriptUIField("Global scale", globalScale);
		bool offsetGizmo = false;
		changed |= ScriptUIGizmoField("Global offset", globalOffset, "G", refs.gizmo.globalOffset, "Move global_offset with the gizmo, the model moves after the preview", offsetGizmo);
		if (offsetGizmo)
		{
			refs.gizmo.globalOffset = !refs.gizmo.globalOffset;
			refs.gizmo.attachment.Clear();
			refs.gizmo.mode = EGizmoMode::TRANSLATE;
		}
		changed |= ScriptUIOptionalBool("No textures", noTextures);
		changed |= ScriptUIOptionalBool("No materials", noMaterials);
		ImGui::EndTable();
	}

	Array<EqString> modelNames(PP_SL);
	ScriptUIModelNames(*this, modelNames);

	if (ImGui::CollapsingHeader("FBX sources"))
		changed |= ScriptUIFBXSources(fbxSources, refs);

	if (ImGui::CollapsingHeader("Models"))
		changed |= ScriptUIModels(models, refs);

	if (ImGui::CollapsingHeader("LODs"))
		changed |= ScriptUILods(lods, modelNames, refs);

	if (ImGui::CollapsingHeader("Body groups"))
		changed |= ScriptUIBodyGroups(bodyGroups, modelNames, refs);

	if (ImGui::CollapsingHeader("Skins"))
		changed |= ScriptUISkins(*this, modelNames, refs);

	if (ImGui::CollapsingHeader("Material paths"))
		changed |= ScriptUIStringList("##materialPaths", materialPaths, base.materialPaths);

	if (ImGui::CollapsingHeader("Motion packages"))
		changed |= ScriptUIStringList("##motionPackages", motionPackages, base.motionPackages);

	if (ImGui::CollapsingHeader("IK chains"))
		changed |= ScriptUIIKChains(*this, modelNames, refs);

	if (ImGui::CollapsingHeader("Attachments"))
		changed |= ScriptUIAttachments(*this, modelNames, refs);

	if (ImGui::CollapsingHeader("Physics"))
	{
		ImGui::TextDisabled("Edited in the script file");
		for (const PhysObjectDesc& physObject : physics)
		{
			const bool unknown = physObject.model.Length() && !EGFManHasName(modelNames, physObject.model);
			if (unknown)
				ImGui::PushStyleColor(ImGuiCol_Text, s_scriptUIErrorColor);
			ImGui::BulletText("%s (model %s)", ScriptUIName(physObject.name), ScriptUIName(physObject.model));
			if (unknown)
				ImGui::PopStyleColor();
		}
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
