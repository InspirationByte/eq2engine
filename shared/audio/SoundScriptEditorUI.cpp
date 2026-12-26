//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: Sound emitter system script editor
//////////////////////////////////////////////////////////////////////////////////

#include "SoundScriptEditorUI.h"

#ifdef SOUNDSCRIPT_EDITOR

#include <imgui.h>
#include <imgui_curve_edit.h>
#include <imnodes.h>

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "ds/MemoryStream.h"
#include "utils/KeyValues.h"
#include "render/IDebugOverlay.h"
#include "eqSoundEmitterSystem.h"
#include "eqSoundEmitterObject.h"
#include "eqSoundEmitterPrivateTypes.h"

// The contents of the bank file is the only data that is edited: the inspector and the graph show the keys
// of the script and change them. The changes go to the emitter system at once (UpdateScriptBank).
//
// An attribute id tells the place of a value: hash of the node name, index and side. Names of the output
// nodes are the same as in SoundScriptDesc, "out_volume".

static constexpr int SNDED_MAX_UNDO = 100;
static constexpr int SNDED_MAX_NODES = SoundNodeDesc::MAX_SOUND_NODES - SOUND_PARAM_COUNT;
static constexpr int SNDED_MAX_NAME = elementsOf(SoundNodeDesc::name) - 1;
static constexpr float SNDED_NODE_WIDTH = 120.0f;
static const char* SNDED_POS_SECTION = "editorNodes";
static const char* SNDED_SOUNDS_PATH = "sounds/";
#define SNDED_LOOP_FACTOR "loopRemainTimeFactor"
static constexpr ImU32 SNDED_ERROR_COLOR = IM_COL32(255, 100, 100, 255);

struct SndEdParamInfo
{
	const char*	label;
	float		max;
	const char*	hint;
};

static const SndEdParamInfo s_sndEdParams[] = {
	{ "volume", 1.0f, nullptr },
	{ "pitch", 8.0f, nullptr },
	{ "high frequencies (hpf)", 1.0f, "Gain of the high frequencies, not a cutoff frequency.\n1 - not filtered, 0 - high frequencies are removed" },
	{ "low frequencies (lpf)", 1.0f, "Gain of the low frequencies, not a cutoff frequency.\n1 - not filtered, 0 - low frequencies are removed" },
	{ "airAbsorption", 10.0f, "Loss of the high frequencies with the distance" },
	{ "rollOff", 8.0f, "How fast the volume falls with the distance" },
	{ "distance", 100.0f, "Reference distance, the volume starts to fall from it" },
	{ "sample volume (svolume)", 1.0f, nullptr },
	{ "sample pitch (spitch)", 8.0f, nullptr },
};
static_assert(elementsOf(s_sndEdParams) == SOUND_PARAM_COUNT, "s_sndEdParams and SOUND_PARAM_COUNT needs to be in sync");

struct SndEdUndoStep : public RefCountedObject<SndEdUndoStep>
{
	KVSection	root;
	EqString	scriptName;
};

struct SndEdBank : public RefCountedObject<SndEdBank>
{
	EqString	name;
	KVSection	root;
	KVSection	saved;
	Array<CRefPtr<SndEdUndoStep>>	undo{ PP_SL };
	Array<CRefPtr<SndEdUndoStep>>	redo{ PP_SL };
	ImGuiID		editedId{ 0 };		// the widget that is dragged, its changes are one undo step
	bool		isLoaded{ false };
	bool		isModified{ false };
};

//-------------------------------------------------------------------------------------------------
// Bank file

static void sndEdCopyRoot(const KVSection& from, KVSection& to)
{
	to.Clear();
	to.SetName(from.GetName());
	from.CopyTo(to);
}

struct SndEdTextBlock
{
	EqString	name;
	int			start{ -1 };		// of the name
	int			bodyStart{ 0 };		// {
	int			end{ 0 };			// after } and ;

	const KVSection*	script{ nullptr };	// nullptr when it is removed
	EqString			newScripts;		// text of the scripts added after it
};

static void sndEdFindTextBlocks(const char* text, int length, const char* fileName, Array<SndEdTextBlock>& blocks)
{
	SndEdTextBlock block;
	int depth = 0;

	KeyValues::Tokenizer(text, length, fileName, 0, [&](int line, const char* dataPtr, const char* sig, va_list& args) {
		const int pos = static_cast<int>(dataPtr - text);
		switch (*sig)
		{
			case 'c':
				if (depth == 0 && block.start == -1 && !strchr(" \t\r\n/;", *dataPtr))
					block.start = pos;
				break;
			case 't':
				if (depth == 0 && !block.name.Length())
					block.name = va_arg(args, char*);
				break;
			case 's':
				if (depth == 0)
					block.bodyStart = pos;
				depth = va_arg(args, int);
				if (depth == 0)
				{
					block.end = pos + (dataPtr[1] == ';' ? 2 : 1);
					blocks.append(block);
					block = SndEdTextBlock();
				}
				break;
			case 'b':
				if (depth == 0)
					block = SndEdTextBlock();
				break;
		}
		return KeyValues::KV_PARSE_RESUME;
	});
}

static EqString sndEdGetScriptText(const KVSection& script, const char* newLine)
{
	CMemoryStream stream(PP_SL);
	stream.Open(FS_OPEN_WRITE, nullptr, 2048);
	stream.Print("{\n");
	KeyValues::WriteText(&stream, script, 1, true);
	stream.Print("}");

	EqString text(reinterpret_cast<const char*>(stream.GetBasePointer()), static_cast<int>(stream.Tell()));
	const int newLineLength = CString::Length(newLine);
	for (int pos = 0; newLineLength > 1 && (pos = text.ReplaceSubstr("\n", newLine, true, pos)) != -1;)
		pos += newLineLength;
	return text;
}

// Text of the file with the changes of the bank. Only the scripts that differ from bank.saved are written again
static void sndEdMakeBankText(const SndEdBank& bank, const char* text, int length, IFileStream& out)
{
	const char* newLine = strstr(text, "\r\n") ? "\r\n" : "\n";

	Array<SndEdTextBlock> blocks{ PP_SL };
	sndEdFindTextBlocks(text, length, bank.name, blocks);
	for (SndEdTextBlock& block : blocks)
		block.script = bank.root.FindSection(block.name, KV_FLAG_SECTION);

	// a renamed script takes the place of the removed one
	EqString firstScripts;
	int lastBlock = -1;
	for (const KVSection& script : bank.root.Keys())
	{
		if (!script.IsSection())
			continue;

		const int idx = arrayFindIndexF(blocks, [&](const SndEdTextBlock& block) { return block.script == &script; });
		if (idx != -1)
		{
			lastBlock = idx;
			continue;
		}

		if (blocks.inRange(lastBlock + 1) && !blocks[lastBlock + 1].script)
		{
			blocks[++lastBlock].script = &script;
			continue;
		}

		EqString& newScripts = lastBlock != -1 ? blocks[lastBlock].newScripts : firstScripts;
		newScripts.Append(EqString::Format("%s%s\"%s\"%s%s;", newLine, newLine, script.GetName(), newLine, sndEdGetScriptText(script, newLine)));
	}

	int pos = 0;
	auto copyTo = [&](int end) {
		out.Write(text + pos, 1, end - pos);
		pos = end;
	};
	auto write = [&](EqStringRef str) {
		out.Write(str.ToCString(), 1, str.Length());
	};

	write(firstScripts);
	for (const SndEdTextBlock& block : blocks)
	{
		if (!block.script)
		{
			copyTo(block.start);
			pos = block.end;
			while (text[pos] == '\r' || text[pos] == '\n')
				++pos;
			continue;
		}

		const bool isRenamed = block.name.CompareCaseIns(block.script->GetName());
		const KVSection* savedScript = bank.saved.FindSection(block.name, KV_FLAG_SECTION);
		if (isRenamed || !savedScript || !savedScript->Equals(*block.script))
		{
			copyTo(isRenamed ? block.start : block.bodyStart);
			if (isRenamed)
				write(EqString::Format("\"%s\"%s", block.script->GetName(), newLine));
			write(sndEdGetScriptText(*block.script, newLine));
			write(";");
			pos = block.end;
		}
		copyTo(block.end);
		write(block.newScripts);
	}
	copyTo(length);
}

// default <key> <value>, the first one with the key is used
static const char* sndEdGetBankDefault(const KVSection& root, const KVSection& script, const char* name)
{
	for (const KVSection& key : root.Keys())
	{
		if (&key == &script)
			break;
		if (!key.IsSection() && !CString::CompareCaseIns(key.GetName(), "default") && !CString::CompareCaseIns(KV_GetValueString(&key, 0, ""), name))
			return KV_GetValueString(&key, 1, "");
	}
	return nullptr;
}

//-------------------------------------------------------------------------------------------------
// Nodes and values of a script

static EqString sndEdFormat(float value)
{
	EqString str = EqString::Format("%.4f", value);
	str = str.TrimChar('0', false, true);
	str = str.TrimChar('.', false, true);
	return (str.Length() && str.Compare("-0")) ? str : EqString("0");
}

static int sndEdMakeAttribId(int nodeId, int idx, bool isOutput)
{
	static_assert(StringId24Bits + SoundNodeDesc::ARRAY_IDX_BITS + 1 <= 31);
	return (nodeId << (SoundNodeDesc::ARRAY_IDX_BITS + 1)) | (idx << 1) | (isOutput ? 1 : 0);
}

static int sndEdGetNodeId(int attribId)
{
	return attribId >> (SoundNodeDesc::ARRAY_IDX_BITS + 1);
}

static int sndEdGetIdx(int attribId)
{
	return (attribId >> 1) & (SoundNodeDesc::MAX_ARRAY_IDX - 1);
}

static int sndEdGetParamNodeId(int paramId)
{
	return StringId24(EqString::Format("out_%s", s_soundParamNames[paramId]));
}

static int sndEdGetParamAttribId(int paramId, int idx = 0)
{
	return sndEdMakeAttribId(sndEdGetParamNodeId(paramId), idx, false);
}

static bool sndEdIsInput(const KVSection& key)
{
	return !key.IsSection() && key.ValueCount() > 0 && !CString::CompareCaseIns(key.GetName(), "input");
}

static bool sndEdIsMixer(const KVSection& key)
{
	return !key.IsSection() && key.ValueCount() > 0 && !CString::CompareCaseIns(key.GetName(), "mixer");
}

static bool sndEdIsNode(const KVSection& key)
{
	return sndEdIsInput(key) || sndEdIsMixer(key);
}

static int sndEdGetParamId(const KVSection& key)
{
	if (key.IsSection() || !key.ValueCount())
		return -1;
	for (int i = 0; i < SOUND_PARAM_COUNT; ++i)
	{
		if (!CString::CompareCaseIns(key.GetName(), s_soundParamNames[i]))
			return i;
	}
	return -1;
}

static const char* sndEdGetNodeName(const KVSection& key)
{
	return key.ValueAt(0).GetString();
}

static int sndEdGetNodeId(const KVSection& key)
{
	return StringId24(sndEdGetNodeName(key));
}

static int sndEdGetFunc(const KVSection& key)
{
	const char* name = KV_GetValueString(&key, 1, "");
	for (int i = 0; i < SOUND_FUNC_COUNT; ++i)
	{
		if (!s_soundFuncTypeDesc[i].name.CompareCaseIns(name))
			return i;
	}
	return -1;
}

static bool sndEdHasCurve(int func)
{
	return func == SOUND_FUNC_SPLINE || func == SOUND_FUNC_FADE;
}

// mixer <name> <func> [fade outputs] <args or the curve input> [curve points]
static int sndEdGetArgStart(int func)
{
	return func == SOUND_FUNC_FADE ? 3 : 2;
}

static int sndEdGetArgCount(const KVSection& key, int func)
{
	if (func == -1)
		return 0;
	const int argCount = s_soundFuncTypeDesc[func].argCount;
	return maMin(key.ValueCount() - sndEdGetArgStart(func), argCount == SOUND_FUNC_ARG_VARIADIC ? static_cast<int>(SoundNodeDesc::MAX_ARRAY_IDX) : argCount);
}

static int sndEdGetOutputCount(const KVSection& key)
{
	if (sndEdIsInput(key))
		return 1;

	const int func = sndEdGetFunc(key);
	if (func == SOUND_FUNC_FADE)
		return maClamp(KV_GetValueInt(&key, 2, 1), 1, static_cast<int>(SoundNodeDesc::MAX_ARRAY_IDX));
	if (func != -1 && s_soundFuncTypeDesc[func].retCount == SOUND_FUNC_ARG_VARIADIC)
		return maMax(sndEdGetArgCount(key, func), 1);
	return 1;
}

static bool sndEdIsArray(const KVSection& key)
{
	const int func = sndEdIsMixer(key) ? sndEdGetFunc(key) : -1;
	return func != -1 && s_soundFuncTypeDesc[func].retCount == SOUND_FUNC_ARG_VARIADIC;
}

static EqString sndEdMakeRef(const KVSection& key, int outputIdx)
{
	return sndEdIsArray(key) ? EqString(EqString::Format("%s[%d]", sndEdGetNodeName(key), outputIdx)) : EqString(sndEdGetNodeName(key));
}

// attribute id of the node output in the value, false when it is a number
static bool sndEdParseRef(const char* value, int& attribId)
{
	if (SoundNodeDesc::IsNumber(value))
		return false;

	const char* idxStr = strchr(value, '[');
	const EqString name(value, idxStr ? static_cast<int>(idxStr - value) : -1);
	const int idx = idxStr ? atoi(idxStr + 1) : 0;
	attribId = sndEdMakeAttribId(StringId24(name), maClamp(idx, 0, SoundNodeDesc::MAX_ARRAY_IDX - 1), true);
	return true;
}

// func(key, valueIdx, attribId) for the values that can be a number or a node
template<typename F>
static void sndEdForEachValue(const KVSection& script, F func)
{
	for (KVSection& key : script.Keys())
	{
		if (sndEdIsMixer(key))
		{
			const int funcType = sndEdGetFunc(key);
			const int argCount = sndEdGetArgCount(key, funcType);
			const int nodeId = sndEdGetNodeId(key);
			for (int i = 0; i < argCount; ++i)
				func(key, sndEdGetArgStart(funcType) + i, sndEdMakeAttribId(nodeId, i, false));
			continue;
		}

		const int paramId = sndEdGetParamId(key);
		if (paramId == -1)
			continue;

		if (paramId < SOUND_PARAM_SAMPLE_VOLUME)
		{
			func(key, 0, sndEdGetParamAttribId(paramId));
			continue;
		}

		const int sampleIdx = key.ValueAt(0).GetInt();
		if (key.ValueCount() > 1 && sampleIdx >= 0 && sampleIdx < MAX_SOUND_SAMPLES_SCRIPT)
			func(key, 1, sndEdGetParamAttribId(paramId, sampleIdx));
	}
}

static KVSection* sndEdFindValue(const KVSection& script, int attribId, int& valueIdx)
{
	KVSection* found = nullptr;
	sndEdForEachValue(script, [&](KVSection& key, int idx, int id) {
		if (found || id != attribId)
			return;
		found = &key;
		valueIdx = idx;
	});
	return found;
}

// nullptr when the script does not have it
static const char* sndEdGetValue(const KVSection& script, int attribId)
{
	int valueIdx = 0;
	const KVSection* key = sndEdFindValue(script, attribId, valueIdx);
	return key ? key->ValueAt(valueIdx).GetString() : nullptr;
}

static KVSection* sndEdFindNode(const KVSection& script, int nodeId)
{
	for (KVSection& key : script.Keys())
	{
		if (sndEdIsNode(key) && sndEdGetNodeId(key) == nodeId)
			return &key;
	}
	return nullptr;
}

static bool sndEdDependsOn(const KVSection& script, int nodeId, int targetId, int depth = 0)
{
	if (nodeId == targetId || depth > SNDED_MAX_NODES)
		return true;

	bool result = false;
	sndEdForEachValue(script, [&](KVSection& key, int valueIdx, int attribId) {
		int refId;
		if (!result && sndEdGetNodeId(attribId) == nodeId && sndEdParseRef(key.ValueAt(valueIdx).GetString(), refId))
			result = sndEdDependsOn(script, sndEdGetNodeId(refId), targetId, depth + 1);
	});
	return result;
}

// Nodes that change the sound
static void sndEdGetUsedNodes(const KVSection& script, Set<int>& usedNodes)
{
	Array<int> queue{ PP_SL };
	for (int i = 0; i < SOUND_PARAM_COUNT; ++i)
		queue.append(sndEdGetParamNodeId(i));

	while (queue.numElem())
	{
		const int nodeId = queue.popBack();
		if (usedNodes.contains(nodeId))
			continue;
		usedNodes.insert(nodeId);

		sndEdForEachValue(script, [&](KVSection& key, int valueIdx, int attribId) {
			int refId;
			if (sndEdGetNodeId(attribId) == nodeId && sndEdParseRef(key.ValueAt(valueIdx).GetString(), refId))
				queue.append(sndEdGetNodeId(refId));
		});
	}
}

// A node must be declared before the keys that use it. The keys that are in the right order stay
static void sndEdSortNodes(KVSection& script)
{
	Array<int> places{ PP_SL };
	Array<KVSection*> nodes{ PP_SL };
	Array<KVSection*> outputs{ PP_SL };
	for (int i = 0; i < script.keys.numElem(); ++i)
	{
		KVSection* key = script.keys[i];
		const int paramId = sndEdGetParamId(*key);
		if (sndEdIsNode(*key))
			nodes.append(key);
		else if (paramId >= SOUND_PARAM_SAMPLE_VOLUME || paramId != -1 && !SoundNodeDesc::IsNumber(key->ValueAt(0).GetString()))
			outputs.append(key);
		else
			continue;
		places.append(i);
	}

	int place = 0;
	while (nodes.numElem())
	{
		int next = 0;	// the first one is taken when they use each other
		for (int i = 0; i < nodes.numElem(); ++i)
		{
			const int nodeId = sndEdGetNodeId(*nodes[i]);
			const bool isWaiting = arrayFindIndexF(nodes, [&](const KVSection* other) {
				return other != nodes[i] && sndEdDependsOn(script, nodeId, sndEdGetNodeId(*other));
			}) != -1;
			if (!isWaiting)
			{
				next = i;
				break;
			}
		}
		// sndEdDependsOn needs all keys in the script
		outputs.insert(nodes[next], place++);
		nodes.removeIndex(next);
	}

	for (int i = 0; i < places.numElem(); ++i)
		script.keys[places[i]] = outputs[i];
}

// value is nullptr to remove the key of an output
static void sndEdSetValue(KVSection& script, int attribId, const char* value)
{
	int valueIdx = 0;
	KVSection* key = sndEdFindValue(script, attribId, valueIdx);
	const int nodeId = sndEdGetNodeId(attribId);
	const int idx = sndEdGetIdx(attribId);

	if (key && value)
	{
		key->SetValue(value, valueIdx);
	}
	else if (key && sndEdIsMixer(*key))
	{
		key->SetValue("0", valueIdx);
	}
	else if (key)
	{
		script.RemoveSection(key);
	}
	else if (value)
	{
		KVSection* node = sndEdFindNode(script, nodeId);
		if (node)
		{
			const int count = sndEdGetArgStart(sndEdGetFunc(*node)) + idx;
			while (node->ValueCount() < count)
				node->AddValue("0");
			node->AddValue(value);
		}
		for (int i = 0; i < SOUND_PARAM_COUNT && !node; ++i)
		{
			if (sndEdGetParamNodeId(i) != nodeId)
				continue;
			KVSection& newKey = script.CreateSection(s_soundParamNames[i]);
			if (i >= SOUND_PARAM_SAMPLE_VOLUME)
				newKey.AddValue(EqString::Format("%d", idx).ToCString());
			newKey.AddValue(value);
		}
	}
	sndEdSortNodes(script);
}

// func(outputIdx) returns the new value for the users of the node output, nullptr makes it a number
template<typename F>
static void sndEdReplaceRefs(KVSection& script, int nodeId, F func)
{
	Array<int> users{ PP_SL };
	sndEdForEachValue(script, [&](KVSection& key, int valueIdx, int attribId) {
		int refId;
		if (sndEdParseRef(key.ValueAt(valueIdx).GetString(), refId) && sndEdGetNodeId(refId) == nodeId)
			users.append(attribId);
	});

	for (int attribId : users)
	{
		int refId = 0;
		sndEdParseRef(sndEdGetValue(script, attribId), refId);
		const EqString value = func(sndEdGetIdx(refId));
		sndEdSetValue(script, attribId, value.Length() ? value.ToCString() : nullptr);
	}
}

// Places of the nodes that were moved in the graph, the game does not read them:
// editorNodes { <node> <x> <y>; }
static KVSection* sndEdFindNodePos(const KVSection& script, const char* nodeName)
{
	const KVSection* section = script.FindSection(SNDED_POS_SECTION, KV_FLAG_SECTION);
	return section ? section->FindSection(nodeName) : nullptr;
}

static void sndEdSetNodePos(KVSection& script, const char* nodeName, const ImVec2& pos)
{
	KVSection* key = sndEdFindNodePos(script, nodeName);
	if (!key)
	{
		KVSection* section = script.FindSection(SNDED_POS_SECTION, KV_FLAG_SECTION);
		key = &(section ? *section : script.CreateSection(SNDED_POS_SECTION)).CreateSection(nodeName);
	}
	key->ClearValues();
	key->AddValue(static_cast<int>(pos.x));
	key->AddValue(static_cast<int>(pos.y));
}

static void sndEdRemoveNode(KVSection& script, int nodeId)
{
	sndEdReplaceRefs(script, nodeId, [](int) { return EqString(); });

	KVSection* key = sndEdFindNode(script, nodeId);
	if (KVSection* pos = sndEdFindNodePos(script, sndEdGetNodeName(*key)))
		script.FindSection(SNDED_POS_SECTION)->RemoveSection(pos);
	script.RemoveSection(key);
}

static void sndEdSetValues(KVSection& key, ArrayCRef<EqString> values)
{
	key.ClearValues();
	for (const EqString& value : values)
		key.AddValue(value.ToCString());
}

// the number of the outputs can become smaller
static void sndEdFixRefs(KVSection& script, const KVSection& key)
{
	const int outputCount = sndEdGetOutputCount(key);
	sndEdReplaceRefs(script, sndEdGetNodeId(key), [&](int idx) {
		return idx < outputCount ? sndEdMakeRef(key, idx) : EqString();
	});
}

static void sndEdSetFunc(KVSection& script, KVSection& key, int func)
{
	const int oldFunc = sndEdGetFunc(key);

	Array<EqString> values{ PP_SL };
	values.append(sndEdGetNodeName(key));
	values.append(EqString(s_soundFuncTypeDesc[func].name));
	if (func == SOUND_FUNC_FADE)
		values.append("2");

	const int oldArgCount = sndEdGetArgCount(key, oldFunc);
	const int argCount = s_soundFuncTypeDesc[func].argCount == SOUND_FUNC_ARG_VARIADIC ? maMax(oldArgCount, 1) : s_soundFuncTypeDesc[func].argCount;
	for (int i = 0; i < argCount; ++i)
		values.append(i < oldArgCount ? key.ValueAt(sndEdGetArgStart(oldFunc) + i).GetString() : "0");

	if (sndEdHasCurve(func))
	{
		if (sndEdHasCurve(oldFunc))
		{
			for (int i = sndEdGetArgStart(oldFunc) + 1; i < key.ValueCount(); ++i)
				values.append(key.ValueAt(i).GetString());
		}
		else
		{
			for (const char* point : { "0", "0", "1", "1" })
				values.append(point);
		}
	}
	sndEdSetValues(key, values);
	sndEdFixRefs(script, key);
}

static int sndEdGetNodeCount(const KVSection& script)
{
	int count = 0;
	for (const KVSection& key : script.Keys())
		count += sndEdIsNode(key) ? 1 : 0;
	return count;
}

static EqString sndEdGetFreeNodeName(const KVSection& script, const char* prefix)
{
	EqString name;
	for (int i = 0; !i || sndEdFindNode(script, StringId24(name)); ++i)
		name = EqString::Format("%s%d", prefix, i);
	return name;
}

static KVSection* sndEdFindWaves(const KVSection& script)
{
	KVSection* waves = script.FindSection("wave", KV_FLAG_SECTION);
	if (!waves)
		waves = script.FindSection("rndwave", KV_FLAG_SECTION);
	return waves ? waves : script.FindSection("wave");
}

static bool sndEdGetWaves(const KVSection& script, Array<EqString>& names)
{
	const KVSection* waves = sndEdFindWaves(script);
	if (waves && waves->IsSection())
	{
		for (const KVSection& wave : waves->Keys("wave"))
			names.append(KV_GetValueString(&wave));
	}
	else if (waves)
	{
		names.append(KV_GetValueString(waves));
	}
	return waves && !CString::CompareCaseIns(waves->GetName(), "rndwave");
}

static void sndEdSetWaves(KVSection& script, ArrayCRef<EqString> names, bool isRandom)
{
	KVSection* waves = sndEdFindWaves(script);
	if (!waves)
		waves = &script.CreateSection("wave");

	waves->Clear();
	waves->SetName(isRandom ? "rndwave" : "wave");
	if (names.numElem() == 1 && !isRandom)
	{
		waves->AddValue(names[0].ToCString());
		return;
	}
	for (const EqString& name : names)
		waves->AddKey("wave", name.ToCString());
}

static void sndEdRemoveWave(KVSection& script, int waveIdx)
{
	Array<EqString> names{ PP_SL };
	const bool isRandom = sndEdGetWaves(script, names);
	names.removeIndex(waveIdx);
	sndEdSetWaves(script, names, isRandom);

	for (int i = script.keys.numElem() - 1; i >= 0; --i)
	{
		KVSection& key = *script.keys[i];
		if (sndEdGetParamId(key) < SOUND_PARAM_SAMPLE_VOLUME)
			continue;
		const int sampleIdx = key.ValueAt(0).GetInt();
		if (sampleIdx == waveIdx)
			script.RemoveSection(&key);
		else if (sampleIdx > waveIdx)
			key.SetValue(EqString::Format("%d", sampleIdx - 1).ToCString(), 0);
	}
}

//-------------------------------------------------------------------------------------------------
// Editor

class CSoundScriptEditor
{
public:
	static void			Draw(bool& open);
	static SndEdBank*	FindBank(const char* name);

private:
	using EditFunc = EqFunction<void(KVSection& script)>;

	static SndEdBank*	GetBank(const char* name);
	static bool			LoadBank(SndEdBank& bank);
	static KVSection*	GetScript();

	static void			Edit(EditFunc&& func, ImGuiID id = ImGui::GetItemID());
	static void			SetValue(int attribId, const EqString& value, ImGuiID id = ImGui::GetItemID());
	static void			ApplyEdit();
	static void			Undo(Array<CRefPtr<SndEdUndoStep>>& from, Array<CRefPtr<SndEdUndoStep>>& to);
	static void			Save();
	static void			Reload();
	static void			Select(const char* bankName, const char* scriptName);
	static void			SetMessage(const char* text, bool isError = false);

	static bool			IsNewScriptName(const char* name);
	static void			AddScript(const char* prefix, const KVSection* copyFrom);

	static void			DrawMenuBar();
	static void			DrawTree();
	static void			DrawScript(KVSection& script);
	static void			DrawPlayback(const KVSection& script, SoundScriptDesc* desc);
	static void			DrawInstances(SoundScriptDesc* desc);

	static void			DrawInspector(KVSection& script);
	static void			DrawSources(KVSection& script);
	static void			DrawParameters(KVSection& script);
	static void			DrawOutputs(KVSection& script);
	static void			DrawInputs(KVSection& script);
	static void			DrawMixers(KVSection& script);
	static void			DrawLevels();
	static void			DrawNodeName(KVSection& script, KVSection& key);
	static void			DrawNumber(int attribId, const char* value, float maxValue);
	static void			DrawValue(KVSection& script, int attribId, const char* value, float maxValue, int excludeNodeId = 0);
	static void			DrawCurve(KVSection& key, const ImVec2& size);
	static void			DrawCurvePoints(KVSection& key);

	static void			DrawGraph(KVSection& script);
	static void			DrawGraphMenu(KVSection& script, const ImVec2& origin);
	static void			DrawGraphPin(KVSection& script, int attribId, const char* label, const char* defaultValue, float maxValue);
	static void			RemoveSelected();

	static EqString				GetParamDefault(const KVSection& script, int paramId);
	static CSoundingObject&		GetTestObject();
	static SoundEmitterData*	GetEmitter();

	static Array<CRefPtr<SndEdBank>>	s_banks;		// open files
	static SndEdBank*					s_bank;
	static EqString						s_scriptName;
	static CWeakPtr<SoundEmitterData>	s_instance;		// emitter of the game that is shown instead of the test sound
	static Map<int, float>				s_testInputs;	// values for the test sound by name hash
	static bool							s_isolate;

	// the keys are not changed while they are drawn
	static EditFunc						s_edit;
	static ImGuiID						s_editId;
	static EqFunction<void()>			s_command;

	static EqString						s_message;
	static bool							s_messageIsError;
	static EqString						s_checkoutPath;	// read-only file that could not be saved

	static int							s_curveNodeId;	// in the curve window
};

Array<CRefPtr<SndEdBank>> CSoundScriptEditor::s_banks{ PP_SL };
SndEdBank* CSoundScriptEditor::s_bank = nullptr;
EqString CSoundScriptEditor::s_scriptName;
CWeakPtr<SoundEmitterData> CSoundScriptEditor::s_instance;
Map<int, float> CSoundScriptEditor::s_testInputs{ PP_SL };
bool CSoundScriptEditor::s_isolate = false;
CSoundScriptEditor::EditFunc CSoundScriptEditor::s_edit;
ImGuiID CSoundScriptEditor::s_editId = 0;
EqFunction<void()> CSoundScriptEditor::s_command;
EqString CSoundScriptEditor::s_message;
bool CSoundScriptEditor::s_messageIsError = false;
EqString CSoundScriptEditor::s_checkoutPath;
int CSoundScriptEditor::s_curveNodeId = 0;

CSoundingObject& CSoundScriptEditor::GetTestObject()
{
	static CSoundingObject s_testObject;
	return s_testObject;
}

SndEdBank* CSoundScriptEditor::FindBank(const char* name)
{
	for (SndEdBank* bank : s_banks)
	{
		if (!bank->name.CompareCaseIns(name))
			return bank;
	}
	return nullptr;
}

SndEdBank* CSoundScriptEditor::GetBank(const char* name)
{
	if (SndEdBank* bank = FindBank(name))
		return bank;

	CRefPtr<SndEdBank> bank = CRefPtr_new(SndEdBank);
	bank->name = name;
	s_banks.append(bank);
	LoadBank(*bank);
	return bank;
}

// false when the bank has no file
bool CSoundScriptEditor::LoadBank(SndEdBank& bank)
{
	KVSection root;
	if (!g_fileSystem->FileExist(bank.name) || !KV_LoadFromFile(bank.name, -1, root))
		return false;

	sndEdCopyRoot(root, bank.root);
	sndEdCopyRoot(root, bank.saved);
	bank.undo.clear();
	bank.redo.clear();
	bank.isModified = false;
	bank.isLoaded = true;
	return true;
}

KVSection* CSoundScriptEditor::GetScript()
{
	return s_bank ? s_bank->root.FindSection(s_scriptName, KV_FLAG_SECTION) : nullptr;
}

void CSoundScriptEditor::SetMessage(const char* text, bool isError)
{
	s_message = text;
	s_messageIsError = isError;
	s_checkoutPath.Empty();
}

// Edits with the same id are one undo step until the mouse is released, 0 is always a new step
void CSoundScriptEditor::Edit(EditFunc&& func, ImGuiID id)
{
	s_edit = std::move(func);
	s_editId = id;
}

void CSoundScriptEditor::SetValue(int attribId, const EqString& value, ImGuiID id)
{
	Edit([attribId, value](KVSection& script) {
		sndEdSetValue(script, attribId, value.Length() ? value.ToCString() : nullptr);
	}, id);
}

void CSoundScriptEditor::ApplyEdit()
{
	KVSection* script = GetScript();
	if (s_edit && script)
	{
		SndEdBank& bank = *s_bank;
		KVSection oldRoot;
		sndEdCopyRoot(bank.root, oldRoot);

		if (!s_editId || bank.editedId != s_editId)
		{
			if (bank.undo.numElem() >= SNDED_MAX_UNDO)
				bank.undo.removeIndex(0);
			CRefPtr<SndEdUndoStep> step = CRefPtr_new(SndEdUndoStep);
			sndEdCopyRoot(bank.root, step->root);
			step->scriptName = s_scriptName;
			bank.undo.append(step);
		}
		bank.redo.clear();

		s_edit(*script);
		bank.editedId = s_editId;
		bank.isModified = !bank.root.Equals(bank.saved);
		g_sounds->UpdateScriptBank(bank.name, bank.root, &oldRoot);
	}
	s_edit = nullptr;

	if (s_bank && !ImGui::IsAnyItemActive())
		s_bank->editedId = 0;
}

void CSoundScriptEditor::Undo(Array<CRefPtr<SndEdUndoStep>>& from, Array<CRefPtr<SndEdUndoStep>>& to)
{
	const CRefPtr<SndEdUndoStep> step = from.popBack();
	CRefPtr<SndEdUndoStep> current = CRefPtr_new(SndEdUndoStep);
	sndEdCopyRoot(s_bank->root, current->root);
	current->scriptName = s_scriptName;
	to.append(current);

	sndEdCopyRoot(step->root, s_bank->root);
	s_bank->isModified = !s_bank->root.Equals(s_bank->saved);
	g_sounds->UpdateScriptBank(s_bank->name, s_bank->root, &current->root);

	// the step can add, rename or remove the script
	if (!GetScript())
		Select(s_bank->name, EqString(step->scriptName));
}

void CSoundScriptEditor::Reload()
{
	KVSection oldRoot;
	sndEdCopyRoot(s_bank->root, oldRoot);
	if (!LoadBank(*s_bank))
	{
		SetMessage("Cannot load the file", true);
		return;
	}
	SetMessage("");
	g_sounds->UpdateScriptBank(s_bank->name, s_bank->root, &oldRoot);
}

void CSoundScriptEditor::Save()
{
	const EqString foundPath = g_fileSystem->FindFilePath(s_bank->name);
	if (!foundPath.Length())
	{
		SetMessage("The file is in a package and cannot be saved", true);
		return;
	}

	const EqString path = g_fileSystem->GetAbsoluteFullPath(SP_DIRECT, foundPath);
	VSSize length = 0;
	char* text = reinterpret_cast<char*>(g_fileSystem->GetFileBuffer(path, &length, SP_ROOT));
	defer{ PPFree(text); };

	CMemoryStream stream(PP_SL);
	stream.Open(FS_OPEN_WRITE, nullptr, length + 4096);
	if (text)
		sndEdMakeBankText(*s_bank, text, static_cast<int>(length), stream);

	// the file could be changed by another program after it was opened
	KVSection check;
	const bool isParsed = text && KeyValues::ParseText(reinterpret_cast<const char*>(stream.GetBasePointer()), stream.Tell(), check, s_bank->name);
	check.SetName(s_bank->root.GetName());
	if (!isParsed || !check.Equals(s_bank->root))
	{
		SetMessage("Not saved, the file was changed outside of the editor. Copy the script to the clipboard and reload the bank", true);
		return;
	}

	IFileStreamPtr file = g_fileSystem->Open(path, FS_OPEN_WRITE, SP_ROOT);
	if (!file)
	{
		SetMessage(EqString::Format("Cannot write %s, it is read-only or used by another program", path), true);
		s_checkoutPath = path;
		return;
	}
	file->Write(stream.GetBasePointer(), 1, stream.Tell());

	sndEdCopyRoot(s_bank->root, s_bank->saved);
	s_bank->isModified = false;
	SetMessage(EqString::Format("Saved %s", path));
}

void CSoundScriptEditor::Select(const char* bankName, const char* scriptName)
{
	s_bank = GetBank(bankName);
	s_scriptName = scriptName;
	s_instance = nullptr;
	s_curveNodeId = 0;
	GetTestObject().StopEmitter(0, true);
}

bool CSoundScriptEditor::IsNewScriptName(const char* name)
{
	return !s_bank->root.FindSection(name) && !g_sounds->FindSoundScript(name);
}

void CSoundScriptEditor::AddScript(const char* prefix, const KVSection* copyFrom)
{
	EqString name = prefix;
	for (int i = 2; !IsNewScriptName(name); ++i)
		name = EqString::Format("%s%d", prefix, i);

	Edit([name, copyFrom](KVSection& script) {
		KVSection& root = s_bank->root;
		KVSection& newScript = root.CreateSection(name);
		if (copyFrom)
			copyFrom->CopyTo(newScript);
		else
			sndEdFindWaves(script)->CopyTo(newScript.CreateSection(sndEdFindWaves(script)->GetName()));	// a script must have a sample

		// after the selected one
		root.keys.popBack();
		root.keys.insert(&newScript, arrayFindIndex(root.keys, &script) + 1);
		Select(s_bank->name, name);
	}, 0);
}

SoundEmitterData* CSoundScriptEditor::GetEmitter()
{
	SoundEmitterData* emitter = s_instance ? s_instance.Ptr() : GetTestObject().FindEmitter(0);
	return emitter && emitter->script ? emitter : nullptr;
}

// value of the parameter when the script does not have the key
EqString CSoundScriptEditor::GetParamDefault(const KVSection& script, int paramId)
{
	const char* value = paramId < SOUND_PARAM_SAMPLE_VOLUME ? sndEdGetBankDefault(s_bank->root, script, s_soundParamNames[paramId]) : nullptr;
	return value ? EqString(value) : sndEdFormat(s_soundParamDefaults[paramId]);
}

//-------------------------------------------------------------------------------------------------
// Widgets

// true when the edit of the text has ended
static bool sndEdInputText(const char* id, const char* value, EqString& newValue, float width = -FLT_MIN)
{
	char buffer[256];
	strncpy(buffer, value, sizeof(buffer));
	buffer[sizeof(buffer) - 1] = 0;

	ImGui::SetNextItemWidth(width);
	ImGui::PushItemFlag(ImGuiItemFlags_LiveEditOnInputText, false);
	const bool isChanged = ImGui::InputText(id, buffer, sizeof(buffer));
	ImGui::PopItemFlag();
	newValue = buffer;
	return isChanged && newValue.Compare(value);
}

// a column with an empty name is for a button
static bool sndEdBeginTable(const char* id, std::initializer_list<const char*> columns, float firstWidth = 200.0f)
{
	if (!ImGui::BeginTable(id, static_cast<int>(columns.size()), ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
		return false;

	for (const char* const& column : columns)
	{
		if (&column == columns.begin())
			ImGui::TableSetupColumn(column, ImGuiTableColumnFlags_WidthFixed, firstWidth);
		else if (*column)
			ImGui::TableSetupColumn(column, ImGuiTableColumnFlags_WidthStretch);
		else
			ImGui::TableSetupColumn(column, ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, ImGui::GetFrameHeight());
	}
	return true;
}

// the checkbox tells if the script has the key, true when it is clicked
static bool sndEdBeginRow(const char* label, const char* hint, bool isSet)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	bool newIsSet = isSet;
	const bool isClicked = ImGui::Checkbox("##set", &newIsSet);
	ImGui::SetItemTooltip("%s", isSet ? "Remove the key, the default value is used" : "Write the key");
	ImGui::SameLine();
	if (isSet)
		ImGui::TextUnformatted(label);
	else
		ImGui::TextDisabled("%s", label);
	if (hint)
		ImGui::SetItemTooltip("%s", hint);
	ImGui::TableNextColumn();
	return isClicked;
}

// maxValue is 0 when the number has no limits
void CSoundScriptEditor::DrawNumber(int attribId, const char* value, float maxValue)
{
	float number = atof(value);
	if (ImGui::DragFloat("##number", &number, maxValue > 0.0f ? maxValue * 0.002f : 0.01f, 0.0f, maxValue, "%.3f"))
		SetValue(attribId, sndEdFormat(number));
}

// A number or a node, the list has the nodes that do not use excludeNodeId
void CSoundScriptEditor::DrawValue(KVSection& script, int attribId, const char* value, float maxValue, int excludeNodeId)
{
	int refId = 0;
	const bool isRef = sndEdParseRef(value, refId);
	const KVSection* refNode = isRef ? sndEdFindNode(script, sndEdGetNodeId(refId)) : nullptr;
	const bool isMissing = isRef && (!refNode || sndEdGetIdx(refId) >= sndEdGetOutputCount(*refNode));

	ImGui::PushID(attribId);
	if (!isRef)
	{
		ImGui::SetNextItemWidth(-ImGui::GetFrameHeight());
		DrawNumber(attribId, value, maxValue);
		ImGui::SameLine(0.0f, 0.0f);
	}
	else
		ImGui::SetNextItemWidth(-FLT_MIN);

	if (isMissing)
		ImGui::PushStyleColor(ImGuiCol_Text, SNDED_ERROR_COLOR);
	const bool isOpen = ImGui::BeginCombo("##node", value, isRef ? 0 : ImGuiComboFlags_NoPreview | ImGuiComboFlags_PopupAlignLeft);
	if (isMissing)
		ImGui::PopStyleColor();

	if (isOpen)
	{
		if (isRef && ImGui::Selectable("<number>"))
			SetValue(attribId, "0", 0);

		for (const KVSection& key : script.Keys())
		{
			if (!sndEdIsNode(key) || excludeNodeId && sndEdDependsOn(script, sndEdGetNodeId(key), excludeNodeId))
				continue;
			for (int i = 0; i < sndEdGetOutputCount(key); ++i)
			{
				const EqString ref = sndEdMakeRef(key, i);
				if (ImGui::Selectable(ref, !ref.Compare(value)))
					SetValue(attribId, ref, 0);
			}
		}
		ImGui::EndCombo();
	}
	else if (isMissing || !isRef)
		ImGui::SetItemTooltip("%s", isMissing ? "The script has no such input or mixer" : "Use an input or a mixer");
	ImGui::PopID();
}

void CSoundScriptEditor::DrawNodeName(KVSection& script, KVSection& key)
{
	EqString newName;
	if (!sndEdInputText("##name", sndEdGetNodeName(key), newName, SNDED_NODE_WIDTH))
		return;

	const int nodeId = sndEdGetNodeId(key);
	const int newNodeId = StringId24(newName);
	bool isValid = newName.Length() > 0 && newName.Length() <= SNDED_MAX_NAME && !SoundNodeDesc::IsNumber(newName) && !strpbrk(newName, "[] \"") && !sndEdFindNode(script, newNodeId);
	for (int i = 0; i < SOUND_PARAM_COUNT; ++i)
		isValid = isValid && sndEdGetParamNodeId(i) != newNodeId;
	if (!isValid)
	{
		SetMessage(EqString::Format("'%s' cannot be the name of the node", newName), true);
		return;
	}

	SetMessage("");
	Edit([&key, newName, nodeId, newNodeId](KVSection& script) {
		// the users are found by the old name
		KVSection newKey;
		key.CopyTo(newKey);
		newKey.SetName(key.GetName());
		newKey.SetValue(newName.ToCString(), 0);
		sndEdReplaceRefs(script, nodeId, [&](int idx) { return sndEdMakeRef(newKey, idx); });
		if (KVSection* pos = sndEdFindNodePos(script, sndEdGetNodeName(key)))
			pos->SetName(newName);
		key.SetValue(newName.ToCString(), 0);
		sndEdSortNodes(script);

		if (s_curveNodeId == nodeId)
			s_curveNodeId = newNodeId;
	}, 0);
}

struct SndEdCurve
{
	static constexpr int MAX_POINTS = SoundSplineDesc::MAX_SPLINE_POINTS;

	ImVec2	points[MAX_POINTS + 2];		// ImGui::Curve touches the points after the last one
	int		count{ 0 };

	SndEdCurve(const KVSection& key)
	{
		const int start = sndEdGetArgStart(sndEdGetFunc(key)) + 1;
		count = maClamp((key.ValueCount() - start) / 2, 0, MAX_POINTS);
		for (int i = 0; i < elementsOf(points); ++i)
			points[i] = i < count ? ImVec2(key.ValueAt(start + i * 2).GetFloat(), key.ValueAt(start + i * 2 + 1).GetFloat()) : ImVec2(-F_INFINITY, 0.0f);
	}

	// numbers that are not changed keep their text
	void Write(KVSection& key) const
	{
		const int start = sndEdGetArgStart(sndEdGetFunc(key)) + 1;
		Array<EqString> values{ PP_SL };
		for (int i = 0; i < start; ++i)
			values.append(key.ValueAt(i).GetString());
		for (int i = 0; i < count * 2; ++i)
		{
			const EqString number = sndEdFormat((i & 1) ? points[i / 2].y : points[i / 2].x);
			const char* oldNumber = KV_GetValueString(&key, start + i, nullptr);
			values.append(oldNumber && !number.Compare(sndEdFormat(atof(oldNumber))) ? EqString(oldNumber) : number);
		}
		sndEdSetValues(key, values);
	}

	void GetRange(ImVec2& rangeMin, ImVec2& rangeMax) const
	{
		rangeMin = ImVec2(count ? points[0].x : 0.0f, 0.0f);
		rangeMax = ImVec2(count ? points[count - 1].x : 1.0f, 1.0f);
		for (int i = 0; i < count; ++i)
		{
			rangeMin.y = maMin(rangeMin.y, points[i].y);
			rangeMax.y = maMax(rangeMax.y, points[i].y);
		}
		if (rangeMax.x - rangeMin.x < 0.001f)
			rangeMax.x = rangeMin.x + 1.0f;
		rangeMax.y += (rangeMax.y - rangeMin.y) * 0.25f;	// to move the points up
	}
};

void CSoundScriptEditor::DrawCurve(KVSection& key, const ImVec2& size)
{
	const SndEdCurve oldCurve(key);
	SndEdCurve curve = oldCurve;
	if (curve.count < 2)
		return;

	// the range must not follow the point while it is dragged
	static ImGuiID s_draggedId = 0;
	static ImVec2 s_rangeMin, s_rangeMax;
	const ImGuiID id = ImGui::GetID("curve");
	int* selection = ImGui::GetStateStorage()->GetIntRef(id, -1);

	if (s_draggedId != id)
	{
		ImVec2 rangeMin, rangeMax;
		curve.GetRange(rangeMin, rangeMax);
		if (*selection != -1)
			s_draggedId = id;
		s_rangeMin = rangeMin;
		s_rangeMax = rangeMax;
	}

	ImGui::Curve(sndEdGetNodeName(key), size, SndEdCurve::MAX_POINTS, curve.points, selection, SoundSplineDesc::splineInterpLinear, s_rangeMin, s_rangeMax);
	if (s_draggedId == id && *selection == -1)
		s_draggedId = 0;
	else if (*selection != -1)
		s_draggedId = id;

	// changes from the menu are not returned by ImGui::Curve
	curve.count = 0;
	while (curve.count < SndEdCurve::MAX_POINTS && curve.points[curve.count].x >= s_rangeMin.x)
		++curve.count;
	if (curve.count < 2 || curve.count == oldCurve.count && !memcmp(curve.points, oldCurve.points, sizeof(ImVec2) * curve.count))
		return;

	Edit([&key, curve](KVSection&) { curve.Write(key); }, id);
}

void CSoundScriptEditor::DrawCurvePoints(KVSection& key)
{
	SndEdCurve curve(key);
	if (!sndEdBeginTable("##points", { "in", "out", "" }))
		return;
	ImGui::TableHeadersRow();

	for (int i = 0; i < curve.count; ++i)
	{
		ImGui::PushID(i);
		ImVec2& point = curve.points[i];

		// the points go in the order of x
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::DragFloat("##x", &point.x, 0.01f, 0.0f, 0.0f, "%.3f"))
		{
			if (i > 0)
				point.x = maMax(point.x, curve.points[i - 1].x);
			if (i + 1 < curve.count)
				point.x = maMin(point.x, curve.points[i + 1].x);
			Edit([&key, curve](KVSection&) { curve.Write(key); });
		}
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::DragFloat("##y", &point.y, 0.005f, 0.0f, 0.0f, "%.3f"))
			Edit([&key, curve](KVSection&) { curve.Write(key); });

		ImGui::TableNextColumn();
		ImGui::BeginDisabled(curve.count <= 2);
		if (ImGui::Button("x"))
		{
			SndEdCurve newCurve = curve;
			for (int j = i; j + 1 < curve.count; ++j)
				newCurve.points[j] = newCurve.points[j + 1];
			--newCurve.count;
			Edit([&key, newCurve](KVSection&) { newCurve.Write(key); }, 0);
		}
		ImGui::EndDisabled();
		ImGui::PopID();
	}
	ImGui::EndTable();

	ImGui::BeginDisabled(curve.count >= SndEdCurve::MAX_POINTS);
	if (ImGui::SmallButton("Add point"))
	{
		curve.points[curve.count] = curve.count ? ImVec2(curve.points[curve.count - 1].x + 1.0f, curve.points[curve.count - 1].y) : ImVec2(0.0f, 0.0f);
		++curve.count;
		Edit([&key, curve](KVSection&) { curve.Write(key); }, 0);
	}
	ImGui::EndDisabled();
}

//-------------------------------------------------------------------------------------------------
// Inspector

static bool sndEdHasSample(const char* wave)
{
	const EqString path = *wave == '$' ? EqString(wave + 1) : EqString(fnmPathCombine(SNDED_SOUNDS_PATH, wave));
	return *wave && g_fileSystem->FileExist(path);
}

// files of the same folder
static bool sndEdDrawWaveList(const char* wave, EqString& newWave)
{
	if (!ImGui::BeginCombo("##files", "", ImGuiComboFlags_NoPreview | ImGuiComboFlags_PopupAlignLeft | ImGuiComboFlags_HeightLarge))
		return false;

	bool isSelected = false;
	const EqString folder = fnmPathExtractPath(wave);
	for (const char* ext : { "wav", "ogg" })
	{
		CFileSystemFind find(fnmPathCombine(SNDED_SOUNDS_PATH, folder, EqString::Format("*.%s", ext)), SP_MOD);
		while (find.Next())
		{
			if (find.IsDirectory())
				continue;
			EqString path = folder.Length() ? EqString(fnmPathCombine(folder, find.GetPath())) : EqString(find.GetPath());
			path.ReplaceChar('\\', '/');
			if (ImGui::Selectable(path, !path.CompareCaseIns(wave)))
			{
				newWave = path;
				isSelected = true;
			}
		}
	}
	ImGui::EndCombo();
	return isSelected;
}

void CSoundScriptEditor::DrawSources(KVSection& script)
{
	Array<EqString> names{ PP_SL };
	bool isRandom = sndEdGetWaves(script, names);

	if (ImGui::Checkbox("Play one random sample", &isRandom))
		Edit([names, isRandom](KVSection& script) { sndEdSetWaves(script, names, isRandom); }, 0);
	ImGui::SetItemTooltip("rndwave, otherwise all samples are played together");

	// svolume and spitch are for the samples that are played together
	const bool hasSampleParams = !isRandom;
	if (hasSampleParams ? !sndEdBeginTable("##waves", { "File", "Volume", "Pitch", "" }, 280.0f) : !sndEdBeginTable("##files", { "File", "" }, 400.0f))
		return;
	ImGui::TableHeadersRow();

	for (int i = 0; i < names.numElem(); ++i)
	{
		ImGui::PushID(i);
		ImGui::TableNextRow();
		ImGui::TableNextColumn();

		const bool isMissing = !sndEdHasSample(names[i]);
		if (isMissing)
			ImGui::PushStyleColor(ImGuiCol_Text, SNDED_ERROR_COLOR);
		EqString newName;
		bool isChanged = sndEdInputText("##file", names[i], newName, -ImGui::GetFrameHeight());
		if (isMissing)
		{
			ImGui::PopStyleColor();
			ImGui::SetItemTooltip("The file is not found");
		}
		ImGui::SameLine(0.0f, 0.0f);
		isChanged = sndEdDrawWaveList(names[i], newName) || isChanged;
		if (isChanged && !sndEdHasSample(newName))
		{
			SetMessage(EqString::Format("Sample '%s' is not found", newName), true);
		}
		else if (isChanged)
		{
			SetMessage("");
			Array<EqString> newNames = names;
			newNames[i] = newName;
			Edit([newNames, isRandom](KVSection& script) { sndEdSetWaves(script, newNames, isRandom); }, 0);
		}

		if (hasSampleParams)
		{
			for (int paramId : { SOUND_PARAM_SAMPLE_VOLUME, SOUND_PARAM_SAMPLE_PITCH })
			{
				ImGui::TableNextColumn();
				if (i >= MAX_SOUND_SAMPLES_SCRIPT)
					continue;
				const int attribId = sndEdGetParamAttribId(paramId, i);
				const char* value = sndEdGetValue(script, attribId);
				DrawValue(script, attribId, value ? EqString(value) : GetParamDefault(script, paramId), s_sndEdParams[paramId].max);
			}
		}

		ImGui::TableNextColumn();
		ImGui::BeginDisabled(names.numElem() <= 1);
		if (ImGui::Button("x"))
			Edit([i](KVSection& script) { sndEdRemoveWave(script, i); }, 0);
		ImGui::EndDisabled();
		ImGui::PopID();
	}
	ImGui::EndTable();

	if (ImGui::SmallButton("Add sample"))
	{
		names.append(names.numElem() ? names.back() : EqString());
		Edit([names, isRandom](KVSection& script) { sndEdSetWaves(script, names, isRandom); }, 0);
	}
}

void CSoundScriptEditor::DrawParameters(KVSection& script)
{
	enum EType { TYPE_BOOL, TYPE_FLOAT, TYPE_CHANNEL };
	struct ParamDesc { const char* name; EType type; float max; const char* hint; };
	static const ParamDesc s_params[] = {
		{ "channel", TYPE_CHANNEL, 0.0f, "Only new sounds get the changed channel" },
		{ "loop", TYPE_BOOL, 0.0f, nullptr },
		{ "is2d", TYPE_BOOL, 0.0f, "Has no position. Only new sounds get the change" },
		{ "maxDistance", TYPE_FLOAT, 1000.0f, "The sound is not played farther from the listener" },
		{ "startLoopTime", TYPE_FLOAT, 10.0f, "Default time of StartLoop, seconds" },
		{ "stopLoopTime", TYPE_FLOAT, 10.0f, "Default time of StopLoop, seconds" },
	};

	if (!sndEdBeginTable("##params", { "Key", "Value" }))
		return;

	const ArrayCRef<ChannelDef> channelTypes(g_sounds->m_channelTypes);
	for (const ParamDesc& param : s_params)
	{
		const KVSection* key = script.FindSection(param.name);
		const char* value = key ? KV_GetValueString(key, 0, "") : sndEdGetBankDefault(s_bank->root, script, param.name);
		EqString newValue = value ? value : "0";
		if (!value && !CString::Compare(param.name, "maxDistance"))
			newValue = sndEdFormat(g_sounds->m_defaultMaxDistance);
		else if (!value && param.type == TYPE_CHANNEL && channelTypes.numElem())
			newValue = channelTypes[0].name;

		ImGui::PushID(param.name);
		const bool isSetClicked = sndEdBeginRow(param.name, param.hint, key);
		bool isChanged = false;
		ImGuiID id = 0;
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (param.type == TYPE_BOOL)
		{
			bool isOn = !newValue.CompareCaseIns("true") || atof(newValue) != 0.0;
			isChanged = ImGui::Checkbox("##value", &isOn);
			if (isChanged)
				newValue = isOn ? "1" : "0";
		}
		else if (param.type == TYPE_FLOAT)
		{
			float number = atof(newValue);
			isChanged = ImGui::DragFloat("##value", &number, param.max * 0.001f, 0.0f, param.max, "%.3f");
			id = ImGui::GetItemID();
			if (isChanged)
				newValue = sndEdFormat(number);
		}
		else if (ImGui::BeginCombo("##value", newValue))
		{
			for (const ChannelDef& channel : channelTypes)
			{
				if (ImGui::Selectable(channel.name, !newValue.CompareCaseIns(channel.name)))
				{
					newValue = channel.name;
					isChanged = true;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::PopID();

		if (isSetClicked || isChanged)
		{
			Edit([name = param.name, newValue, isRemoved = isSetClicked && key](KVSection& script) {
				if (isRemoved)
					script.RemoveSectionByName(name, true);
				else
					script.SetKey(name, newValue.ToCString());
			}, isSetClicked ? 0 : id);
		}
	}
	ImGui::EndTable();
}

void CSoundScriptEditor::DrawOutputs(KVSection& script)
{
	if (!sndEdBeginTable("##outputs", { "Key", "Value" }))
		return;

	for (int paramId = 0; paramId < SOUND_PARAM_SAMPLE_VOLUME; ++paramId)
	{
		const int attribId = sndEdGetParamAttribId(paramId);
		const char* value = sndEdGetValue(script, attribId);
		const EqString shownValue = value ? EqString(value) : GetParamDefault(script, paramId);

		ImGui::PushID(paramId);
		if (sndEdBeginRow(s_sndEdParams[paramId].label, s_sndEdParams[paramId].hint, value))
			SetValue(attribId, value ? EqString() : shownValue, 0);
		DrawValue(script, attribId, shownValue, s_sndEdParams[paramId].max);
		ImGui::PopID();
	}
	ImGui::EndTable();
}

// Range of the node values that matter for the nodes and the outputs that use it. Curves have the points for it,
// numbers of the other mixers move the range. false when nothing is known
static bool sndEdGuessRange(const KVSection& script, int nodeId, float& rangeMin, float& rangeMax, int depth = 0)
{
	bool isFound = false;
	sndEdForEachValue(script, [&](KVSection& key, int valueIdx, int attribId) {
		int refId;
		if (depth > SNDED_MAX_NODES || !sndEdParseRef(key.ValueAt(valueIdx).GetString(), refId) || sndEdGetNodeId(refId) != nodeId)
			return;

		float from = 0.0f;
		float to = 1.0f;
		const int func = sndEdIsMixer(key) ? sndEdGetFunc(key) : -1;
		if (sndEdHasCurve(func))
		{
			const SndEdCurve curve(key);
			if (curve.count < 2)
				return;
			from = curve.points[0].x;
			to = curve.points[curve.count - 1].x;
		}
		else if (func != -1)
		{
			if (!sndEdGuessRange(script, sndEdGetNodeId(key), from, to, depth + 1))
				return;

			const int argIdx = sndEdGetIdx(attribId);
			const char* other = KV_GetValueString(&key, sndEdGetArgStart(func) + 1 - argIdx, "");
			const float number = atof(other);
			if (func == SOUND_FUNC_ADD && SoundNodeDesc::IsNumber(other))
			{
				from -= number;
				to -= number;
			}
			else if (func == SOUND_FUNC_SUB && SoundNodeDesc::IsNumber(other))
			{
				from = argIdx ? number - from : from + number;
				to = argIdx ? number - to : to + number;
			}
			else if (func == SOUND_FUNC_MUL && number != 0.0f)
			{
				from /= number;
				to /= number;
			}
			else if (func == SOUND_FUNC_DIV && number != 0.0f && !argIdx)
			{
				from *= number;
				to *= number;
			}
		}
		else if (s_sndEdParams[sndEdGetParamId(key)].max != 1.0f)
			return;	// only the gains have a known range

		rangeMin = isFound ? maMin(rangeMin, maMin(from, to)) : maMin(from, to);
		rangeMax = isFound ? maMax(rangeMax, maMax(from, to)) : maMax(from, to);
		isFound = true;
	});
	return isFound;
}

static void sndEdAddInput(KVSection& script, const char* name)
{
	script.CreateSection("input").AddValue(name);
	sndEdSortNodes(script);
}

static void sndEdAddMixer(KVSection& script, const char* name, int func)
{
	KVSection& key = script.CreateSection("mixer");
	key.AddValue(name);
	sndEdSetFunc(script, key, func);
	sndEdSortNodes(script);
}

void CSoundScriptEditor::DrawInputs(KVSection& script)
{
	SoundEmitterData* emitter = GetEmitter();

	if (sndEdBeginTable("##inputs", { "Name", "Range", "Test value", "" }, SNDED_NODE_WIDTH + 10.0f))
	{
		ImGui::TableHeadersRow();
		for (KVSection& key : script.Keys())
		{
			if (!sndEdIsInput(key))
				continue;

			const int nodeId = sndEdGetNodeId(key);
			const bool isLoopFactor = nodeId == s_loopRemainTimeFactorNameHash;
			const bool hasRange = key.ValueCount() > 1;
			float range[] = { 0.0f, 1.0f };
			if (hasRange)
			{
				range[0] = KV_GetValueFloat(&key, 1, 0.0f);
				range[1] = KV_GetValueFloat(&key, 2, 1.0f);
			}
			else if (!isLoopFactor)
				sndEdGuessRange(script, nodeId, range[0], range[1]);

			ImGui::PushID(nodeId);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::BeginDisabled(isLoopFactor);
			DrawNodeName(script, key);
			ImGui::EndDisabled();

			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (!hasRange)
				ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			const bool isRangeChanged = ImGui::DragFloat2("##range", range, 0.1f, 0.0f, 0.0f, "%g");
			if (!hasRange)
			{
				ImGui::PopStyleColor();
				ImGui::SetItemTooltip("The script has no range, it is guessed from the mixers");
			}
			if (isRangeChanged)
			{
				Edit([&key, from = sndEdFormat(range[0]), to = sndEdFormat(range[1])](KVSection&) {
					const EqString values[] = { sndEdGetNodeName(key), from, to };
					sndEdSetValues(key, ArrayCRef<EqString>(values, elementsOf(values)));
				}, nodeId);
			}

			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (isLoopFactor)
			{
				float factor = emitter ? emitter->loopCommandTimeFactor : 1.0f;
				ImGui::BeginDisabled();
				ImGui::SliderFloat("##value", &factor, 0.0f, 1.0f);
				ImGui::EndDisabled();
			}
			else
			{
				float value = 0.0f;
				if (s_instance && emitter)
				{
					auto inputIt = emitter->inputs.find(nodeId);
					value = inputIt.atEnd() ? 0.0f : (*inputIt).values[0];
				}
				else
				{
					auto inputIt = s_testInputs.find(nodeId);
					value = inputIt.atEnd() ? 0.0f : *inputIt;
				}

				// the range is only for the speed, the game can set any value
				if (ImGui::DragFloat("##value", &value, maMax(fabsf(range[1] - range[0]) * 0.003f, 0.001f), 0.0f, 0.0f, "%.3f"))
				{
					if (!s_instance)
						s_testInputs[nodeId] = value;
					if (emitter)
						emitter->SetInputValue(nodeId, 0, value);
				}
				ImGui::SetItemTooltip("Value for the sound that is played here, it is not in the file");
			}

			ImGui::TableNextColumn();
			if (ImGui::Button("x"))
				Edit([nodeId](KVSection& script) { sndEdRemoveNode(script, nodeId); }, 0);
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	ImGui::BeginDisabled(sndEdGetNodeCount(script) >= SNDED_MAX_NODES);
	if (ImGui::SmallButton("Add input"))
		Edit([name = sndEdGetFreeNodeName(script, "input")](KVSection& script) { sndEdAddInput(script, name); }, 0);
	if (!sndEdFindNode(script, s_loopRemainTimeFactorNameHash))
	{
		ImGui::SameLine();
		if (ImGui::SmallButton("Add loop fade"))
			Edit([](KVSection& script) { sndEdAddInput(script, SNDED_LOOP_FACTOR); }, 0);
		ImGui::SetItemTooltip(SNDED_LOOP_FACTOR ", the engine sets it: 1 to 0 while the loop fades out, 0 to 1 while it fades in");
	}
	ImGui::EndDisabled();
}

void CSoundScriptEditor::DrawMixers(KVSection& script)
{
	Set<int> usedNodes{ PP_SL };
	sndEdGetUsedNodes(script, usedNodes);

	for (KVSection& key : script.Keys())
	{
		if (!sndEdIsMixer(key))
			continue;

		const int nodeId = sndEdGetNodeId(key);
		const int func = sndEdGetFunc(key);
		const bool isUsed = usedNodes.contains(nodeId);

		ImGui::PushID(nodeId);
		defer{ ImGui::PopID(); };
		if (!isUsed)
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		const bool isOpen = ImGui::TreeNodeEx(EqString::Format("%s  %s%s###mixer", sndEdGetNodeName(key), KV_GetValueString(&key, 1, ""), isUsed ? "" : "  (not used)"),
			ImGuiTreeNodeFlags_Framed);
		if (!isUsed)
			ImGui::PopStyleColor();
		if (!isOpen)
			continue;

		DrawNodeName(script, key);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(SNDED_NODE_WIDTH);
		if (ImGui::BeginCombo("##func", KV_GetValueString(&key, 1, "")))
		{
			for (int i = 0; i < SOUND_FUNC_COUNT; ++i)
			{
				if (ImGui::Selectable(s_soundFuncTypeDesc[i].name, i == func) && i != func)
				{
					Edit([&key, i](KVSection& script) {
						sndEdSetFunc(script, key, i);
						sndEdSortNodes(script);
					}, 0);
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		if (ImGui::Button("Remove"))
			Edit([nodeId](KVSection& script) { sndEdRemoveNode(script, nodeId); }, 0);

		if (func == SOUND_FUNC_FADE)
		{
			int outputCount = sndEdGetOutputCount(key);
			ImGui::SetNextItemWidth(SNDED_NODE_WIDTH);
			if (ImGui::SliderInt("outputs", &outputCount, 1, SoundNodeDesc::MAX_ARRAY_IDX))
			{
				Edit([&key, outputCount](KVSection& script) {
					key.SetValue(EqString::Format("%d", outputCount).ToCString(), 2);
					sndEdFixRefs(script, key);
				});
			}
		}

		const int argCount = sndEdGetArgCount(key, func);
		if (argCount > 0 && ImGui::BeginTable("##args", 2))
		{
			ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 60.0f);
			ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
			for (int i = 0; i < argCount; ++i)
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::AlignTextToFramePadding();
				ImGui::Text(argCount > 1 ? "in[%d]" : "in", i);
				ImGui::TableNextColumn();
				DrawValue(script, sndEdMakeAttribId(nodeId, i, false), key.ValueAt(sndEdGetArgStart(func) + i).GetString(), 0.0f, nodeId);
			}
			ImGui::EndTable();
		}

		if (func != -1 && s_soundFuncTypeDesc[func].argCount == SOUND_FUNC_ARG_VARIADIC)
		{
			ImGui::BeginDisabled(argCount >= SoundNodeDesc::MAX_ARRAY_IDX);
			if (ImGui::SmallButton("Add value"))
				SetValue(sndEdMakeAttribId(nodeId, maMax(argCount, 0), false), "0", 0);
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(argCount <= 1);
			if (ImGui::SmallButton("Remove last"))
			{
				Edit([&key](KVSection& script) {
					Array<EqString> values{ PP_SL };
					for (int i = 0; i < key.ValueCount() - 1; ++i)
						values.append(key.ValueAt(i).GetString());
					sndEdSetValues(key, values);
					sndEdFixRefs(script, key);
				}, 0);
			}
			ImGui::EndDisabled();
		}

		if (sndEdHasCurve(func))
		{
			DrawCurve(key, ImVec2(ImGui::GetContentRegionAvail().x, 140.0f));
			if (ImGui::TreeNode("Points"))
			{
				DrawCurvePoints(key);
				ImGui::TreePop();
			}
		}
		ImGui::TreePop();
	}

	ImGui::BeginDisabled(sndEdGetNodeCount(script) >= SNDED_MAX_NODES);
	if (ImGui::SmallButton("Add mixer"))
		ImGui::OpenPopup("addMixer");
	ImGui::EndDisabled();
	if (ImGui::BeginPopup("addMixer"))
	{
		for (int i = 0; i < SOUND_FUNC_COUNT; ++i)
		{
			if (ImGui::MenuItem(s_soundFuncTypeDesc[i].name))
				Edit([i, name = sndEdGetFreeNodeName(script, "mixer")](KVSection& script) { sndEdAddMixer(script, name, i); }, 0);
		}
		ImGui::EndPopup();
	}
}

// Volume and pitch of the emitter, they are not in the file
void CSoundScriptEditor::DrawLevels()
{
	SoundEmitterData* emitter = GetEmitter();
	if (!emitter)
	{
		ImGui::TextDisabled("Press Play to see the levels");
		return;
	}
	if (!sndEdBeginTable("##levels", { " ", "Volume", "Pitch" }))
		return;
	ImGui::TableHeadersRow();

	auto drawRow = [](const char* label, float volume, float pitch) {
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(label);
		ImGui::TableNextColumn();
		ImGui::ProgressBar(volume, ImVec2(-FLT_MIN, 0.0f), EqString::Format("%.3f", volume));
		ImGui::TableNextColumn();
		ImGui::Text("%.3f", pitch);
	};

	drawRow("result", emitter->virtualParams.volume.x, emitter->virtualParams.pitch);
	const int sampleCount = emitter->soundSource ? maMin(emitter->soundSource->GetSampleCount(), MAX_SOUND_SAMPLES_SCRIPT) : 0;
	for (int i = 0; i < sampleCount && sampleCount > 1; ++i)
		drawRow(EqString::Format("sample %d", i), emitter->sampleVolume[i], emitter->samplePitch[i]);

	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted("game multiplier");
	ImGui::SetItemTooltip("The game code multiplies the volume and pitch of the script by these values (EmitParams, SetVolume, SetPitch).\nThey are not in the file");
	ImGui::TableNextColumn();
	ImGui::SetNextItemWidth(-FLT_MIN);
	float volume = emitter->epVolume;
	if (ImGui::SliderFloat("##volume", &volume, 0.0f, 1.0f, "%.3f"))
		emitter->soundingObj->SetVolume(emitter, volume);
	ImGui::TableNextColumn();
	ImGui::SetNextItemWidth(-FLT_MIN);
	float pitch = emitter->epPitch;
	if (ImGui::SliderFloat("##pitch", &pitch, 0.0f, 4.0f, "%.3f"))
		emitter->soundingObj->SetPitch(emitter, pitch);
	ImGui::EndTable();
}

void CSoundScriptEditor::DrawInspector(KVSection& script)
{
	if (ImGui::CollapsingHeader("Sources", ImGuiTreeNodeFlags_DefaultOpen))
		DrawSources(script);
	if (ImGui::CollapsingHeader("Inputs", ImGuiTreeNodeFlags_DefaultOpen))
		DrawInputs(script);
	if (ImGui::CollapsingHeader("Outputs", ImGuiTreeNodeFlags_DefaultOpen))
		DrawOutputs(script);
	if (ImGui::CollapsingHeader("Levels"))
		DrawLevels();
	if (ImGui::CollapsingHeader("Parameters", ImGuiTreeNodeFlags_DefaultOpen))
		DrawParameters(script);
	if (ImGui::CollapsingHeader("Mixers", ImGuiTreeNodeFlags_DefaultOpen))
		DrawMixers(script);
}

//-------------------------------------------------------------------------------------------------
// Graph

struct SndEdNodePlace
{
	EqString	name;
	int			nodeId{ 0 };
	ImVec2		pos;
};

// Nodes that were not moved are in columns, a node is to the right of the ones it uses
static void sndEdGetNodePlaces(const KVSection& script, Array<SndEdNodePlace>& places)
{
	constexpr float COLUMN_WIDTH = SNDED_NODE_WIDTH + 70.0f;
	constexpr float NODE_SPACE = 35.0f;

	Map<int, int> columns{ PP_SL };
	Array<float> heights{ PP_SL };
	int lastColumn = 0;

	auto addPlace = [&](const char* name, int column, float height) {
		while (heights.numElem() <= column)
			heights.append(0.0f);

		SndEdNodePlace& place = places.append();
		place.name = name;
		place.nodeId = StringId24(name);
		place.pos = ImVec2(column * COLUMN_WIDTH, maFloor(heights[column]));
		if (const KVSection* pos = sndEdFindNodePos(script, name))
			place.pos = ImVec2(KV_GetValueInt(pos, 0), KV_GetValueInt(pos, 1));
		heights[column] += height + NODE_SPACE;
	};

	const float lineHeight = ImGui::GetFrameHeightWithSpacing();
	for (const KVSection& key : script.Keys())
	{
		if (!sndEdIsNode(key))
			continue;

		const int func = sndEdIsMixer(key) ? sndEdGetFunc(key) : -1;
		const int argCount = sndEdGetArgCount(key, func);
		int column = sndEdIsMixer(key) ? 1 : 0;
		for (int i = 0; i < argCount; ++i)
		{
			int refId;
			if (!sndEdParseRef(key.ValueAt(sndEdGetArgStart(func) + i).GetString(), refId))
				continue;
			auto it = columns.find(sndEdGetNodeId(refId));
			if (!it.atEnd())
				column = maMax(column, *it + 1);
		}
		columns.insert(sndEdGetNodeId(key), column);
		lastColumn = maMax(lastColumn, column);

		const int lineCount = 2 + maMax(argCount, 0) + sndEdGetOutputCount(key);
		addPlace(sndEdGetNodeName(key), column, lineCount * lineHeight + (sndEdHasCurve(func) ? 60.0f : 0.0f));
	}

	Array<EqString> waves{ PP_SL };
	const bool isRandom = sndEdGetWaves(script, waves);
	for (int i = 0; i < SOUND_PARAM_COUNT; ++i)
		addPlace(EqString::Format("out_%s", s_soundParamNames[i]), lastColumn + 1, lineHeight * (i < SOUND_PARAM_SAMPLE_VOLUME || isRandom ? 2 : 1 + waves.numElem()));
}

void CSoundScriptEditor::RemoveSelected()
{
	Array<int> nodes{ PP_SL };
	Array<int> links{ PP_SL };
	nodes.setNum(ImNodes::NumSelectedNodes());
	links.setNum(ImNodes::NumSelectedLinks());
	if (nodes.numElem())
		ImNodes::GetSelectedNodes(nodes.ptr());
	if (links.numElem())
		ImNodes::GetSelectedLinks(links.ptr());
	ImNodes::ClearNodeSelection();
	ImNodes::ClearLinkSelection();

	Edit([nodes, links](KVSection& script) {
		for (int attribId : links)
			sndEdSetValue(script, attribId, nullptr);
		for (int nodeId : nodes)
		{
			if (sndEdFindNode(script, nodeId))
				sndEdRemoveNode(script, nodeId);
		}
	}, 0);
}

void CSoundScriptEditor::DrawGraphMenu(KVSection& script, const ImVec2& origin)
{
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
	defer{ ImGui::PopStyleVar(); };

	if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !ImGui::IsAnyItemHovered())
		ImGui::OpenPopup("graphMenu");

	if (!ImGui::BeginPopup("graphMenu"))
		return;
	defer{ ImGui::EndPopup(); };

	const ImVec2 mousePos = ImGui::GetMousePosOnOpeningCurrentPopup();
	const ImVec2 panning = ImNodes::EditorContextGetPanning();
	const ImVec2 pos(mousePos.x - origin.x - panning.x, mousePos.y - origin.y - panning.y);

	const bool canAdd = sndEdGetNodeCount(script) < SNDED_MAX_NODES;
	const bool canAddLoopFactor = canAdd && !sndEdFindNode(script, s_loopRemainTimeFactorNameHash);
	EqString inputName;
	if (ImGui::MenuItem("Add input", nullptr, false, canAdd))
		inputName = sndEdGetFreeNodeName(script, "input");
	if (ImGui::MenuItem("Add loop fade", nullptr, false, canAddLoopFactor))
		inputName = SNDED_LOOP_FACTOR;
	if (inputName.Length())
	{
		Edit([inputName, pos](KVSection& script) {
			sndEdAddInput(script, inputName);
			sndEdSetNodePos(script, inputName, pos);
		}, 0);
	}

	if (ImGui::BeginMenu("Add mixer", canAdd))
	{
		for (int i = 0; i < SOUND_FUNC_COUNT; ++i)
		{
			if (!ImGui::MenuItem(s_soundFuncTypeDesc[i].name))
				continue;
			Edit([i, name = sndEdGetFreeNodeName(script, "mixer"), pos](KVSection& script) {
				sndEdAddMixer(script, name, i);
				sndEdSetNodePos(script, name, pos);
			}, 0);
		}
		ImGui::EndMenu();
	}
	ImGui::Separator();
	if (ImGui::MenuItem("Remove selected", "Delete", false, ImNodes::NumSelectedNodes() || ImNodes::NumSelectedLinks()))
		RemoveSelected();
	if (ImGui::MenuItem("Arrange nodes", nullptr, false, script.FindSection(SNDED_POS_SECTION)))
		Edit([](KVSection& script) { script.RemoveSectionByName(SNDED_POS_SECTION, true); }, 0);
	ImGui::SetItemTooltip("Forget the places of the moved nodes");
}

void CSoundScriptEditor::DrawGraphPin(KVSection& script, int attribId, const char* label, const char* defaultValue, float maxValue)
{
	const char* value = sndEdGetValue(script, attribId);
	int refId;

	ImNodes::BeginInputAttribute(attribId);
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(label);
	if (!value || !sndEdParseRef(value, refId))
	{
		ImGui::SameLine();
		ImGui::SetNextItemWidth(SNDED_NODE_WIDTH - ImGui::CalcTextSize(label).x - ImGui::GetStyle().ItemSpacing.x);
		ImGui::PushID(attribId);
		DrawNumber(attribId, value ? value : defaultValue, maxValue);
		ImGui::PopID();
	}
	ImNodes::EndInputAttribute();
}

void CSoundScriptEditor::DrawGraph(KVSection& script)
{
	Set<int> usedNodes{ PP_SL };
	sndEdGetUsedNodes(script, usedNodes);

	Array<SndEdNodePlace> places{ PP_SL };
	sndEdGetNodePlaces(script, places);

	static bool s_isDragging = false;
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left))
		s_isDragging = false;

	ImNodes::BeginNodeEditor();
	DrawGraphMenu(script, ImGui::GetCursorScreenPos());

	// the user moves them until the mouse is released
	for (int i = 0; i < places.numElem() && !s_isDragging; ++i)
		ImNodes::SetNodeGridSpacePos(places[i].nodeId, places[i].pos);

	auto pushTitleColor = [](int r, int g, int b) {
		ImNodes::PushColorStyle(ImNodesCol_TitleBar, IM_COL32(r, g, b, 255));
		ImNodes::PushColorStyle(ImNodesCol_TitleBarHovered, IM_COL32(r + 20, g + 20, b + 20, 255));
		ImNodes::PushColorStyle(ImNodesCol_TitleBarSelected, IM_COL32(r + 40, g + 40, b + 40, 255));
	};
	auto popColors = [] {
		for (int i = 0; i < 3; ++i)
			ImNodes::PopColorStyle();
	};

	for (KVSection& key : script.Keys())
	{
		if (!sndEdIsNode(key))
			continue;

		const int nodeId = sndEdGetNodeId(key);
		const int func = sndEdIsMixer(key) ? sndEdGetFunc(key) : -1;
		const bool isUsed = usedNodes.contains(nodeId);
		if (!isUsed)
		{
			ImNodes::PushColorStyle(ImNodesCol_NodeBackground, IM_COL32(100, 15, 15, 128));
			ImNodes::PushColorStyle(ImNodesCol_NodeBackgroundHovered, IM_COL32(120, 25, 25, 128));
			ImNodes::PushColorStyle(ImNodesCol_NodeBackgroundSelected, IM_COL32(130, 45, 45, 128));
		}
		if (sndEdIsMixer(key))
			pushTitleColor(200, 90, 50);
		else
			pushTitleColor(41, 74, 122);

		ImGui::PushID(nodeId);
		ImNodes::BeginNode(nodeId);
		ImNodes::BeginNodeTitleBar();
		ImGui::TextUnformatted(sndEdIsMixer(key) ? KV_GetValueString(&key, 1, "") : "input");
		ImNodes::EndNodeTitleBar();
		ImGui::BeginDisabled(nodeId == s_loopRemainTimeFactorNameHash);
		DrawNodeName(script, key);
		ImGui::EndDisabled();

		const int argCount = sndEdGetArgCount(key, func);
		for (int i = 0; i < argCount; ++i)
			DrawGraphPin(script, sndEdMakeAttribId(nodeId, i, false), argCount > 1 ? EqString(EqString::Format("in[%d]", i)) : EqString("in"), "0", 0.0f);

		// a link to the free pin adds a value
		if (func != -1 && s_soundFuncTypeDesc[func].argCount == SOUND_FUNC_ARG_VARIADIC && argCount < SoundNodeDesc::MAX_ARRAY_IDX)
		{
			ImNodes::BeginInputAttribute(sndEdMakeAttribId(nodeId, maMax(argCount, 0), false), ImNodesPinShape_Circle);
			ImGui::TextDisabled("+");
			ImNodes::EndInputAttribute();
		}

		if (sndEdHasCurve(func))
		{
			SndEdCurve curve(key);
			ImVec2 rangeMin, rangeMax;
			curve.GetRange(rangeMin, rangeMax);
			if (curve.count >= 2 && ImGui::CurveFrame("##curve", ImVec2(SNDED_NODE_WIDTH, 50.0f), SndEdCurve::MAX_POINTS, curve.points, SoundSplineDesc::splineInterpLinear, rangeMin, rangeMax))
				s_curveNodeId = nodeId;
		}

		const int outputCount = sndEdGetOutputCount(key);
		for (int i = 0; i < outputCount; ++i)
		{
			const EqString label = outputCount > 1 ? EqString(EqString::Format("out[%d]", i)) : EqString("out");
			ImNodes::BeginOutputAttribute(sndEdMakeAttribId(nodeId, i, true));
			ImGui::Indent(SNDED_NODE_WIDTH - ImGui::CalcTextSize(label).x);
			ImGui::TextUnformatted(label);
			ImNodes::EndOutputAttribute();
		}
		ImNodes::EndNode();
		ImGui::PopID();

		popColors();
		if (!isUsed)
			popColors();
	}

	Array<EqString> waves{ PP_SL };
	const int sampleParamCount = sndEdGetWaves(script, waves) ? 1 : maMin(waves.numElem(), MAX_SOUND_SAMPLES_SCRIPT);
	pushTitleColor(160, 45, 45);
	for (int paramId = 0; paramId < SOUND_PARAM_COUNT; ++paramId)
	{
		const int count = paramId < SOUND_PARAM_SAMPLE_VOLUME ? 1 : sampleParamCount;
		ImNodes::BeginNode(sndEdGetParamNodeId(paramId));
		ImNodes::BeginNodeTitleBar();
		ImGui::TextUnformatted(s_sndEdParams[paramId].label);
		ImNodes::EndNodeTitleBar();
		for (int i = 0; i < count; ++i)
			DrawGraphPin(script, sndEdGetParamAttribId(paramId, i), count > 1 ? EqString(EqString::Format("in[%d]", i)) : EqString("in"), GetParamDefault(script, paramId), s_sndEdParams[paramId].max);
		ImNodes::EndNode();
	}
	popColors();

	// a value has one link, so the link has the id of the value
	sndEdForEachValue(script, [&](KVSection& key, int valueIdx, int attribId) {
		int refId;
		if (!sndEdParseRef(key.ValueAt(valueIdx).GetString(), refId))
			return;
		const KVSection* node = sndEdFindNode(script, sndEdGetNodeId(refId));
		const bool isPinDrawn = sndEdIsMixer(key) || sndEdGetIdx(attribId) < sampleParamCount;
		if (node && isPinDrawn && sndEdGetIdx(refId) < sndEdGetOutputCount(*node))
			ImNodes::Link(attribId, refId, attribId);
	});

	if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		s_isDragging = true;
	ImNodes::EndNodeEditor();

	if (s_isDragging && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
	{
		s_isDragging = false;
		int movedCount = 0;
		for (SndEdNodePlace& place : places)
		{
			const ImVec2 nodePos = ImNodes::GetNodeGridSpacePos(place.nodeId);
			const ImVec2 newPos(maFloor(nodePos.x + 0.5f), maFloor(nodePos.y + 0.5f));
			if (newPos.x == place.pos.x && newPos.y == place.pos.y)
				continue;
			place.pos = newPos;
			QuickSwap(place, places[movedCount++]);
		}
		places.setNum(movedCount);
		if (movedCount)
		{
			Edit([places](KVSection& script) {
				for (const SndEdNodePlace& place : places)
					sndEdSetNodePos(script, place.name, place.pos);
			}, 0);
		}
	}

	int outputId, inputId;
	if (ImNodes::IsLinkCreated(&outputId, &inputId))
	{
		if (!(outputId & 1))
			QuickSwap(outputId, inputId);
		if (sndEdDependsOn(script, sndEdGetNodeId(outputId), sndEdGetNodeId(inputId)))
		{
			SetMessage("Nodes cannot use each other in a circle", true);
		}
		else
		{
			SetMessage("");
			SetValue(inputId, sndEdMakeRef(*sndEdFindNode(script, sndEdGetNodeId(outputId)), sndEdGetIdx(outputId)), 0);
		}
	}

	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Delete, false)
		&& (ImNodes::NumSelectedNodes() || ImNodes::NumSelectedLinks()))
	{
		RemoveSelected();
	}
}

//-------------------------------------------------------------------------------------------------
// Window

void CSoundScriptEditor::DrawInstances(SoundScriptDesc* desc)
{
	auto getLabel = [](const SoundEmitterData* emitter) {
		const float distance = maLength(emitter->virtualParams.position - g_audioSystem->GetListenerPosition());
		return EqString(EqString::Format("%.0f m%s", distance, emitter->soundSource ? "" : ", silent"));
	};

	ImGui::SetNextItemWidth(180.0f);
	if (!ImGui::BeginCombo("Emitter", s_instance ? getLabel(s_instance.Ptr()) : EqString("Test sound")))
		return;

	if (ImGui::Selectable("Test sound", !s_instance))
		s_instance = nullptr;
	for (auto objIt = g_sounds->m_soundingObjects.begin(); !objIt.atEnd(); ++objIt)
	{
		CSoundingObject* obj = objIt.key();
		if (obj == &GetTestObject())
			continue;
		for (auto it = obj->m_emitters.begin(); !it.atEnd(); ++it)
		{
			SoundEmitterData* emitter = *it;
			if (emitter->script != desc)
				continue;
			ImGui::PushID(emitter);
			if (ImGui::Selectable(getLabel(emitter), s_instance.Ptr() == emitter))
				s_instance.Assign(emitter);
			ImGui::PopID();
		}
	}
	ImGui::EndCombo();
}

void CSoundScriptEditor::DrawPlayback(const KVSection& script, SoundScriptDesc* desc)
{
	if (!desc)
	{
		ImGui::TextDisabled("The bank is not loaded by the game");
		return;
	}

	SoundEmitterData* emitter = GetEmitter();
	CSoundingObject& testObject = GetTestObject();
	if (ImGui::Button("Play"))
	{
		if (s_instance)
		{
			emitter->soundingObj->PlayEmitter(emitter, true);
		}
		else
		{
			EmitParams params(desc->name, EMITSOUND_FLAG_FORCE_CACHED | EMITSOUND_FLAG_FORCE_2D);
			for (const KVSection& key : script.Keys())
			{
				if (!sndEdIsInput(key) || params.inputs.numElem() >= params.inputs.numAllocated())
					continue;
				auto it = s_testInputs.find(sndEdGetNodeId(key));
				if (!it.atEnd())
					params.inputs.append({ it.key(), *it });
			}
			testObject.EmitSound(0, &params);
		}
	}

	CSoundingObject* obj = emitter ? emitter->soundingObj : nullptr;
	ImGui::BeginDisabled(!emitter);
	ImGui::SameLine();
	if (ImGui::Button("Pause"))
		obj->PauseEmitter(emitter);
	ImGui::SameLine();
	if (ImGui::Button("Stop"))
		obj->StopEmitter(emitter, false);
	if (desc->loop)
	{
		ImGui::SameLine();
		if (ImGui::Button("Fade in"))
			obj->StartLoop(emitter);
		ImGui::SetItemTooltip("StartLoop");
		ImGui::SameLine();
		if (ImGui::Button("Fade out"))
			obj->StopLoop(emitter);
		ImGui::SetItemTooltip("StopLoop");
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::Checkbox("Isolate", &s_isolate);
	ImGui::SetItemTooltip("Mute all other sounds");
	ImGui::SameLine();
	DrawInstances(desc);

#ifdef ENABLE_DEBUG_DRAWING
	if (s_instance)
	{
		DbgSphere()
			.Position(s_instance->virtualParams.position)
			.Radius(s_instance->virtualParams.referenceDistance + 0.25f)
			.Color(color_green);
	}
#endif // ENABLE_DEBUG_DRAWING
}

void CSoundScriptEditor::DrawScript(KVSection& script)
{
	EqString newName;
	if (sndEdInputText("##script", s_scriptName, newName, -160.0f))
	{
		// the letter case can be changed too
		if (!newName.Length() || strchr(newName, '"') || newName.CompareCaseIns(s_scriptName) && !IsNewScriptName(newName))
		{
			SetMessage(EqString::Format("'%s' cannot be the name of the sound or already exists", newName), true);
		}
		else
		{
			SetMessage("");
			Edit([newName](KVSection& script) {
				script.SetName(newName);
				Select(s_bank->name, newName);
			}, 0);
		}
	}
	ImGui::SetItemTooltip("Name of the sound. The game uses it, so a renamed sound can become silent");
	ImGui::SameLine();
	if (ImGui::Button("Copy"))
		AddScript(EqString::Format("%s_copy", s_scriptName), &script);
	ImGui::SameLine();
	if (ImGui::Button("Remove"))
	{
		Edit([](KVSection& script) {
			KVSection& root = s_bank->root;
			int next = arrayFindIndex(root.keys, &script);
			root.RemoveSection(&script);
			next = maMin(next, root.keys.numElem() - 1);
			while (next >= 0 && !root.keys[next]->IsSection())
				--next;
			Select(s_bank->name, next >= 0 ? root.keys[next]->GetName() : "");
		}, 0);
	}

	SoundScriptDesc* desc = g_sounds->FindSoundScript(s_scriptName);
	if (s_instance && s_instance->script != desc)
		s_instance = nullptr;
	g_sounds->m_dbgFilterSound = desc;
	g_sounds->m_isolateSound = s_isolate ? desc : nullptr;
	DrawPlayback(script, desc);

	if (!ImGui::BeginTabBar("##tabs"))
		return;
	if (ImGui::BeginTabItem("Inspector"))
	{
		if (ImGui::BeginChild("##scroll"))
			DrawInspector(script);
		ImGui::EndChild();
		ImGui::EndTabItem();
	}
	if (ImGui::BeginTabItem("Graph"))
	{
		DrawGraph(script);
		ImGui::EndTabItem();
	}
	ImGui::EndTabBar();
}

void CSoundScriptEditor::DrawTree()
{
	static char s_filter[64]{ 0 };
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputTextWithHint("##filter", "Filter", s_filter, sizeof(s_filter));

	// the banks of the game and the opened ones that the game has unloaded
	Array<EqString> bankNames{ PP_SL };
	for (const auto& bank : g_sounds->m_allSounds)
		bankNames.append(bank.name);
	for (const SndEdBank* bank : s_banks)
	{
		if (arrayFindIndexF(bankNames, [bank](const EqString& name) { return !name.CompareCaseIns(bank->name); }) == -1)
			bankNames.append(bank->name);
	}
	arraySort(bankNames, [](const EqString& a, const EqString& b) { return a.CompareCaseIns(b); });

	if (!ImGui::BeginChild("##tree"))
	{
		ImGui::EndChild();
		return;
	}

	for (const EqString& bankName : bankNames)
	{
		const SndEdBank* bank = *s_filter ? GetBank(bankName) : FindBank(bankName);
		auto isShown = [&](const KVSection& script) {
			return script.IsSection() && (!*s_filter || CString::SubStringCaseIns(script.GetName(), s_filter));
		};
		if (*s_filter)
		{
			bool hasShown = false;
			for (const KVSection& script : bank->root.Keys())
				hasShown = hasShown || isShown(script);
			if (!hasShown)
				continue;
			ImGui::SetNextItemOpen(true);
		}

		const bool isOpen = ImGui::TreeNodeEx(EqString::Format("%s%s###%s", fnmPathExtractName(bankName), bank && bank->isModified ? "*" : "", bankName), ImGuiTreeNodeFlags_SpanAvailWidth);
		ImGui::SetItemTooltip("%s", bankName.ToCString());
		if (!isOpen)
			continue;

		bank = GetBank(bankName);
		if (!bank->isLoaded)
			ImGui::TextDisabled("The bank has no file");
		for (const KVSection& script : bank->root.Keys())
		{
			if (!isShown(script))
				continue;

			bool isModified = false;
			if (bank->isModified)
			{
				const KVSection* savedScript = bank->saved.FindSection(script.GetName(), KV_FLAG_SECTION);
				isModified = !savedScript || !savedScript->Equals(script);
			}
			const bool isSelected = bank == s_bank && !s_scriptName.CompareCaseIns(script.GetName());
			ImGui::TreeNodeEx(EqString::Format("%s%s###%s", script.GetName(), isModified ? "*" : "", script.GetName()),
				ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_NoTreePushOnOpen | (isSelected ? ImGuiTreeNodeFlags_Selected : 0));
			if (ImGui::IsItemClicked() && !isSelected)
				s_command = [bankName, scriptName = EqString(script.GetName())] { Select(bankName, scriptName); };
		}
		ImGui::TreePop();
	}
	ImGui::EndChild();
}

void CSoundScriptEditor::DrawMenuBar()
{
	if (!ImGui::BeginMenuBar())
		return;

	const KVSection* script = GetScript();
	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("Save bank", nullptr, false, s_bank && s_bank->isModified))
			s_command = [] { Save(); };
		if (ImGui::MenuItem("Reload bank", nullptr, false, s_bank && s_bank->isLoaded))
			s_command = [] { Reload(); };
		ImGui::SetItemTooltip("Read the file again, the edits are lost");
		ImGui::Separator();
		if (ImGui::MenuItem("Copy script to clipboard", nullptr, false, script))
			ImGui::SetClipboardText(EqString::Format("\"%s\"\n%s;\n", script->GetName(), sndEdGetScriptText(*script, "\n")));
		ImGui::EndMenu();
	}
	if (ImGui::MenuItem("Add script", nullptr, false, script && sndEdFindWaves(*script)))
		AddScript("new.sound", nullptr);
	if (ImGui::MenuItem("Undo", nullptr, false, s_bank && s_bank->undo.numElem()))
		s_command = [] { Undo(s_bank->undo, s_bank->redo); };
	if (ImGui::MenuItem("Redo", nullptr, false, s_bank && s_bank->redo.numElem()))
		s_command = [] { Undo(s_bank->redo, s_bank->undo); };
	ImGui::EndMenuBar();
}

void CSoundScriptEditor::Draw(bool& open)
{
	// the job uses the emitters
	Threading::CEqSignal* updateSignal = g_sounds->GetSignal();
	if (updateSignal)
		updateSignal->Wait();

	g_sounds->m_isolateSound = nullptr;
	g_sounds->m_dbgFilterSound = nullptr;
	if (!open || !updateSignal)
		return;

	ImGui::SetNextWindowSize(ImVec2(950.0f, 750.0f), ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Sound script editor", &open, ImGuiWindowFlags_MenuBar))
	{
		DrawMenuBar();
		ImGui::TextDisabled("%s%s", s_bank ? s_bank->name.ToCString() : "", s_bank && s_bank->isModified ? "*" : "");
		if (s_message.Length())
		{
			ImGui::PushTextWrapPos(0.0f);
			if (s_messageIsError)
				ImGui::PushStyleColor(ImGuiCol_Text, SNDED_ERROR_COLOR);
			ImGui::TextUnformatted(s_message);
			if (s_messageIsError)
				ImGui::PopStyleColor();
			ImGui::PopTextWrapPos();
		}
		if (s_checkoutPath.Length() && ImGui::Button("Copy 'p4 edit' command"))
			ImGui::SetClipboardText(EqString::Format("p4 edit \"%s\"", s_checkoutPath));

		KVSection* script = GetScript();
		if (ImGui::BeginTable("##layout", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			ImGui::TableSetupColumn("Tree", ImGuiTableColumnFlags_WidthFixed, 240.0f);
			ImGui::TableSetupColumn("Script", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableNextRow();

			ImGui::TableNextColumn();
			DrawTree();

			ImGui::TableNextColumn();
			if (script)
				DrawScript(*script);
			else
				ImGui::TextDisabled("Select a sound");
			ImGui::EndTable();
		}

		KVSection* curveKey = script && s_curveNodeId ? sndEdFindNode(*script, s_curveNodeId) : nullptr;
		if (curveKey && sndEdIsMixer(*curveKey) && sndEdHasCurve(sndEdGetFunc(*curveKey)))
		{
			bool isCurveOpen = true;
			ImGui::SetNextWindowSize(ImVec2(620.0f, 420.0f), ImGuiCond_FirstUseEver);
			if (ImGui::Begin("Sound curve", &isCurveOpen))
			{
				ImGui::PushID(s_curveNodeId);
				ImGui::TextUnformatted(sndEdGetNodeName(*curveKey));
				DrawCurve(*curveKey, ImVec2(ImGui::GetContentRegionAvail().x, 220.0f));
				DrawCurvePoints(*curveKey);
				ImGui::PopID();
			}
			ImGui::End();
			if (!isCurveOpen)
				s_curveNodeId = 0;
		}
	}
	ImGui::End();

	ApplyEdit();
	if (s_command)
	{
		s_command();
		s_command = nullptr;
	}
}

const KVSection* SoundScriptEditorGetBank(const char* bankName)
{
	const SndEdBank* bank = CSoundScriptEditor::FindBank(bankName);
	return bank && bank->isLoaded ? &bank->root : nullptr;
}

#endif // SOUNDSCRIPT_EDITOR

void SoundScriptEditorUIDraw(bool& open)
{
#ifdef SOUNDSCRIPT_EDITOR
	CSoundScriptEditor::Draw(open);
#endif // SOUNDSCRIPT_EDITOR
}
