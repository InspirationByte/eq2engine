//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - the open script: a model or motion script with its base scripts
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "egf/ScriptBatch.h"
#include "egf/dsm_loader.h"
#include "egf/dsm_esm_loader.h"
#include "egfman2_script.h"

using namespace SharedModel;

Vector3D EGFManRotationAngles(const Matrix3x3& rotation)
{
	// setRotation: rows[0] = (cy cz, cy sz, -sy), rows[1].z = sx cy, rows[2].z = cx cy
	const float sinY = maClamp(-rotation.rows[0][2], -1.0f, 1.0f);
	Vector3D angles(0.0f, maAsin(sinY), 0.0f);
	if (maAbs(sinY) < 0.99999f)
	{
		angles.x = maAtan2(rotation.rows[1][2], rotation.rows[2][2]);
		angles.z = maAtan2(rotation.rows[0][1], rotation.rows[0][0]);
	}
	else
	{
		// gimbal lock, z is 0: rows[1].y = cx, rows[2].y = -sx
		angles.x = maAtan2(-rotation.rows[2][1], rotation.rows[1][1]);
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
		attachment.position[i] = maAbs(globalScale[i]) > F_EPS ? translation[i] / globalScale[i] : translation[i];
	attachment.rotation = EGFManRotationAngles(Matrix3x3(maNormalize(transform.rows[0].xyz()), maNormalize(transform.rows[1].xyz()), maNormalize(transform.rows[2].xyz())));
}

EGFManScript::EGFManScript()
{
	receivedSources = CRefPtr_new(CPreviewPackageReader, CPreviewPackageReader::BLINK_PREFIX);
	sources.SetReceived(receivedSources);
}

// the absolute directory of the script
static EqString scriptGetDir(const EqString& scriptFileName)
{
	return g_fileSystem->GetAbsoluteFullPath(SP_ROOT, EqString(fnmPathStripName(scriptFileName)));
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

	receivedSources->SetCaseRoot(scriptGetDir(fileName));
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
	bool saved = true;
	Array<EGFScriptOutputFile> receivedFiles(PP_SL);
	receivedSources->GetFiles(receivedFiles);
	for (const EGFScriptOutputFile& receivedFile : receivedFiles)
	{
		g_fileSystem->MakeDir(EqString(fnmPathStripName(receivedFile.fileName)), SP_ROOT);

		IFileStreamPtr file = g_fileSystem->Open(receivedFile.fileName, FS_OPEN_WRITE, SP_ROOT);
		if (!file || file->Write(receivedFile.data->GetBasePointer(), receivedFile.data->GetSize(), 1) != receivedFile.data->GetSize())
		{
			MsgError("Can't write %s\n", receivedFile.fileName.ToCString());
			saved = false;
			continue;
		}

		// the file on disk is the received one now, the reference lists find no change
		receivedSources->RemoveFile(receivedFile.fileName);
		MsgInfo("Saved %s\n", receivedFile.fileName.ToCString());
	}

	if (!modified)
		return saved;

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
	return saved;
}

bool EGFManScript::HasUnsavedChanges() const
{
	return modified || !receivedSources->IsEmpty();
}

void EGFManScript::Discard()
{
	modified = false;
	receivedSources->Clear();
}

EqString EGFManScript::GetSourceDir() const
{
	if (IsMotion())
		return scriptGetDir(fileName);

	return fnmPathCombine(scriptGetDir(fileName), model.sourcePath);
}

// the name relative to dir when the path is in it
static EqString scriptGetRelativePath(const EqString& path, const EqString& dir)
{
	EqString fixedPath(path);
	EqString fixedDir(dir);
	fnmPathFixSeparators(fixedPath);
	fnmPathFixSeparators(fixedDir);
	if (fixedPath.Length() > fixedDir.Length() && !fixedPath.Left(fixedDir.Length()).CompareCaseIns(fixedDir))
		return fixedPath.Right(fixedPath.Length() - fixedDir.Length()).TrimChar(CORRECT_PATH_SEPARATOR);

	return fixedPath;
}

void EGFManScript::GetSourceFiles(Array<EqString>& sourceFiles) const
{
	if (!IsMotion())
	{
		for (const EGFFBXSourceDesc& fbxSource : model.fbxSources)
			EGFManAddUniqueName(sourceFiles, fbxSource.file);

		for (const EGFModelRefDesc& modelRef : model.models)
		{
			for (const EqString& file : modelRef.files)
			{
				if (file.CompareCaseIns("_dummy"))
					EGFManAddUniqueName(sourceFiles, file);
			}
		}
		return;
	}

	if (motion.fbxSource.file.Length())
	{
		EGFManAddUniqueName(sourceFiles, motion.fbxSource.file);
		return;
	}

	// looked up as the compiler does, through the received files
	const EqString lookupDir = receivedSources->GetPath(GetSourceDir());
	auto addESA = [&](const EqString& animName) {
		if (!animName.Length())
			return;

		const EqString lookupPath = FindESAFile(lookupDir, animName);
		if (lookupPath.Length())
		{
			EGFManAddUniqueName(sourceFiles, scriptGetRelativePath(lookupPath, lookupDir));
			return;
		}

		const EqString esaName = fnmPathExtractExt(animName, true) == "esa" ? animName : animName + ".esa";
		EGFManAddUniqueName(sourceFiles, EqString(fnmPathCombine("anims", esaName)));
	};

	for (const MotionAnimationDesc& animation : motion.animations)
		addESA(animation.externalFile.Length() ? animation.externalFile : animation.path);

	// a sequence animation that is not an animation of the script is an ESA file
	auto addSequenceESA = [&](const EqString& animName) {
		const bool isAnimation = arrayFindIndexF(motion.animations, [&animName](const MotionAnimationDesc& animation) {
			return !animation.name.CompareCaseIns(animName);
		}) != -1;
		if (!isAnimation)
			addESA(animName);
	};

	for (const MotionSequenceDesc& sequence : motion.sequences)
	{
		if (sequence.weights.animations.numElem())
		{
			for (const EqString& animName : sequence.weights.animations)
				addSequenceESA(animName);
		}
		else
			addSequenceESA(sequence.animation);
	}
}

void EGFManScript::GetReceivedSources(Array<EqString>& sourceFiles) const
{
	Array<EGFScriptOutputFile> receivedFiles(PP_SL);
	receivedSources->GetFiles(receivedFiles);

	const EqString sourceDir = GetSourceDir();
	for (const EGFScriptOutputFile& receivedFile : receivedFiles)
		sourceFiles.append(scriptGetRelativePath(receivedFile.fileName, sourceDir));
}

void EGFManScript::GetNewSources(Array<EqString>& sourceFiles) const
{
	Array<EqString> received(PP_SL);
	GetReceivedSources(received);

	Array<EqString> referenced(PP_SL);
	GetSourceFiles(referenced);

	for (const EqString& file : received)
	{
		if (EGFManHasName(referenced, file))
			continue;

		if (!fnmPathExtractExt(file).CompareCaseIns("esm"))
		{
			const EqString shapesFile(fnmPathApplyExt(file, "esx"));
			if (EGFManHasName(received, shapesFile) || EGFManHasName(referenced, shapesFile))
				continue;
		}
		sourceFiles.append(file);
	}
}

bool EGFManScript::SetReceivedSource(const char* sourceFileName, const CRefPtr<CMemoryStream>& data, EqString& error)
{
	if (!IsOpen())
	{
		error = "no script is open";
		return false;
	}

	const EqString ext = fnmPathExtractExt(sourceFileName);
	data->Seek(0, FS_SEEK_SET);

	bool valid = false;
	if (!ext.CompareCaseIns("esm"))
	{
		DSModel model;
		valid = ReadESM(data.Ptr(), model);
	}
	else if (!ext.CompareCaseIns("esx"))
	{
		DSShapeData shapeData;
		valid = ReadESX(data.Ptr(), shapeData);
	}
	else if (!ext.CompareCaseIns("esa"))
	{
		DSModel skeleton;
		DSAnimData animData;
		valid = ReadESA(data.Ptr(), skeleton, animData);
		if (animData.bones)
		{
			for (int i = 0; i < skeleton.bones.numElem(); ++i)
				delete[] animData.bones[i].keyFrames;
			delete[] animData.bones;
		}
	}
	else
	{
		error = EqString::Format("'%s' is not an .esm, .esx or .esa file", sourceFileName);
		return false;
	}

	if (!valid)
	{
		error = EqString::Format("'%s' is not a valid binary %s file, see the egfMan2 console", sourceFileName, ext.ToCString());
		return false;
	}

	data->Seek(0, FS_SEEK_SET);
	receivedSources->SetFile(fnmPathCombine(GetSourceDir(), sourceFileName), data);
	return true;
}

bool EGFManScript::Compile(Array<EGFScriptOutputFile>& outputFiles)
{
	errors.clear();
	const EGFScriptErrorScope errorScope(errors);

	// the sources are looked up through the received files
	const EqString sourcePath = receivedSources->GetPath(scriptGetDir(fileName));
	if (IsMotion())
		return EGFCompileMotionScript(motion, sourcePath, outputFiles);

	return EGFCompileModelScript(model, sourcePath, outputFiles);
}

bool EGFManScript::DrawUI(EGFManScriptGizmo& gizmo)
{
	Array<EqString> newSources(PP_SL);
	GetNewSources(newSources);

	if (IsMotion())
	{
		const EGFManMotionScriptRefs refs{ baseMotion, EqString(fnmPathStripName(fileName)), sources, newSources, errors };
		const bool changed = motion.DrawUI(refs);
		modified |= changed;
		return changed;
	}

	const EGFManScriptRefs refs{ baseModel, EqString(fnmPathCombine(fnmPathStripName(fileName), model.sourcePath)), sources, gizmo, newSources, errors };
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
	errors.clear();
	receivedSources->Clear();
	receivedSources->SetCaseRoot("");
	modified = false;
}
