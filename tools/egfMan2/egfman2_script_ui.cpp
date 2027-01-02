//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - the editing UI of the model and motion script descriptions
//////////////////////////////////////////////////////////////////////////////////

#include <imgui.h>

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "animating/anim_activity.h"
#include "animating/anim_events.h"
#include "animating/Animating.h"
#include "egf/dsm_esm_loader.h"
#include "egfman2_filedialog.h"
#include "egfman2_script.h"

static constexpr ImGuiTableFlags s_scriptUITableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;
static constexpr ImGuiTreeNodeFlags s_scriptUITreeFlags = ImGuiTreeNodeFlags_AllowOverlap;
static constexpr int s_scriptUITextLength = 512;
static const ImVec4 s_scriptUIErrorColor(1.0f, 0.4f, 0.4f, 1.0f);
static const ImVec4 s_scriptUIWarningColor(1.0f, 0.8f, 0.3f, 1.0f);

// The compile errors the editors are drawn with: a section header counts the errors of its script
// key, a tree node of a list element is the place of its errors (scriptUIErrorNode) until the next
// node or header, a field label is red when an error of the place names its field.
struct ScriptUIErrors
{
	const Array<EGFScriptError>*	errors{ nullptr };
	const char*						key{ nullptr };		// nullptr: the top level of the script
	EqString						element;
};
static ScriptUIErrors s_scriptUIErrors;

// letters and digits lowercased: the labels name the script keys ("Shape by", shapeBy)
static bool scriptUIErrorNameMatch(const char* name, const char* key)
{
	for (;;)
	{
		while (*name && !CType::IsAlphaNumeric(*name))
			++name;
		while (*key && !CType::IsAlphaNumeric(*key))
			++key;
		if (!*name || !*key)
			return !*name && !*key;
		if (CType::LowerChar(*name) != CType::LowerChar(*key))
			return false;
		++name;
		++key;
	}
}

// the key is one of the comma-separated keys
static bool scriptUIKeyIn(const EqString& key, const char* keys)
{
	for (const char* k = keys; *k; )
	{
		const char* end = strchr(k, ',');
		const int length = end ? int(end - k) : int(strlen(k));
		if (key.Length() == length && !CString::CompareCaseIns(key, length, k, length))
			return true;
		if (!end)
			break;
		k = end + 1;
	}
	return false;
}

// the errors of the script keys (and the element, nullptr: of every element); warnings are counted
// apart
static void scriptUICountErrors(const char* key, const char* element, int& numErrors, int& numWarnings)
{
	numErrors = numWarnings = 0;
	if (!s_scriptUIErrors.errors)
		return;

	for (const EGFScriptError& error : *s_scriptUIErrors.errors)
	{
		if (!scriptUIKeyIn(error.key, key) || (element && error.element.CompareCaseIns(element)))
			continue;
		(error.warning ? numWarnings : numErrors)++;
	}
}

// the color of the text with the errors, false when there are none
static bool scriptUIPushErrorColor(int numErrors, int numWarnings)
{
	if (!numErrors && !numWarnings)
		return false;
	ImGui::PushStyleColor(ImGuiCol_Text, numErrors ? s_scriptUIErrorColor : s_scriptUIWarningColor);
	return true;
}

// the messages of the errors at the place (field nullptr: every field) as lines of the tooltip
static void scriptUIErrorLines(const char* key, const char* element, const char* field)
{
	for (const EGFScriptError& error : *s_scriptUIErrors.errors)
	{
		if (key && !scriptUIKeyIn(error.key, key))
			continue;
		if (element && error.element.CompareCaseIns(element))
			continue;
		if (field && !scriptUIErrorNameMatch(field, error.field))
			continue;
		ImGui::TextColored(error.warning ? s_scriptUIWarningColor : s_scriptUIErrorColor, "%s", error.message.ToCString());
	}
}

// a section header with the error count of its script key; the elements of the section set their places
static bool scriptUIHeader(const char* label, const char* key, ImGuiTreeNodeFlags flags = 0)
{
	s_scriptUIErrors.key = nullptr;
	s_scriptUIErrors.element.Clear();

	int numErrors, numWarnings;
	scriptUICountErrors(key, nullptr, numErrors, numWarnings);

	EqString text(label);
	if (numErrors)
		text.AppendFmt(" (%d error%s)", numErrors, numErrors > 1 ? "s" : "");
	else if (numWarnings)
		text.AppendFmt(" (%d warning%s)", numWarnings, numWarnings > 1 ? "s" : "");
	text.AppendFmt("###%s", label);

	const bool colored = scriptUIPushErrorColor(numErrors, numWarnings);
	const bool open = ImGui::CollapsingHeader(text, flags);
	if (colored)
	{
		ImGui::PopStyleColor();
		if (ImGui::BeginItemTooltip())
		{
			scriptUIErrorLines(key, nullptr, nullptr);
			ImGui::EndTooltip();
		}
	}
	return open;
}

// the tree node of a list element, the place of the errors of its fields; the messages of the
// element are shown at the top of the open node
static bool scriptUIErrorNode(const char* id, const char* key, const char* element, const char* fmt, ...) ATTRIB_FORMAT_PRINTF(4, 5);
static bool scriptUIErrorNode(const char* id, const char* key, const char* element, const char* fmt, ...)
{
	s_scriptUIErrors.key = key;
	s_scriptUIErrors.element = element;

	int numErrors, numWarnings;
	scriptUICountErrors(key, element, numErrors, numWarnings);

	const bool colored = scriptUIPushErrorColor(numErrors, numWarnings);
	va_list args;
	va_start(args, fmt);
	const bool open = ImGui::TreeNodeExV(id, s_scriptUITreeFlags, fmt, args);
	va_end(args);
	if (colored)
	{
		ImGui::PopStyleColor();
		if (ImGui::BeginItemTooltip())
		{
			scriptUIErrorLines(key, element, nullptr);
			ImGui::EndTooltip();
		}
	}

	if (open && colored)
	{
		ImGui::PushTextWrapPos(0.0f);
		scriptUIErrorLines(key, element, nullptr);
		ImGui::PopTextWrapPos();
	}
	return open;
}

// why an element can't be removed (see KeyValues WriteDesc)
static constexpr const char* s_scriptUIInherited = "Added by a base script: a derived script can't remove it";
static constexpr const char* s_scriptUIBaseList = "A base script sets this list: a derived script can't make it empty";

// the label column of a row, the next widget fills the value column. "Label###key" names the
// script key of the field when the label does not; the label is red when a compile error of the
// place (ScriptUIErrors) names the field
static void scriptUILabel(const char* label)
{
	const char* keySeparator = strstr(label, "###");
	const char* labelEnd = keySeparator ? keySeparator : label + strlen(label);
	const EqString fieldKey = keySeparator ? EqString(keySeparator + 3) : EqString(label, int(labelEnd - label));

	// a field of an element names the error field, a top level field the error key
	int numErrors = 0, numWarnings = 0;
	if (s_scriptUIErrors.errors)
	{
		for (const EGFScriptError& error : *s_scriptUIErrors.errors)
		{
			const bool match = s_scriptUIErrors.key
				? !error.key.CompareCaseIns(s_scriptUIErrors.key) && !error.element.CompareCaseIns(s_scriptUIErrors.element) && scriptUIErrorNameMatch(fieldKey, error.field)
				: error.element.Length() == 0 && scriptUIErrorNameMatch(fieldKey, error.key);
			if (match)
				(error.warning ? numWarnings : numErrors)++;
		}
	}

	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::AlignTextToFramePadding();
	const bool colored = scriptUIPushErrorColor(numErrors, numWarnings);
	ImGui::TextUnformatted(label, labelEnd);
	if (colored)
	{
		ImGui::PopStyleColor();
		if (ImGui::BeginItemTooltip())
		{
			for (const EGFScriptError& error : *s_scriptUIErrors.errors)
			{
				const bool match = s_scriptUIErrors.key
					? !error.key.CompareCaseIns(s_scriptUIErrors.key) && !error.element.CompareCaseIns(s_scriptUIErrors.element) && scriptUIErrorNameMatch(fieldKey, error.field)
					: error.element.Length() == 0 && scriptUIErrorNameMatch(fieldKey, error.key);
				if (match)
					ImGui::TextColored(error.warning ? s_scriptUIWarningColor : s_scriptUIErrorColor, "%s", error.message.ToCString());
			}
			ImGui::EndTooltip();
		}
	}
	ImGui::TableNextColumn();
	ImGui::SetNextItemWidth(-FLT_MIN);
}

static bool scriptUIBeginTable(const char* id)
{
	if (!ImGui::BeginTable(id, 2, s_scriptUITableFlags))
		return false;

	ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 8.0f);
	ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
	return true;
}

static bool scriptUIInput(const char* id, EqString& value)
{
	char buffer[s_scriptUITextLength];
	strncpy(buffer, value.ToCString(), sizeof(buffer) - 1);
	buffer[sizeof(buffer) - 1] = 0;

	if (!ImGui::InputText(id, buffer, sizeof(buffer)))
		return false;

	value = buffer;
	return true;
}

static bool scriptUIInput(const char* id, float& value)
{
	return ImGui::DragFloat(id, &value, 0.01f);
}

static bool scriptUIInput(const char* id, maVec3& value)
{
	return ImGui::DragFloat3(id, &value.x, 0.01f);
}

static bool scriptUIInput(const char* id, int& value)
{
	return ImGui::DragInt(id, &value);
}

static bool scriptUIInput(const char* id, bool& value)
{
	return ImGui::Checkbox(id, &value);
}

// a labelled row of a scriptUIBeginTable table
template<typename T>
static bool scriptUIField(const char* label, T& value)
{
	scriptUILabel(label);
	ImGui::PushID(label);
	const bool changed = scriptUIInput("##value", value);
	ImGui::PopID();
	return changed;
}

// a field that can't be edited, the id of an inherited element
template<typename T>
static bool scriptUIField(const char* label, T& value, bool readOnly)
{
	ImGui::BeginDisabled(readOnly);
	const bool changed = scriptUIField(label, value);
	ImGui::EndDisabled();
	return changed;
}

// a cell of a scriptUIRowList row
template<typename T>
static bool scriptUICell(const char* id, T& value, bool readOnly = false)
{
	ImGui::TableNextColumn();
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::BeginDisabled(readOnly);
	const bool changed = scriptUIInput(id, value);
	ImGui::EndDisabled();
	return changed;
}

// an optional flag: not set (the compiler default), yes or no
static bool scriptUIOptionalBool(const char* label, KVOptional<bool>& value)
{
	static const char* const s_optionalBoolNames[] = { "default", "yes", "no" };

	scriptUILabel(label);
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

// an optional value: the checkbox sets it, unchecked is the compiler default (the tooltip)
template<typename T>
static bool scriptUIOptional(const char* label, KVOptional<T>& value, const char* defaultText)
{
	scriptUILabel(label);
	ImGui::PushID(label);
	bool changed = ImGui::Checkbox("##set", &value.set);
	ImGui::SetItemTooltip("Unchecked: %s", defaultText);

	ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::BeginDisabled(!value.set);
	changed |= scriptUIInput("##value", value.value);
	ImGui::EndDisabled();
	ImGui::PopID();
	return changed;
}

// A reference field: the text input and a dropdown of the known names. unknownText (nullptr: not
// validated) is the tooltip of a name the list doesn't have, the name is shown red. The dropdown of an
// optional reference starts with None, it clears the value.
static bool scriptUIRefInput(const char* id, EqString& value, const Array<EqString>& names, const char* unknownText, bool optional = false)
{
	ImGui::PushID(id);
	const float width = ImGui::GetContentRegionAvail().x;
	const bool unknown = unknownText && value.Length() && !EGFManHasName(names, value);

	if (unknown)
		ImGui::PushStyleColor(ImGuiCol_Text, s_scriptUIErrorColor);
	ImGui::SetNextItemWidth(maMax(1.0f, width - ImGui::GetFrameHeight()));
	bool changed = scriptUIInput("##value", value);
	if (unknown)
	{
		ImGui::PopStyleColor();
		ImGui::SetItemTooltip("%s", unknownText);
	}

	ImGui::SameLine(0.0f, 0.0f);
	ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(FLT_MAX, ImGui::GetTextLineHeightWithSpacing() * 16.0f));
	if (ImGui::BeginCombo("##names", nullptr, ImGuiComboFlags_NoPreview))
	{
		if (optional && ImGui::Selectable("None", value.Length() == 0))
		{
			value.Clear();
			changed = true;
		}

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

// asks for a source file of the file types, the path relative to sourceDir (the compiler looks the
// files up in it; a file elsewhere stays absolute)
static bool scriptUIPickSourceFile(EqString& value, const EqString& sourceDir, const char* fileTypes)
{
	const EqString refsDir(g_fileSystem->GetAbsoluteFullPath(SP_ROOT, sourceDir));
	EqString filePath;
	if (!FileDialogOpen(filePath, "Select source file", "Source file", fileTypes, refsDir))
		return false;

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
	return true;
}

// the extension of the file is one of the comma-separated file types
static bool scriptUIHasFileType(const char* fileName, const char* fileTypes)
{
	const EqString ext(fnmPathExtractExt(fileName));
	for (const char* type = fileTypes; *type; )
	{
		const char* end = strchr(type, ',');
		const int length = end ? int(end - type) : int(strlen(type));
		if (ext.Length() == length && !CString::CompareCaseIns(ext, length, type, length))
			return true;
		if (!end)
			break;
		type = end + 1;
	}
	return false;
}

// the items of an Add menu: File... and Blender source with the received files of the types the
// script does not reference; true with the file relative to sourceDir
static bool scriptUIAddSourceItems(EqString& file, const EqString& sourceDir, const Array<EqString>& newSources, const char* fileTypes)
{
	bool picked = false;
	if (ImGui::MenuItem("File..."))
		picked = scriptUIPickSourceFile(file, sourceDir, fileTypes);

	Array<EqString> blenderFiles(PP_SL);
	for (const EqString& name : newSources)
	{
		if (scriptUIHasFileType(name, fileTypes))
			blenderFiles.append(name);
	}

	if (ImGui::BeginMenu("Blender source", blenderFiles.numElem() > 0))
	{
		for (const EqString& name : blenderFiles)
		{
			if (ImGui::MenuItem(name))
			{
				file = name;
				picked = true;
			}
		}
		ImGui::EndMenu();
	}
	if (!blenderFiles.numElem() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("No file received from Blender that the script does not use: Send to egfMan2 in Blender first");
	return picked;
}

// the name, or the name with a number when the names have it
static EqString scriptUIUniqueName(const Array<EqString>& names, const char* name)
{
	EqString result(name);
	for (int i = 2; EGFManHasName(names, result); ++i)
		result = EqString::Format("%s_%d", name, i);
	return result;
}

// a source file field relative to refsDir: the text input, red when the file can't be loaded, and
// the file dialog button of the file types
static bool scriptUISourceFileInput(const char* id, EqString& value, const EqString& sourceDir, bool missing, const char* fileTypes)
{
	ImGui::PushID(id);
	const ImGuiStyle& style = ImGui::GetStyle();
	const float buttonWidth = ImGui::CalcTextSize("...").x + style.FramePadding.x * 2.0f;

	if (missing)
		ImGui::PushStyleColor(ImGuiCol_Text, s_scriptUIErrorColor);
	ImGui::SetNextItemWidth(maMax(1.0f, ImGui::GetContentRegionAvail().x - buttonWidth - style.ItemSpacing.x));
	bool changed = scriptUIInput("##value", value);
	if (missing)
	{
		ImGui::PopStyleColor();
		ImGui::SetItemTooltip("Can't load %s from %s", value.ToCString(), sourceDir.ToCString());
	}

	ImGui::SameLine();
	if (ImGui::Button("..."))
		changed |= scriptUIPickSourceFile(value, sourceDir, fileTypes);
	ImGui::PopID();
	return changed;
}

static bool scriptUIFileInput(const char* id, EqString& value, const EGFManScriptRefs& refs)
{
	const bool missing = value.Length() && !refs.sources.Get(refs.refsDir, value);
	return scriptUISourceFileInput(id, value, refs.refsDir, missing, "fbx,esx,esm,obj");
}

static bool scriptUIRefCell(const char* id, EqString& value, const Array<EqString>& names, const char* unknownText, bool optional = false)
{
	ImGui::TableNextColumn();
	return scriptUIRefInput(id, value, names, unknownText, optional);
}

static bool scriptUIRefField(const char* label, EqString& value, const Array<EqString>& names, const char* unknownText, bool optional = false)
{
	scriptUILabel(label);
	return scriptUIRefInput(label, value, names, unknownText, optional);
}

static bool scriptUIFileField(const char* label, EqString& value, const EGFManScriptRefs& refs, bool readOnly = false)
{
	scriptUILabel(label);
	ImGui::BeginDisabled(readOnly);
	const bool changed = scriptUIFileInput(label, value, refs);
	ImGui::EndDisabled();
	return changed;
}

// the remove button of a list element, disabled with the reason in the tooltip
static bool scriptUIRemoveButton(const char* reason)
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
static bool scriptUIApplyListEdit(Array<T>& list, int removeIdx)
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
static bool scriptUIInBase(const Array<T>& base, ID T::*idField, const T& element)
{
	return arrayFindIndexF(base, [&](const T& baseElement) { return baseElement.*idField == element.*idField; }) != -1;
}

// a list not keyed by id is written whole, only making it empty is lost when the base sets it
template<typename T>
static const char* scriptUIListRemoveReason(const Array<T>& list, const Array<T>& base)
{
	return list.numElem() == 1 && base.numElem() ? s_scriptUIBaseList : nullptr;
}

// the drag and drop payload of a row of an ordered list
struct ScriptUIRowPayload
{
	const void*	list;
	int			index;
};

// a table row per element; drawRow(element, index) draws a cell per column; the rows of an ordered
// list are dragged by their handle and dropped on another row of the list
template<typename T, int N, typename DRAW, typename REASON>
static bool scriptUIRowList(const char* id, Array<T>& list, const char* const (&columns)[N], DRAW drawRow, REASON removeReason, bool ordered = false)
{
	static constexpr const char* s_rowPayloadType = "EGFMAN_SCRIPT_ROW";

	bool changed = false;
	int removeIdx = -1;
	int moveFrom = -1;
	int moveTo = -1;

	ImGui::PushID(id);
	if (list.numElem() && ImGui::BeginTable("##rows", N + 1 + (ordered ? 1 : 0), s_scriptUITableFlags))
	{
		if (ordered)
			ImGui::TableSetupColumn("##drag", ImGuiTableColumnFlags_WidthFixed);
		for (const char* column : columns)
			ImGui::TableSetupColumn(column, ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("##remove", ImGuiTableColumnFlags_WidthFixed);
		if (N > 1)
			ImGui::TableHeadersRow();

		for (int i = 0; i < list.numElem(); ++i)
		{
			ImGui::PushID(i);
			ImGui::TableNextRow();
			if (ordered)
			{
				// the handle spans the row under its fields, so a row is a drop target as a whole
				ImGui::TableNextColumn();
				ImGui::Selectable("=##drag", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, ImGui::GetFrameHeight()));
				ImGui::SetItemTooltip("Drag to reorder");
				if (ImGui::BeginDragDropSource())
				{
					const ScriptUIRowPayload payload{ &list, i };
					ImGui::SetDragDropPayload(s_rowPayloadType, &payload, sizeof(payload));
					ImGui::Text("Move row %d", i + 1);
					ImGui::EndDragDropSource();
				}
				if (ImGui::BeginDragDropTarget())
				{
					const ImGuiPayload* imPayload = ImGui::AcceptDragDropPayload(s_rowPayloadType);
					const ScriptUIRowPayload* payload = imPayload ? static_cast<const ScriptUIRowPayload*>(imPayload->Data) : nullptr;
					if (payload && payload->list == &list)
					{
						moveFrom = payload->index;
						moveTo = i;
					}
					ImGui::EndDragDropTarget();
				}
			}

			changed |= drawRow(list[i], i);

			ImGui::TableNextColumn();
			if (scriptUIRemoveButton(removeReason(list[i])))
				removeIdx = i;
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	// the dragged row takes the place of the row it is dropped on, the rows between shift
	if (list.inRange(moveFrom) && moveFrom != moveTo)
	{
		const int step = moveTo > moveFrom ? 1 : -1;
		for (int i = moveFrom; i != moveTo; i += step)
			QuickSwap(list[i], list[i + step]);
		changed = true;
	}
	changed |= scriptUIApplyListEdit(list, removeIdx);
	ImGui::PopID();
	return changed;
}

// a list of strings, not keyed
static bool scriptUIStringList(const char* id, Array<EqString>& list, const Array<EqString>& base)
{
	static const char* const s_columns[] = { "##value" };
	return scriptUIRowList(id, list, s_columns,
		[](EqString& value, int) { return scriptUICell("##value", value); },
		[&](const EqString&) { return scriptUIListRemoveReason(list, base); });
}

// a tree node per element: openNode(element, index) draws the node and returns whether it is open,
// drawElement(element, index) draws the open node
template<typename T, typename OPEN, typename DRAW, typename REASON>
static bool scriptUITreeList(const char* id, Array<T>& list, OPEN openNode, DRAW drawElement, REASON removeReason)
{
	bool changed = false;
	int removeIdx = -1;

	ImGui::PushID(id);
	for (int i = 0; i < list.numElem(); ++i)
	{
		ImGui::PushID(i);
		const bool open = openNode(list[i], i);
		ImGui::SameLine();
		if (scriptUIRemoveButton(removeReason(list[i])))
			removeIdx = i;

		if (open)
		{
			changed |= drawElement(list[i], i);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	changed |= scriptUIApplyListEdit(list, removeIdx);
	ImGui::PopID();
	return changed;
}

// a vector field with a button that puts the viewer gizmo on it (G moves, R rotates), the button is
// highlighted while the gizmo is there; gizmoPressed is set when it is pressed
static bool scriptUIGizmoField(const char* label, maVec3& value, const char* button, bool active, const char* tooltip, bool& gizmoPressed)
{
	scriptUILabel(label);
	ImGui::PushID(label);
	const ImGuiStyle& style = ImGui::GetStyle();
	ImGui::SetNextItemWidth(-(ImGui::GetFrameHeight() + style.ItemInnerSpacing.x));
	const bool changed = scriptUIInput("##value", value);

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

static const char* scriptUIName(const EqString& name)
{
	return name.Length() ? name.ToCString() : "(unnamed)";
}

//-------------------------------------------------------------------------------------------------

static constexpr const char* s_scriptUIUnknownModel = "No such model in the script";

// the model ref names: the models and the FBX source models
static void scriptUIModelNames(const ModelScriptDesc& script, Array<EqString>& names)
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
static bool scriptUIForEachSourceModel(const ModelScriptDesc& script, const EGFManScriptRefs& refs, const Array<EqString>& modelNames, FUNC func)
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
static bool scriptUIFileShapeKeys(const Array<EqString>& fileNames, const EGFManScriptRefs& refs, Array<EqString>& shapeKeys)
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

static bool scriptUIModels(Array<EGFModelRefDesc>& models, const EGFManScriptRefs& refs)
{
	static const char* const s_fileColumns[] = { "##file" };
	const Array<EGFModelRefDesc>& base = refs.base.models;

	return scriptUITreeList("##models", models,
		[](EGFModelRefDesc& model, int) { return scriptUIErrorNode("##model", "model", model.name, "%s", scriptUIName(model.name)); },
		[&](EGFModelRefDesc& model, int) {
			Array<EqString> shapeKeys(PP_SL);
			const bool loaded = scriptUIFileShapeKeys(model.files, refs, shapeKeys);

			bool changed = false;
			if (scriptUIBeginTable("##fields"))
			{
				changed |= scriptUIField("Name", model.name, scriptUIInBase(base, &EGFModelRefDesc::name, model));
				changed |= scriptUIRefField("Shape by", model.shapeBy, shapeKeys, loaded ? "No such shape key in the files" : nullptr, true);
				scriptUILabel("Files");
				changed |= scriptUIRowList("##files", model.files, s_fileColumns,
					[&](EqString& fileName, int) {
						ImGui::TableNextColumn();
						return scriptUIFileInput("##file", fileName, refs);
					},
					[](const EqString&) { return nullptr; });
				ImGui::EndTable();
			}
			return changed;
		},
		[&](const EGFModelRefDesc& model) { return scriptUIInBase(base, &EGFModelRefDesc::name, model) ? s_scriptUIInherited : nullptr; });
}

static bool scriptUIFBXSources(Array<EGFFBXSourceDesc>& sources, const EGFManScriptRefs& refs)
{
	static const char* const s_modelColumns[] = { "Name", "FBX model", "Shape by" };
	const Array<EGFFBXSourceDesc>& base = refs.base.fbxSources;

	return scriptUITreeList("##fbxSources", sources,
		[](EGFFBXSourceDesc& source, int) { return scriptUIErrorNode("##source", "FBXSource", source.file, "%s", scriptUIName(source.file)); },
		[&](EGFFBXSourceDesc& source, int) {
			// the models of a base source are merged by name
			const int baseIdx = arrayFindIndexF(base, [&](const EGFFBXSourceDesc& baseSource) { return baseSource.file == source.file; });
			const Array<EGFFBXModelDesc> noModels(PP_SL);
			const Array<EGFFBXModelDesc>& baseModels = baseIdx != -1 ? base[baseIdx].models : noModels;

			bool changed = false;
			if (scriptUIBeginTable("##fields"))
			{
				changed |= scriptUIFileField("File", source.file, refs, baseIdx != -1);
				ImGui::EndTable();
			}

			const EGFManSourceFile* file = refs.sources.Get(refs.refsDir, source.file);
			Array<EqString> fbxModelNames(PP_SL);
			if (file)
			{
				for (const EGFManSourceModel& sourceModel : file->models)
					EGFManAddUniqueName(fbxModelNames, sourceModel.name);
			}

			changed |= scriptUIRowList("##models", source.models, s_modelColumns,
				[&](EGFFBXModelDesc& model, int) {
					const int sourceModelIdx = file ? arrayFindIndexF(file->models, [&](const EGFManSourceModel& sourceModel) { return !sourceModel.name.CompareCaseIns(model.fbxModel); }) : -1;
					const Array<EqString> noShapeKeys(PP_SL);
					const Array<EqString>& shapeKeys = sourceModelIdx != -1 ? file->models[sourceModelIdx].shapeKeys : noShapeKeys;

					bool modelChanged = scriptUICell("##name", model.name, scriptUIInBase(baseModels, &EGFFBXModelDesc::name, model));
					modelChanged |= scriptUIRefCell("##fbxModel", model.fbxModel, fbxModelNames, file ? "No such model in the FBX file" : nullptr);
					modelChanged |= scriptUIRefCell("##shapeBy", model.shapeBy, shapeKeys, sourceModelIdx != -1 ? "No such shape key in the FBX model" : nullptr, true);
					return modelChanged;
				},
				[&](const EGFFBXModelDesc& model) { return scriptUIInBase(baseModels, &EGFFBXModelDesc::name, model) ? s_scriptUIInherited : nullptr; });
			return changed;
		},
		[&](const EGFFBXSourceDesc& source) { return scriptUIInBase(base, &EGFFBXSourceDesc::file, source) ? s_scriptUIInherited : nullptr; });
}

// adds a model of each FBX model the user checks
struct ScriptUIAddFBXState
{
	EqString		file;
	Array<bool>		checked{ PP_SL };
};

// the Add model button: a model of the source file with a body group that shows it (the compiler
// draws only the models of the body groups); an FBX file asks for its models
static bool scriptUIAddModel(EGFManModelScript& script, const EGFManScriptRefs& refs, bool& addedFBX)
{
	static ScriptUIAddFBXState s_addFBX;
	static constexpr const char* fbxPopupName = "Add FBX models";

	Array<EqString> modelNames(PP_SL);
	scriptUIModelNames(script, modelNames);
	Array<EqString> bodyGroupNames(PP_SL);
	for (const EGFBodyGroupDesc& bodyGroup : script.bodyGroups)
		EGFManAddUniqueName(bodyGroupNames, bodyGroup.name);

	auto addBodyGroup = [&](const EqString& modelName) {
		EGFBodyGroupDesc& bodyGroup = script.bodyGroups.append();
		bodyGroup.name = scriptUIUniqueName(bodyGroupNames, modelName);
		bodyGroup.model = modelName;
		bodyGroupNames.append(bodyGroup.name);
	};

	bool changed = false;
	if (ImGui::Button("Add model"))
		ImGui::OpenPopup("##addModel");
	ImGui::SetItemTooltip("Adds a model of a source file (.esm, .esx with its model, .obj, .fbx) and a body group that shows it");

	EqString file;
	if (ImGui::BeginPopup("##addModel"))
	{
		if (scriptUIAddSourceItems(file, refs.refsDir, refs.newSources, "esm,esx,obj,fbx"))
		{
			if (!fnmPathExtractExt(file).CompareCaseIns("fbx"))
			{
				s_addFBX.file = file;
				s_addFBX.checked.clear();
			}
			else
			{
				EGFModelRefDesc& model = script.models.append();
				model.name = scriptUIUniqueName(modelNames, fnmPathExtractName(fnmPathStripExt(file)));
				model.files.append(file);
				addBodyGroup(model.name);
				changed = true;
			}
		}
		ImGui::EndPopup();
	}

	if (s_addFBX.file.Length() && !ImGui::IsPopupOpen(fbxPopupName))
		ImGui::OpenPopup(fbxPopupName);

	if (ImGui::BeginPopupModal(fbxPopupName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted(s_addFBX.file);
		const EGFManSourceFile* fbxFile = refs.sources.Get(refs.refsDir, s_addFBX.file);
		const int numModels = fbxFile ? fbxFile->models.numElem() : 0;
		if (!fbxFile)
			ImGui::TextColored(s_scriptUIErrorColor, "Can't load the file from %s", refs.refsDir.ToCString());
		else if (!numModels)
			ImGui::TextDisabled("The file has no models");

		if (s_addFBX.checked.numElem() != numModels)
		{
			s_addFBX.checked.setNum(numModels);
			for (bool& checked : s_addFBX.checked)
				checked = true;
		}

		for (int i = 0; i < numModels; ++i)
			ImGui::Checkbox(fbxFile->models[i].name, &s_addFBX.checked[i]);

		bool close = false;
		ImGui::BeginDisabled(arrayFindIndex(s_addFBX.checked, true) == -1);
		if (ImGui::Button("Add"))
		{
			int sourceIdx = arrayFindIndexF(script.fbxSources, [](const EGFFBXSourceDesc& source) { return source.file == s_addFBX.file; });
			if (sourceIdx == -1)
			{
				sourceIdx = script.fbxSources.numElem();
				script.fbxSources.append().file = s_addFBX.file;
			}

			for (int i = 0; i < numModels; ++i)
			{
				if (!s_addFBX.checked[i])
					continue;

				EGFFBXModelDesc& model = script.fbxSources[sourceIdx].models.append();
				model.name = scriptUIUniqueName(modelNames, fbxFile->models[i].name);
				model.fbxModel = fbxFile->models[i].name;
				modelNames.append(model.name);
				addBodyGroup(model.name);
			}
			changed = true;
			addedFBX = true;
			close = true;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel"))
			close = true;

		if (close)
		{
			s_addFBX.file.Clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	return changed;
}

static bool scriptUILods(Array<EGFLodDesc>& lods, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	static const char* const s_replaceColumns[] = { "Target", "Replace by" };
	static const char* const s_simplifyColumns[] = { "Target", "Threshold" };

	// the LOD list is written whole, its nested lists are a part of it
	return scriptUITreeList("##lods", lods,
		[](EGFLodDesc& lod, int index) { return scriptUIErrorNode("##lod", "lod", EqString::Format("%d", index), "LOD %d: %g", index, lod.distance); },
		[&](EGFLodDesc& lod, int) {
			bool changed = false;
			if (scriptUIBeginTable("##fields"))
			{
				changed |= scriptUIField("Distance", lod.distance);
				changed |= scriptUIField("Flag", lod.flag);
				ImGui::EndTable();
			}

			// replaceBy is a model or a source file
			ImGui::TextUnformatted("Replace");
			changed |= scriptUIRowList("##replace", lod.replace, s_replaceColumns,
				[&](EGFLodReplaceDesc& replace, int) {
					bool rowChanged = scriptUIRefCell("##target", replace.target, modelNames, s_scriptUIUnknownModel);
					rowChanged |= scriptUIRefCell("##replaceBy", replace.replaceBy, modelNames, nullptr);
					return rowChanged;
				},
				[](const EGFLodReplaceDesc&) { return nullptr; });

			ImGui::TextUnformatted("Simplify");
			changed |= scriptUIRowList("##simplify", lod.simplify, s_simplifyColumns,
				[&](EGFLodSimplifyDesc& simplify, int) {
					bool rowChanged = scriptUIRefCell("##target", simplify.target, modelNames, s_scriptUIUnknownModel);
					rowChanged |= scriptUICell("##threshold", simplify.threshold);
					return rowChanged;
				},
				[](const EGFLodSimplifyDesc&) { return nullptr; });
			return changed;
		},
		[&](const EGFLodDesc&) { return scriptUIListRemoveReason(lods, refs.base.lods); });
}

static bool scriptUIBodyGroups(Array<EGFBodyGroupDesc>& bodyGroups, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	static const char* const s_columns[] = { "Name", "Model" };
	const Array<EGFBodyGroupDesc>& base = refs.base.bodyGroups;

	return scriptUIRowList("##bodyGroups", bodyGroups, s_columns,
		[&](EGFBodyGroupDesc& bodyGroup, int) {
			bool changed = scriptUICell("##name", bodyGroup.name, scriptUIInBase(base, &EGFBodyGroupDesc::name, bodyGroup));
			changed |= scriptUIRefCell("##model", bodyGroup.model, modelNames, s_scriptUIUnknownModel);
			return changed;
		},
		[&](const EGFBodyGroupDesc& bodyGroup) { return scriptUIInBase(base, &EGFBodyGroupDesc::name, bodyGroup) ? s_scriptUIInherited : nullptr; });
}

static bool scriptUISkins(EGFManModelScript& script, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	static const char* const s_columns[] = { "##material" };

	// the default skin: the materials of the source models in the order the compiler finds them;
	// a skin replaces them one by one, the compiler writes the skins into the .skin file of the model
	Array<EqString> materials(PP_SL);
	const bool loaded = scriptUIForEachSourceModel(script, refs, modelNames, [&materials](const EGFManSourceModel& sourceModel) {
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
	const bool changed = scriptUITreeList("##skins", skins,
		[&](EGFSkinDesc& skin, int index) {
			const bool countMismatch = loaded && skin.materials.numElem() != materials.numElem();
			if (countMismatch)
				ImGui::PushStyleColor(ImGuiCol_Text, s_scriptUIErrorColor);
			const bool open = scriptUIErrorNode("##skin", "skin", skin.name, "Skin %d: %s (%d materials)", index + 1, scriptUIName(skin.name), skin.materials.numElem());
			if (countMismatch)
			{
				ImGui::PopStyleColor();
				ImGui::SetItemTooltip("A skin needs %d materials, one per material of the default skin", materials.numElem());
			}
			return open;
		},
		[&](EGFSkinDesc& skin, int) {
			bool skinChanged = false;
			if (scriptUIBeginTable("##fields"))
			{
				skinChanged |= scriptUIField("Name", skin.name);
				ImGui::EndTable();
			}

			skinChanged |= scriptUIRowList("##materials", skin.materials, s_columns,
				[&](EqString& material, int) { return scriptUIRefCell("##material", material, materials, nullptr); },
				[](const EqString&) { return nullptr; });
			return skinChanged;
		},
		[&](const EGFSkinDesc&) { return scriptUIListRemoveReason(skins, refs.base.skins); });

	// a new skin starts as a copy of the default one, named by its index
	if (skins.numElem() > numSkins)
	{
		skins.back().name = EqString::Format("skin%d", skins.numElem());
		skins.back().materials = materials;
	}
	return changed;
}

// the bones of the source models; the text of an unknown bone, nullptr when a source model is not loaded
static const char* scriptUISourceBones(const ModelScriptDesc& script, const Array<EqString>& modelNames, const EGFManScriptRefs& refs, Array<EqString>& bones)
{
	const bool loaded = scriptUIForEachSourceModel(script, refs, modelNames, [&bones](const EGFManSourceModel& sourceModel) {
		for (const EqString& bone : sourceModel.bones)
			EGFManAddUniqueName(bones, bone);
	});
	return loaded ? "No such bone in the source models" : nullptr;
}

static bool scriptUIIKChains(EGFManModelScript& script, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	static const char* const s_dampingColumns[] = { "Bone", "Damping" };
	static const char* const s_limitsColumns[] = { "Bone", "Mins", "Maxs" };
	const Array<EGFIKChainDesc>& base = refs.base.ikChains;

	Array<EqString> bones(PP_SL);
	const char* unknownBone = scriptUISourceBones(script, modelNames, refs, bones);

	return scriptUITreeList("##ikChains", script.ikChains,
		[](EGFIKChainDesc& ikChain, int) { return scriptUIErrorNode("##ikChain", "ikchain", ikChain.name, "%s", scriptUIName(ikChain.name)); },
		[&](EGFIKChainDesc& ikChain, int) {
			bool changed = false;
			if (scriptUIBeginTable("##fields"))
			{
				changed |= scriptUIField("Name", ikChain.name, scriptUIInBase(base, &EGFIKChainDesc::name, ikChain));
				changed |= scriptUIRefField("Effector", ikChain.effector, bones, unknownBone);
				ImGui::EndTable();
			}

			ImGui::TextUnformatted("Damping");
			changed |= scriptUIRowList("##damping", ikChain.damping, s_dampingColumns,
				[&](EGFIKDampingDesc& damping, int) {
					bool rowChanged = scriptUIRefCell("##bone", damping.bone, bones, unknownBone);
					rowChanged |= scriptUICell("##damping", damping.damping);
					return rowChanged;
				},
				[](const EGFIKDampingDesc&) { return nullptr; });

			ImGui::TextUnformatted("Link limits");
			changed |= scriptUIRowList("##linkLimits", ikChain.linkLimits, s_limitsColumns,
				[&](EGFIKLimitsDesc& limits, int) {
					bool rowChanged = scriptUIRefCell("##bone", limits.bone, bones, unknownBone);
					rowChanged |= scriptUICell("##mins", limits.mins);
					rowChanged |= scriptUICell("##maxs", limits.maxs);
					return rowChanged;
				},
				[](const EGFIKLimitsDesc&) { return nullptr; });
			return changed;
		},
		[&](const EGFIKChainDesc& ikChain) { return scriptUIInBase(base, &EGFIKChainDesc::name, ikChain) ? s_scriptUIInherited : nullptr; });
}

// the attachments: a transform in the model space ("none") or in the space of a bone; the viewer
// gizmo sets the position and rotation of the attachment of the shown transform
static bool scriptUIAttachments(EGFManModelScript& script, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	const Array<EGFAttachmentDesc>& base = refs.base.attachments;

	Array<EqString> bones(PP_SL);
	bones.append("none");
	const char* unknownBone = scriptUISourceBones(script, modelNames, refs, bones);

	EGFManScriptGizmo& gizmo = refs.gizmo;
	const int numAttachments = script.attachments.numElem();
	const bool changed = scriptUITreeList("##attachments", script.attachments,
		[](EGFAttachmentDesc& attachment, int) { return scriptUIErrorNode("##attachment", "attachment", attachment.name, "%s", scriptUIName(attachment.name)); },
		[&](EGFAttachmentDesc& attachment, int) {
			bool fieldsChanged = false;
			if (scriptUIBeginTable("##fields"))
			{
				fieldsChanged |= scriptUIField("Name", attachment.name, scriptUIInBase(base, &EGFAttachmentDesc::name, attachment));
				fieldsChanged |= scriptUIRefField("Bone", attachment.bone, bones, unknownBone);

				// the gizmo on the transform of the attachment in the shown model (a new one after the preview)
				const bool shown = attachment.name.Length() && !gizmo.attachment.CompareCaseIns(attachment.name);
				const EGizmoMode modes[] = { EGizmoMode::TRANSLATE, EGizmoMode::ROTATE };
				bool pressed[2];
				fieldsChanged |= scriptUIGizmoField("Position", attachment.position, "G", shown && gizmo.mode == modes[0], "Move the attachment with the gizmo", pressed[0]);
				fieldsChanged |= scriptUIGizmoField("Rotation", attachment.rotation, "R", shown && gizmo.mode == modes[1], "Rotate the attachment with the gizmo", pressed[1]);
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
		[&](const EGFAttachmentDesc& attachment) { return scriptUIInBase(base, &EGFAttachmentDesc::name, attachment) ? s_scriptUIInherited : nullptr; });

	// a new attachment is in the model space
	if (script.attachments.numElem() > numAttachments)
		script.attachments.back().bone = "none";
	return changed;
}

// a joint axis of a ragdoll bone: the limits (min, max) and the offset added to both, degrees
static bool scriptUIJointAxis(const char* label, PhysJointAxisDesc& axis)
{
	scriptUILabel(label);
	ImGui::PushID(label);
	const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
	const float width = ImGui::GetContentRegionAvail().x;

	ImGui::SetNextItemWidth(maMax(1.0f, (width - spacing) * 2.0f / 3.0f));
	bool changed = ImGui::DragFloat2("##limit", &axis.limit.x, 0.5f, -180.0f, 180.0f, "%.1f");
	ImGui::SetItemTooltip("Limit: min and max, degrees");

	ImGui::SameLine(0.0f, spacing);
	ImGui::SetNextItemWidth(-FLT_MIN);
	changed |= ImGui::DragFloat("##limitOffset", &axis.limitOffset, 0.5f, -180.0f, 180.0f, "%.1f");
	ImGui::SetItemTooltip("Limit offset: added to both limits, degrees");
	ImGui::PopID();
	return changed;
}

// the physics objects: the model, the shape options, the ragdoll bones of a model with bones
static bool scriptUIPhysics(EGFManModelScript& script, const Array<EqString>& modelNames, const EGFManScriptRefs& refs)
{
	const Array<PhysObjectDesc>& base = refs.base.physics;

	Array<EqString> bones(PP_SL);
	const char* unknownBone = scriptUISourceBones(script, modelNames, refs, bones);

	const int numPhysics = script.physics.numElem();
	const bool changed = scriptUITreeList("##physics", script.physics,
		[](PhysObjectDesc& physObject, int) {
			return scriptUIErrorNode("##physics", "physics", physObject.name, "%s (model %s)", scriptUIName(physObject.name), scriptUIName(physObject.model));
		},
		[&](PhysObjectDesc& physObject, int) {
			bool fieldsChanged = false;
			if (scriptUIBeginTable("##fields"))
			{
				fieldsChanged |= scriptUIField("Name", physObject.name, scriptUIInBase(base, &PhysObjectDesc::name, physObject));
				// the model is a model of the script or a source file
				const bool isFile = !EGFManHasName(modelNames, physObject.model) && refs.sources.Get(refs.refsDir, physObject.model);
				fieldsChanged |= scriptUIRefField("Model", physObject.model, modelNames, isFile ? nullptr : s_scriptUIUnknownModel);
				fieldsChanged |= scriptUIField("Surface props###surfaceProps", physObject.surfaceProps);
				ImGui::SetItemTooltip("The surface parameters; \"default\" when empty (the ragdoll bones have none)");
				fieldsChanged |= scriptUIField("Mass", physObject.mass);
				fieldsChanged |= scriptUIOptional("Mass center###massCenter", physObject.massCenter, "the bounding box center");
				fieldsChanged |= scriptUIField("Margin", physObject.margin);
				fieldsChanged |= scriptUIOptionalBool("Group division###groupDivision", physObject.groupDivision);
				ImGui::SetItemTooltip("An object per mesh island; default: on for the models with bones");
				fieldsChanged |= scriptUIOptionalBool("Compound", physObject.compound);
				ImGui::SetItemTooltip("One object of the mesh islands, replaces group division");
				fieldsChanged |= scriptUIField("Dynamic###isDynamic", physObject.isDynamic);
				ImGui::SetItemTooltip("A ragdoll model is dynamic");
				fieldsChanged |= scriptUIField("Static###static", physObject.isStatic);
				fieldsChanged |= scriptUIField("Concave", physObject.concave);
				fieldsChanged |= scriptUIField("Don't simplify###dont_simplify", physObject.dontSimplify);
				fieldsChanged |= scriptUIField("Comments", physObject.comments);
				fieldsChanged |= scriptUIField("Ragdoll###bones", physObject.bones.set);
				ImGui::SetItemTooltip("The bones section: makes a ragdoll of a model with bones");
				if (physObject.bones.set)
				{
					fieldsChanged |= scriptUIField("Joint friction###jointFriction", physObject.jointFriction);
					ImGui::SetItemTooltip("Torque that resists the rotation of the ragdoll joints, by the weight of the bone (the arm of it, m)");
				}
				ImGui::EndTable();
			}

			if (!physObject.bones.set)
				return fieldsChanged;

			ImGui::TextUnformatted("Ragdoll bones");
			fieldsChanged |= scriptUITreeList("##bones", physObject.bones.bones,
				[](PhysBoneDesc& bone, int) { return ImGui::TreeNodeEx("##bone", s_scriptUITreeFlags, "%s", scriptUIName(bone.name)); },
				[&](PhysBoneDesc& bone, int) {
					bool boneChanged = false;
					if (scriptUIBeginTable("##fields"))
					{
						boneChanged |= scriptUIRefField("Bone", bone.name, bones, unknownBone);
						boneChanged |= scriptUIOptional("Mass", bone.mass, "the object mass");
						boneChanged |= scriptUIOptional("Joint friction###jointFriction", bone.jointFriction, "the object joint friction");
						boneChanged |= scriptUIField("Body part###bodyPart", bone.bodyPart);
						boneChanged |= scriptUIJointAxis("X axis###x_axis", bone.axes[0]);
						boneChanged |= scriptUIJointAxis("Y axis###y_axis", bone.axes[1]);
						boneChanged |= scriptUIJointAxis("Z axis###z_axis", bone.axes[2]);
						ImGui::EndTable();
					}
					static const char* const s_ignoreColumns[] = { "##bone" };
					ImGui::TextUnformatted("Doesn't collide with");
					ImGui::SetItemTooltip("ignoreCollision: the bones of a joint don't collide without it; one bone of a pair is enough");
					boneChanged |= scriptUIRowList("##ignoreCollision", bone.ignoreCollision, s_ignoreColumns,
						[&](EqString& name, int) { return scriptUIRefCell("##bone", name, bones, unknownBone); },
						[](const EqString&) { return nullptr; });
					return boneChanged;
				},
				[](const PhysBoneDesc&) { return nullptr; });
			return fieldsChanged;
		},
		[&](const PhysObjectDesc& physObject) { return scriptUIInBase(base, &PhysObjectDesc::name, physObject) ? s_scriptUIInherited : nullptr; });

	// a new physics object is of the first model
	if (script.physics.numElem() > numPhysics && modelNames.numElem())
		script.physics.back().model = modelNames[0];
	return changed;
}

//-------------------------------------------------------------------------------------------------

bool EGFManModelScript::DrawUI(const EGFManScriptRefs& refs)
{
	const ModelScriptDesc& base = refs.base;

	s_scriptUIErrors = ScriptUIErrors{ &refs.errors };

	bool changed = false;
	if (scriptUIHeader("General", "modelfilename,source_path,global_scale,global_offset,noTextures,noMaterials", ImGuiTreeNodeFlags_DefaultOpen) && scriptUIBeginTable("##modelGeneral"))
	{
		changed |= scriptUIField("Model file###modelfilename", modelFileName);
		changed |= scriptUIField("Source path", sourcePath);
		changed |= scriptUIField("Global scale", globalScale);
		bool offsetGizmo = false;
		changed |= scriptUIGizmoField("Global offset", globalOffset, "G", refs.gizmo.globalOffset, "Move global_offset with the gizmo, the model moves after the preview", offsetGizmo);
		if (offsetGizmo)
		{
			refs.gizmo.globalOffset = !refs.gizmo.globalOffset;
			refs.gizmo.attachment.Clear();
			refs.gizmo.mode = EGizmoMode::TRANSLATE;
		}
		changed |= scriptUIOptionalBool("No textures", noTextures);
		changed |= scriptUIOptionalBool("No materials", noMaterials);
		ImGui::EndTable();
	}

	// a new model opens its list
	bool addedFBX = false;
	const int numModels = models.numElem();
	changed |= scriptUIAddModel(*this, refs, addedFBX);
	if (addedFBX)
		ImGui::SetNextItemOpen(true);
	if (scriptUIHeader("FBX sources", "FBXSource"))
		changed |= scriptUIFBXSources(fbxSources, refs);

	if (models.numElem() != numModels)
		ImGui::SetNextItemOpen(true);
	if (scriptUIHeader("Models", "model"))
		changed |= scriptUIModels(models, refs);

	Array<EqString> modelNames(PP_SL);
	scriptUIModelNames(*this, modelNames);

	if (scriptUIHeader("LODs", "lod"))
		changed |= scriptUILods(lods, modelNames, refs);

	if (scriptUIHeader("Body groups", "bodygroup"))
		changed |= scriptUIBodyGroups(bodyGroups, modelNames, refs);

	if (scriptUIHeader("Skins", "skin"))
		changed |= scriptUISkins(*this, modelNames, refs);

	if (scriptUIHeader("Material paths", "materialPath"))
		changed |= scriptUIStringList("##materialPaths", materialPaths, base.materialPaths);

	if (scriptUIHeader("Motion packages", "addMotionPackage"))
		changed |= scriptUIStringList("##motionPackages", motionPackages, base.motionPackages);

	if (scriptUIHeader("IK chains", "ikchain"))
		changed |= scriptUIIKChains(*this, modelNames, refs);

	if (scriptUIHeader("Attachments", "attachment"))
		changed |= scriptUIAttachments(*this, modelNames, refs);

	if (scriptUIHeader("Physics", "physics"))
		changed |= scriptUIPhysics(*this, modelNames, refs);
	return changed;
}

//-------------------------------------------------------------------------------------------------
// motion scripts

static constexpr const char* s_scriptUIUnknownPoseParam = "No such pose parameter in the script";

// the FBX source as the compiler finds it: in the anims directory, then in the script directory
static const EGFManSourceFile* scriptUIMotionFBX(const MotionScriptDesc& script, const EGFManMotionScriptRefs& refs)
{
	if (script.fbxSource.file.Length() == 0)
		return nullptr;

	const EGFManSourceFile* file = refs.sources.Get(refs.refsDir, EqString(fnmPathCombine("anims", script.fbxSource.file)));
	return file ? file : refs.sources.Get(refs.refsDir, script.fbxSource.file);
}

// the animations a sequence or an animation finds: the FBX source animations of the mesh filter
// skeleton and the script animations
static constexpr const char* s_scriptUIUnknownAnimation = "No such animation in the FBX source or the script";

// the unknown text of an animation the compiler loads from an ESA file when it doesn't find it
// (anims/<name>.esa, then <name>.esa in the script directory); nullptr when there is such a file
static const char* scriptUIUnknownESAAnimation(const EqString& name, const Array<EqString>& names, const EqString& refsDir)
{
	if (name.Length() == 0 || EGFManHasName(names, name))
		return s_scriptUIUnknownAnimation;

	if (SharedModel::FindESAFile(refsDir, name).Length())
		return nullptr;
	return "No such animation in the FBX source, the script or the ESA files";
}

// the element of the base scripts with the name, nullptr if none
template<typename T>
static const T* scriptUIBaseElement(const Array<T>& base, const EqString& name)
{
	const int baseIdx = arrayFindIndexF(base, [&](const T& baseElement) { return baseElement.name == name; });
	return baseIdx != -1 ? &base[baseIdx] : nullptr;
}

// the frames of the animation the compiler finds for the name when it loads the animation with the
// index: an FBX animation, then a script animation before it with its crop and custom length; -1 when
// it is not known (an ESA file)
static int scriptUIAnimationFrames(const Array<MotionAnimationDesc>& animations, const Array<SharedModel::FBXAnimationInfo>& fbxAnimations, const EqString& name, int animationIdx)
{
	const int fbxIdx = arrayFindIndexF(fbxAnimations, [&](const SharedModel::FBXAnimationInfo& fbxAnimation) { return !fbxAnimation.name.CompareCaseIns(name); });
	if (fbxIdx != -1)
		return fbxAnimations[fbxIdx].numFrames;

	for (int i = 0; i < animationIdx; ++i)
	{
		const MotionAnimationDesc& animation = animations[i];
		if (animation.name.CompareCaseIns(name))
			continue;

		int numFrames = scriptUIAnimationFrames(animations, fbxAnimations, animation.externalFile.Length() ? animation.externalFile : animation.path, i);
		if (numFrames != -1 && animation.crop[0] >= 0)
		{
			const int cropEnd = animation.crop[1] == -1 ? numFrames - 1 : animation.crop[1];
			numFrames = animation.crop[0] == cropEnd ? 2 : cropEnd - animation.crop[0] + 1;
		}
		return animation.customLength > 0 ? animation.customLength : numFrames;
	}
	return -1;
}

static bool scriptUIMotionAnimationList(Array<MotionAnimationDesc>& animations, const Array<EqString>& names, const Array<SharedModel::FBXAnimationInfo>& fbxAnimations, const EGFManMotionScriptRefs& refs)
{
	const Array<MotionAnimationDesc>& base = refs.base.animations;

	return scriptUITreeList("##animations", animations,
		[](MotionAnimationDesc& animation, int) { return scriptUIErrorNode("##animation", "animation", animation.name, "%s", scriptUIName(animation.name)); },
		[&](MotionAnimationDesc& animation, int index) {
			bool changed = false;
			if (scriptUIBeginTable("##fields"))
			{
				// the frames of the source animation, -1 when not known
				const int sourceFrames = scriptUIAnimationFrames(animations, fbxAnimations, animation.externalFile.Length() ? animation.externalFile : animation.path, index);

				changed |= scriptUIField("Name", animation.name, scriptUIInBase(base, &MotionAnimationDesc::name, animation));
				changed |= scriptUIRefField("Path", animation.path, names, scriptUIUnknownESAAnimation(animation.path, names, refs.refsDir));
				changed |= scriptUIField("External file", animation.externalFile);
				changed |= scriptUIRefField("Subtract", animation.subtract, names, s_scriptUIUnknownAnimation, true);
				changed |= scriptUIField("Offset", animation.offset);
				changed |= scriptUIField("Move velocity", animation.moveVelocity.velocity);
				changed |= scriptUIField("Velocity rate", animation.moveVelocity.rate);

				// crop: the first and the last frame, off when the first is -1; it starts as the whole animation
				scriptUILabel("Crop");
				bool crop = animation.crop[0] >= 0;
				if (ImGui::Checkbox("##cropOn", &crop))
				{
					animation.crop[0] = crop ? 0 : -1;
					animation.crop[1] = crop && sourceFrames > 0 ? sourceFrames - 1 : -1;
					changed = true;
				}
				if (sourceFrames > 0)
					ImGui::SetItemTooltip("The source animation has %d frames", sourceFrames);
				ImGui::SameLine();
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::BeginDisabled(!crop);
				if (sourceFrames > 0 && crop)
					changed |= ImGui::DragIntRange2("##crop", &animation.crop[0], &animation.crop[1], 0.2f, 0, sourceFrames - 1, "first %d", "last %d");
				else
					changed |= ImGui::DragInt2("##crop", animation.crop, 0.2f, -1, INT_MAX);
				ImGui::EndDisabled();

				// custom length: the animation is resampled to the frames, off when -1; it starts as the cropped length
				scriptUILabel("Custom length");
				bool customLength = animation.customLength != -1;
				if (ImGui::Checkbox("##customLengthOn", &customLength))
				{
					int numFrames = sourceFrames;
					if (numFrames > 0 && animation.crop[0] >= 0)
					{
						const int cropEnd = animation.crop[1] == -1 ? numFrames - 1 : animation.crop[1];
						numFrames = animation.crop[0] == cropEnd ? 2 : cropEnd - animation.crop[0] + 1;
					}
					animation.customLength = customLength ? maMax(numFrames, 2) : -1;
					changed = true;
				}
				ImGui::SameLine();
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::BeginDisabled(!customLength);
				changed |= ImGui::DragInt("##customLength", &animation.customLength, 0.2f, customLength ? 1 : -1, INT_MAX, "%d frames");
				ImGui::EndDisabled();
				changed |= scriptUIField("Reverse", animation.reverse);
				ImGui::EndTable();
			}
			return changed;
		},
		[&](const MotionAnimationDesc& animation) { return scriptUIInBase(base, &MotionAnimationDesc::name, animation) ? s_scriptUIInherited : nullptr; });
}

static bool scriptUIMotionPoseParams(Array<MotionPoseParamDesc>& poseParameters, const EGFManMotionScriptRefs& refs)
{
	static const char* const s_columns[] = { "Name", "Min", "Max" };
	const Array<MotionPoseParamDesc>& base = refs.base.poseParameters;

	return scriptUIRowList("##poseParameters", poseParameters, s_columns,
		[&](MotionPoseParamDesc& poseParam, int) {
			bool changed = scriptUICell("##name", poseParam.name, scriptUIInBase(base, &MotionPoseParamDesc::name, poseParam));
			changed |= scriptUICell("##min", poseParam.range.x);
			changed |= scriptUICell("##max", poseParam.range.y);
			return changed;
		},
		[&](const MotionPoseParamDesc& poseParam) { return scriptUIInBase(base, &MotionPoseParamDesc::name, poseParam) ? s_scriptUIInherited : nullptr; });
}

static bool scriptUIMotionSequences(Array<MotionSequenceDesc>& sequences, const Array<EqString>& animations, const Array<MotionPoseParamDesc>& poseParams, const Array<EqString>& poseParamNames, const EGFManMotionScriptRefs& refs)
{
	static const char* const s_weightColumns[] = { "Animation", "Pose value" };
	static const char* const s_layerColumns[] = { "##sequence" };
	static const char* const s_eventColumns[] = { "Frame", "Command", "Options" };
	const Array<MotionSequenceDesc>& base = refs.base.sequences;

	Array<EqString> activities(PP_SL);
	for (int i = ACT_INVALID; i < ACT_COUNT; ++i)
		activities.append(GetActivityName(static_cast<Activity>(i)));

	Array<EqString> eventNames(PP_SL);
	for (const AnimationEventName& eventName : GetAnimationEventNames())
		eventNames.append(eventName.name);

	Array<EqString> sequenceNames(PP_SL);
	for (const MotionSequenceDesc& sequence : sequences)
		EGFManAddUniqueName(sequenceNames, sequence.name);

	return scriptUITreeList("##sequences", sequences,
		[](MotionSequenceDesc& sequence, int) { return scriptUIErrorNode("##sequence", "sequence", sequence.name, "%s (%s)", scriptUIName(sequence.name), sequence.activity.ToCString()); },
		[&](MotionSequenceDesc& sequence, int) {
			// the nested lists of an inherited sequence are written whole, making one empty is lost
			const MotionSequenceDesc* baseSequence = scriptUIBaseElement(base, sequence.name);
			const MotionSequenceDesc noSequence;
			const MotionSequenceDesc& baseLists = baseSequence ? *baseSequence : noSequence;

			bool changed = false;
			if (scriptUIBeginTable("##fields"))
			{
				changed |= scriptUIField("Name", sequence.name, baseSequence != nullptr);

				// the weights replace the animation
				const bool weighted = sequence.weights.animations.numElem() > 0;
				ImGui::BeginDisabled(weighted);
				changed |= scriptUIRefField("Animation", sequence.animation, animations, weighted ? nullptr : scriptUIUnknownESAAnimation(sequence.animation, animations, refs.refsDir));
				ImGui::EndDisabled();

				changed |= scriptUIRefField("Activity", sequence.activity, activities, "No such activity (anim_activity.h)");
				// the sequence timer SetActivity prefers
				scriptUILabel("Activity slot");
				changed |= ImGui::SliderInt("##activitySlot", &sequence.activitySlot, 0, MAX_SEQUENCE_TIMERS - 1);
				changed |= scriptUIRefField("Pose parameter", sequence.poseParameter, poseParamNames, s_scriptUIUnknownPoseParam, true);
				changed |= scriptUIRefField("Time parameter", sequence.timeParameter, poseParamNames, s_scriptUIUnknownPoseParam, true);
				changed |= scriptUIField("Frame rate", sequence.frameRate);
				changed |= scriptUIField("Transition time", sequence.transitionTime);
				changed |= scriptUIField("Loop", sequence.loop);
				changed |= scriptUIField("Slot blend", sequence.slotBlend);
				changed |= scriptUIField("Align lengths", sequence.alignLengths);
				ImGui::EndTable();
			}

			ImGui::TextUnformatted("Weights");
			ImGui::SetItemTooltip("The animations blended by the pose parameter, they replace the animation");
			// the weights are spread evenly over the pose parameter range in their order (ComputeAnimationBlend)
			const int poseParamIdx = arrayFindIndexF(poseParams, [&](const MotionPoseParamDesc& poseParam) { return !poseParam.name.CompareCaseIns(sequence.poseParameter); });
			const int numWeights = sequence.weights.animations.numElem();
			changed |= scriptUIRowList("##weights", sequence.weights.animations, s_weightColumns,
				[&](EqString& animation, int index) {
					const bool animationChanged = scriptUIRefCell("##animation", animation, animations, scriptUIUnknownESAAnimation(animation, animations, refs.refsDir));
					ImGui::TableNextColumn();
					ImGui::AlignTextToFramePadding();
					if (poseParamIdx != -1)
					{
						const maVec2& range = poseParams[poseParamIdx].range;
						ImGui::TextDisabled("%g", maLerp(range.x, range.y, numWeights > 1 ? float(index) / float(numWeights - 1) : 0.0f));
					}
					else
					{
						ImGui::TextDisabled("-");
						ImGui::SetItemTooltip("The sequence has no pose parameter");
					}
					return animationChanged;
				},
				[&](const EqString&) { return scriptUIListRemoveReason(sequence.weights.animations, baseLists.weights.animations); }, true);

			ImGui::TextUnformatted("Layers");
			changed |= scriptUIRowList("##layers", sequence.layers, s_layerColumns,
				[&](EqString& layer, int) { return scriptUIRefCell("##sequence", layer, sequenceNames, "No such sequence in the script"); },
				[&](const EqString&) { return scriptUIListRemoveReason(sequence.layers, baseLists.layers); });

			ImGui::TextUnformatted("Events");
			ImGui::SetItemTooltip("Raised when the sequence time passes the frame; the command is an event name or number (anim_events.h)");
			changed |= scriptUIRowList("##events", sequence.events, s_eventColumns,
				[&](MotionEventDesc& event, int) {
					bool rowChanged = scriptUICell("##frame", event.frame);
					// RaiseSequenceEvents takes an unknown name as the event number
					const bool number = event.command.Length() && event.command[0] >= '0' && event.command[0] <= '9';
					rowChanged |= scriptUIRefCell("##command", event.command, eventNames, number ? nullptr : "No such event (anim_events.h)");
					rowChanged |= scriptUICell("##options", event.options);
					return rowChanged;
				},
				[&](const MotionEventDesc&) { return scriptUIListRemoveReason(sequence.events, baseLists.events); });
			return changed;
		},
		[&](const MotionSequenceDesc& sequence) { return scriptUIInBase(base, &MotionSequenceDesc::name, sequence) ? s_scriptUIInherited : nullptr; });
}

// the Add animation button: an ESA file (the path is found in the script directory and its anims
// directory, FindESAFile) or an animation of the FBX source that the script does not have yet
static bool scriptUIAddAnimation(EGFManMotionScript& script, const Array<SharedModel::FBXAnimationInfo>& fbxAnimations, const EGFManMotionScriptRefs& refs)
{
	Array<EqString> names(PP_SL);
	for (const MotionAnimationDesc& animation : script.animations)
		EGFManAddUniqueName(names, animation.name);

	if (ImGui::Button("Add animation"))
		ImGui::OpenPopup("##addAnimation");
	ImGui::SetItemTooltip("Adds an animation of an .esa file or of the FBX source");

	if (!ImGui::BeginPopup("##addAnimation"))
		return false;

	bool changed = false;
	EqString file;
	if (scriptUIAddSourceItems(file, refs.refsDir, refs.newSources, "esa"))
	{
		fnmPathFixSeparators(file);
		EqString path(fnmPathStripExt(file));
		const EqString animsPrefix(EqString::Format("anims%c", CORRECT_PATH_SEPARATOR));
		if (path.Length() > animsPrefix.Length() && !path.Left(animsPrefix.Length()).CompareCaseIns(animsPrefix))
			path = path.Mid(animsPrefix.Length(), path.Length() - animsPrefix.Length());

		MotionAnimationDesc& animation = script.animations.append();
		animation.name = scriptUIUniqueName(names, fnmPathExtractName(path));
		animation.path = path;
		changed = true;
	}

	int numFBX = 0;
	for (const SharedModel::FBXAnimationInfo& fbxAnimation : fbxAnimations)
		numFBX += arrayFindIndexF(script.animations, [&](const MotionAnimationDesc& animation) { return !animation.path.CompareCaseIns(fbxAnimation.name); }) == -1;

	if (ImGui::BeginMenu("FBX animation", numFBX > 0))
	{
		for (const SharedModel::FBXAnimationInfo& fbxAnimation : fbxAnimations)
		{
			const bool added = arrayFindIndexF(script.animations, [&](const MotionAnimationDesc& animation) { return !animation.path.CompareCaseIns(fbxAnimation.name); }) != -1;
			if (!added && ImGui::MenuItem(fbxAnimation.name))
			{
				MotionAnimationDesc& animation = script.animations.append();
				animation.name = scriptUIUniqueName(names, fbxAnimation.name);
				animation.path = fbxAnimation.name;
				changed = true;
			}
		}
		ImGui::EndMenu();
	}
	if (!numFBX && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("%s", script.fbxSource.file.Length() ? "The script has every animation of the FBX source" : "The script has no FBX source");

	ImGui::EndPopup();
	return changed;
}

bool EGFManMotionScript::DrawUI(const EGFManMotionScriptRefs& refs)
{
	const EGFManSourceFile* fbxFile = scriptUIMotionFBX(*this, refs);

	s_scriptUIErrors = ScriptUIErrors{ &refs.errors };

	bool changed = false;
	if (scriptUIHeader("General", "package,model,fbxSource", ImGuiTreeNodeFlags_DefaultOpen) && scriptUIBeginTable("##motionGeneral"))
	{
		changed |= scriptUIField("Package", package);
		changed |= scriptUIField("Model", model);

		// the compiler looks the FBX source up in the anims directory first
		scriptUILabel("FBX source");
		const bool missing = fbxSource.file.Length() && !fbxFile;
		changed |= scriptUISourceFileInput("##fbxSource", fbxSource.file, refs.refsDir, missing, "fbx");

		Array<EqString> meshNames(PP_SL);
		if (fbxFile)
		{
			for (const EGFManSourceModel& sourceModel : fbxFile->models)
				EGFManAddUniqueName(meshNames, sourceModel.name);
		}
		changed |= scriptUIRefField("Mesh filter", fbxSource.meshFilter, meshNames, fbxFile ? "No such mesh in the FBX source" : nullptr);
		ImGui::EndTable();
	}

	// the compiler makes the FBX animations for the skeleton of the mesh filter
	const Array<SharedModel::FBXAnimationInfo> noAnimations(PP_SL);
	const int filterIdx = fbxFile ? arrayFindIndexF(fbxFile->models, [this](const EGFManSourceModel& sourceModel) { return !sourceModel.name.CompareCaseIns(fbxSource.meshFilter); }) : -1;
	const Array<SharedModel::FBXAnimationInfo>& fbxAnimations = filterIdx != -1 && fbxFile->models[filterIdx].bones.numElem() ? fbxFile->animations : noAnimations;

	Array<EqString> animationNames(PP_SL);
	for (const SharedModel::FBXAnimationInfo& fbxAnimation : fbxAnimations)
		EGFManAddUniqueName(animationNames, fbxAnimation.name);
	for (const MotionAnimationDesc& animation : animations)
		EGFManAddUniqueName(animationNames, animation.name);

	Array<EqString> poseParamNames(PP_SL);
	for (const MotionPoseParamDesc& poseParam : poseParameters)
		EGFManAddUniqueName(poseParamNames, poseParam.name);

	const int numAnimations = animations.numElem();
	changed |= scriptUIAddAnimation(*this, fbxAnimations, refs);
	if (animations.numElem() != numAnimations)
		ImGui::SetNextItemOpen(true);
	if (scriptUIHeader("Animations", "animation"))
		changed |= scriptUIMotionAnimationList(animations, animationNames, fbxAnimations, refs);

	if (scriptUIHeader("Pose parameters", "poseParameter"))
		changed |= scriptUIMotionPoseParams(poseParameters, refs);

	if (scriptUIHeader("Sequences", "sequence"))
		changed |= scriptUIMotionSequences(sequences, animationNames, poseParameters, poseParamNames, refs);

	return changed;
}
