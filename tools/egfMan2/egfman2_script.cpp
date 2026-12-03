//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - the open script: a model or motion script with its base scripts
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "egf/ScriptBatch.h"
#include "egfman2_script.h"

Vector3D EGFManRotationAngles(const Matrix3x3& rotation)
{
	// setRotation: rows[0] = (cy cz, cy sz, -sy), rows[1].z = sx cy, rows[2].z = cx cy
	const float sinY = clamp(-rotation.rows[0][2], -1.0f, 1.0f);
	Vector3D angles(0.0f, asinf(sinY), 0.0f);
	if (fabsf(sinY) < 0.99999f)
	{
		angles.x = atan2f(rotation.rows[1][2], rotation.rows[2][2]);
		angles.z = atan2f(rotation.rows[0][1], rotation.rows[0][0]);
	}
	else
	{
		// gimbal lock, z is 0: rows[1].y = cx, rows[2].y = -sx
		angles.x = atan2f(-rotation.rows[2][1], rotation.rows[1][1]);
	}
	return angles * M_RAD2DEG;
}

int EGFManModelScript::FindAttachment(const char* name) const
{
	// the compiler keeps the first attachment of a name
	return arrayFindIndexF(attachments, [name](const EGFAttachmentDesc& attachment) { return !attachment.name.CompareCaseIns(name); });
}

void EGFManModelScript::SetAttachmentTransform(int attachmentIdx, const Matrix4x4& transform)
{
	// the inverse of CEGFGenerator::LoadAttachments
	EGFAttachmentDesc& attachment = attachments[attachmentIdx];
	const bool onBone = attachment.bone.CompareCaseIns("none") != 0;
	const Vector3D translation = transform.rows[3].xyz() - (onBone ? vec3_zero : globalOffset);

	for (int i = 0; i < 3; ++i)
		attachment.position[i] = fabsf(globalScale[i]) > F_EPS ? translation[i] / globalScale[i] : translation[i];
	attachment.rotation = EGFManRotationAngles(Matrix3x3(normalize(transform.rows[0].xyz()), normalize(transform.rows[1].xyz()), normalize(transform.rows[2].xyz())));
}

bool EGFManScript::IsMotion() const
{
	return !fnmPathExtractExt(fileName).CompareCaseIns("asc");
}

bool EGFManScript::Load(const char* scriptFileName)
{
	EGFScriptChain scriptChain;
	if (!scriptChain.Load(scriptFileName))
		return false;

	// scriptFileName may be fileName of this script
	Close();
	chain = scriptChain.fileNames;
	fileName = chain.back();

	// the bases, then the script over them
	const int baseCount = scriptChain.sections.numElem() - 1;
	const KVSection& scriptSection = *scriptChain.sections.back();
	if (IsMotion())
	{
		for (int i = 0; i < baseCount; ++i)
			KeyValues::ParseDesc(baseMotion, *scriptChain.sections[i]);
		static_cast<MotionScriptDesc&>(motion) = baseMotion;
		KeyValues::ParseDesc(motion, scriptSection);
	}
	else
	{
		for (int i = 0; i < baseCount; ++i)
			KeyValues::ParseDesc(baseModel, *scriptChain.sections[i]);
		static_cast<ModelScriptDesc&>(model) = baseModel;
		KeyValues::ParseDesc(model, scriptSection);
	}

	return true;
}

void EGFManScript::Write(KVSection& section) const
{
	if (chain.numElem() > 1)
		section.CreateSection("base", EqString(fnmPathExtractName(chain[chain.numElem() - 2])));

	if (IsMotion())
		KeyValues::WriteDesc<MotionScriptDesc>(motion, section, baseMotion);
	else
		KeyValues::WriteDesc<ModelScriptDesc>(model, section, baseModel);
}

bool EGFManScript::Save()
{
	KVSection section;
	Write(section);

	IFileStreamPtr file = g_fileSystem->Open(fileName, FS_OPEN_WRITE, SP_ROOT);
	if (!file)
	{
		MsgError("Can't write %s\n", fileName.ToCString());
		return false;
	}

	KeyValues::WriteText(file, section);
	modified = false;
	MsgInfo("Saved %s\n", fileName.ToCString());
	return true;
}

bool EGFManScript::Compile(Array<EGFScriptOutputFile>& outputFiles) const
{
	const EqString sourcePath = fnmPathStripName(fileName);
	if (IsMotion())
		return EGFCompileMotionScript(motion, sourcePath, outputFiles);

	return EGFCompileModelScript(model, sourcePath, outputFiles);
}

bool EGFManScript::DrawUI(EGFManScriptGizmo& gizmo)
{
	if (IsMotion())
	{
		const EGFManMotionScriptRefs refs{ baseMotion, EqString(fnmPathStripName(fileName)), sources };
		const bool changed = motion.DrawUI(refs);
		modified |= changed;
		return changed;
	}

	const EGFManScriptRefs refs{ baseModel, EqString(fnmPathCombine(fnmPathStripName(fileName), model.sourcePath)), sources, gizmo };
	const bool changed = model.DrawUI(refs);
	modified |= changed;
	return changed;
}

void EGFManScript::GetOutputs(Array<EqString>& outputFiles) const
{
	if (IsMotion())
		EGFMotionScriptOutputs(motion, outputFiles);
	else
		EGFModelScriptOutputs(model, outputFiles);
}

void EGFManScript::Close()
{
	fileName.Clear();
	chain.clear();
	model = EGFManModelScript{};
	motion = EGFManMotionScript{};
	baseModel = ModelScriptDesc{};
	baseMotion = MotionScriptDesc{};
	sources.Clear();
	modified = false;
}
