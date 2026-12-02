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
static constexpr int s_scriptUITextLength = 512;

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

static bool ScriptUIText(const char* label, EqString& value)
{
	ScriptUILabel(label);

	char buffer[s_scriptUITextLength];
	strncpy(buffer, value.ToCString(), sizeof(buffer) - 1);
	buffer[sizeof(buffer) - 1] = 0;

	ImGui::PushID(label);
	const bool changed = ImGui::InputText("##value", buffer, sizeof(buffer));
	ImGui::PopID();

	if (changed)
		value = buffer;
	return changed;
}

static bool ScriptUIVector(const char* label, Vector3D& value, float speed)
{
	ScriptUILabel(label);
	ImGui::PushID(label);
	const bool changed = ImGui::DragFloat3("##value", &value.x, speed);
	ImGui::PopID();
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

//-------------------------------------------------------------------------------------------------

bool EGFManModelScript::DrawUI()
{
	bool changed = false;
	if (ImGui::CollapsingHeader("General", ImGuiTreeNodeFlags_DefaultOpen) && ScriptUIBeginTable("##modelGeneral"))
	{
		changed |= ScriptUIText("Model file", modelFileName);
		changed |= ScriptUIText("Source path", sourcePath);
		changed |= ScriptUIVector("Global scale", globalScale, 0.01f);
		changed |= ScriptUIVector("Global offset", globalOffset, 0.01f);
		changed |= ScriptUIOptionalBool("No textures", noTextures);
		changed |= ScriptUIOptionalBool("No materials", noMaterials);
		ImGui::EndTable();
	}
	return changed;
}

bool EGFManMotionScript::DrawUI()
{
	bool changed = false;
	if (ImGui::CollapsingHeader("General", ImGuiTreeNodeFlags_DefaultOpen) && ScriptUIBeginTable("##motionGeneral"))
	{
		changed |= ScriptUIText("Package", package);
		changed |= ScriptUIText("Model", model);
		changed |= ScriptUIText("FBX source", fbxSource.file);
		changed |= ScriptUIText("Mesh filter", fbxSource.meshFilter);
		ImGui::EndTable();
	}
	return changed;
}
