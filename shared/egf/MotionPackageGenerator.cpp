//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2022
//////////////////////////////////////////////////////////////////////////////////
// Description:
//////////////////////////////////////////////////////////////////////////////////

#include <zlib.h>

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "core/ICommandLine.h"
#include "utils/KeyValues.h"
#include "utils/Tokenizer.h"

#include "MotionPackageGenerator.h"

#include "egf/dsm_loader.h"
#include "egf/dsm_esm_loader.h"
#include "egf/dsm_fbx_loader.h"
#include "egf/model.h"
#include "studiofile/StudioLoader.h"

#define MIN_MOTIONPACKAGE_SIZE		(16 * 1024 * 1024)
#define BONE_NOT_SET				(65536)

namespace SharedModel {
	extern float readFloat(Tokenizer& tok);
}

using namespace SharedModel;

//-------------------------------------------------------
// animCa script description

BEGIN_KEYVALUES_DESC(MotionVelocityDesc)
	KV_DESC_VALUE(velocity, 0)
	KV_DESC_VALUE(rate, 3)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(MotionAnimationDesc)
	KV_DESC_VALUE(name, 0)
	KV_DESC_FIELD(path)
	KV_DESC_FIELD(externalFile)
	KV_DESC_FIELD(subtract)
	KV_DESC_EMBEDDED(moveVelocity)
	KV_DESC_FIELD(offset)
	KV_DESC_ARRAY_FIELD(crop)
	KV_DESC_FIELD(customLength)
	KV_DESC_FIELD(reverse)
END_KEYVALUES_DESC

// event keys are named by the frame
static bool ParseMotionEvents(const KVSection& key, Array<MotionEventDesc>& events)
{
	events.clear();
	for (const KVSection& eventSec : key.Keys())
	{
		MotionEventDesc& eventDesc = events.append();
		eventDesc.frame = static_cast<float>(atof(eventSec.GetName()));
		eventSec.Get("command").GetValues(eventDesc.command);
		eventSec.Get("options").GetValues(eventDesc.options);
	}
	return true;
}

static void WriteMotionEvents(KVSection& key, const Array<MotionEventDesc>& events)
{
	for (const MotionEventDesc& eventDesc : events)
	{
		KVSection& eventSec = key.CreateSection(EqString::Format("%g", eventDesc.frame));
		eventSec.SetKey("command", eventDesc.command.ToCString());
		eventSec.SetKey("options", eventDesc.options.ToCString());
	}
}

BEGIN_KEYVALUES_DESC(MotionWeightsDesc)
	KV_DESC_REPEATED_NAMED(animations, "animation")
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(MotionSequenceDesc)
	KV_DESC_VALUE(name, 0)
	KV_DESC_FIELD(animation)
	KV_DESC_EMBEDDED(weights)
	KV_DESC_REPEATED_NAMED(layers, "sequenceLayer")
	KV_DESC_CUSTOM(events, ParseMotionEvents, WriteMotionEvents)
	KV_DESC_FIELD(activity)
	KV_DESC_FIELD(poseParameter)
	KV_DESC_FIELD(timeParameter)
	KV_DESC_FIELD(frameRate)
	KV_DESC_FIELD(transitionTime)
	KV_DESC_FIELD(activitySlot)
	KV_DESC_FIELD(loop)
	KV_DESC_FIELD(slotBlend)
	KV_DESC_FIELD(alignLengths)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(MotionPoseParamDesc)
	KV_DESC_VALUE(name, 0)
	KV_DESC_VALUE(range, 1)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(MotionFBXSourceDesc)
	KV_DESC_VALUE(file, 0)
	KV_DESC_FIELD(meshFilter)
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(MotionScriptDesc)
	KV_DESC_FIELD(package)
	KV_DESC_FIELD(model)
	KV_DESC_EMBEDDED(fbxSource)
	KV_DESC_REPEATED_KEYED(animations, "animation", name)
	KV_DESC_REPEATED_KEYED(poseParameters, "poseParameter", name)
	KV_DESC_REPEATED_KEYED(sequences, "sequence", name)
END_KEYVALUES_DESC

//-------------------------------------------------------

static void FreeAnimationData(DSAnimData* anim, int numBones)
{
	if (anim->bones)
	{
		for (int i = 0; i < numBones; i++)
			delete [] anim->bones[i].keyFrames;
	}
	delete [] anim->bones;
}

struct animCaBoneFrames_t
{
	Array<animframe_t> frames{ PP_SL };
	Matrix4x4 bonematrix;
	int nParentBone;
};


CMotionPackageGenerator::~CMotionPackageGenerator()
{
	Cleanup();
}


void CMotionPackageGenerator::Cleanup()
{
	// delete animations
	for(DSAnimData& anim : m_animations)
		FreeAnimationData(&anim, m_model->numBones);

	m_animations.clear();
	m_sequences.clear();
	m_events.clear();
	m_posecontrollers.clear();

	m_animPath = "./";
	Studio_FreeModel(m_model);
	m_model = nullptr;
}

//************************************
// Finds and returns sequence index by name
//************************************
int	CMotionPackageGenerator::GetSequenceIndex(const char* name)
{
	for(int i = 0; i < m_sequences.numElem(); i++)
	{
		if(!CString::CompareCaseIns(m_sequences[i].name, name))
			return i;
	}

	return -1;
}

//************************************
// Finds and returns animation index by name
//************************************
int	CMotionPackageGenerator::GetAnimationIndex(const char* name)
{
	return arrayFindIndexF(m_animations, [=](const DSAnimData& animData) {
		return animData.name.CompareCaseIns(name) == 0;
	});
}

//************************************
// Finds and returns pose controller index by name
//************************************
int	CMotionPackageGenerator::GetPoseControllerIndex(const char* name)
{
	return arrayFindIndexF(m_posecontrollers, [=](const posecontroller_t& ctrl) {
		return CString::CompareCaseIns(ctrl.name, name) == 0;
	});
}

//*******************************************************
// TODO: use from bonesetup.h
//*******************************************************
void CMotionPackageGenerator::TranslateAnimationFrames(DSBoneFrames& bone, const Vector3D &offset)
{
	for(int i = 0; i < bone.numFrames; i++)
		bone.keyFrames[i].position += offset;
}

//******************************************************
// Subtracts the animation frames
// IT ONLY SUBTRACTS BY FIRST FRAME OF otherbone
//******************************************************
void CMotionPackageGenerator::SubtractAnimationFrames(DSBoneFrames& bone, const DSBoneFrames& otherbone)
{
	for(int i = 0; i < bone.numFrames; i++)
	{
		bone.keyFrames[i].position -= otherbone.keyFrames[0].position;
		bone.keyFrames[i].angles -= otherbone.keyFrames[0].angles;
	}
}

//*******************************************************
// Subtracts root motion from the bone transform
//*******************************************************
void CMotionPackageGenerator::VelocityBackTransform(DSBoneFrames& bone, const Vector3D &velocity)
{
	for(int i = 0; i < bone.numFrames; i++)
		bone.keyFrames[i].position -= velocity * float(i);
}

//*******************************************************
// key marked as empty?
//*******************************************************
inline bool IsEmptyKeyframe(const DSAnimFrame& keyFrame)
{
	if(keyFrame.position.x == BONE_NOT_SET || keyFrame.angles.x == BONE_NOT_SET)
		return true;

	return false;
}

//*******************************************************
// Fills empty frames of animation
// and interpolates non-empty to them.
//*******************************************************
void CMotionPackageGenerator::InterpolateBoneAnimationFrames(DSBoneFrames& bone)
{
	float lastKeyframeTime = 0;
	float nextKeyframeTime = 0;

	DSAnimFrame* lastKeyFrame = nullptr;
	DSAnimFrame* nextInterpKeyFrame = nullptr;

	// TODO: interpolate bone at the missing animation frames
	for(int i = 0; i < bone.numFrames; i++)
	{
		if(!lastKeyFrame)
		{
			lastKeyframeTime = i;
			lastKeyFrame = &bone.keyFrames[i]; // set last key frame
			continue;
		}

		for(int j = i; j < bone.numFrames; j++)
		{
			if(!nextInterpKeyFrame && !IsEmptyKeyframe(bone.keyFrames[j]))
			{
				//Msg("Interpolation destination key set to %d\n", j);
				nextInterpKeyFrame = &bone.keyFrames[j];
				nextKeyframeTime = j;
				break;
			}
		}

		if(lastKeyFrame && nextInterpKeyFrame)
		{
			if(!IsEmptyKeyframe(bone.keyFrames[i]))
			{
				//Msg("Interp ends\n");
				lastKeyFrame = nullptr;
				nextInterpKeyFrame = nullptr;
			}
			else
			{
				if(IsEmptyKeyframe(*lastKeyFrame))
					MsgError("Can't interpolate when start frame is NULL\n");

				if(IsEmptyKeyframe(*nextInterpKeyFrame))
					MsgError("Can't interpolate when end frame is NULL\n");

				// do basic interpolation
				bone.keyFrames[i].position = lerp(lastKeyFrame->position, nextInterpKeyFrame->position, (float)(i - lastKeyframeTime) / (float)(nextKeyframeTime - lastKeyframeTime));
				bone.keyFrames[i].angles = lerp(lastKeyFrame->angles, nextInterpKeyFrame->angles, (float)(i - lastKeyframeTime) / (float)(nextKeyframeTime - lastKeyframeTime));
			}
		}
		else if(lastKeyFrame && !nextInterpKeyFrame)
		{
			// if there is no next frame, don't do interpolation, simple copy
			bone.keyFrames[i].position = lastKeyFrame->position;
			bone.keyFrames[i].angles = lastKeyFrame->angles;
		}

		if(!lastKeyFrame)
		{
			lastKeyframeTime = i;
			lastKeyFrame = &bone.keyFrames[i]; // set last key frame
			continue;
		}

		for(int j = i; j < bone.numFrames; j++)
		{
			if(!nextInterpKeyFrame && !IsEmptyKeyframe(bone.keyFrames[j]))
			{
				//Msg("Interpolation destination key set to %d\n", j);
				nextInterpKeyFrame = &bone.keyFrames[j];
				nextKeyframeTime = j;
				break;
			}
		}
	}
}

//************************************
// TODO: use from bonesetup.h
//************************************
inline void InterpolateFrameTransform(DSAnimFrame& frame1, DSAnimFrame& frame2, float value, DSAnimFrame& out)
{
	out.angles = lerp(frame1.angles, frame2.angles, value);
	out.position = lerp(frame1.position, frame2.position, value);
}

//************************************
// Crops animated bones
//************************************
void CMotionPackageGenerator::CropAnimationBoneFrames(DSBoneFrames& bone, int newStart, int newEnd)
{
	const int newLength = newEnd - newStart + 1;

	if(newStart >= bone.numFrames)
	{
		MsgError("Crop error: newStart (%d) >= numFrames (%d)\n", newStart, bone.numFrames);
		return;
	}

	// crop start
	if (newEnd == -1)
		newEnd = bone.numFrames - 1;

	if (newEnd >= bone.numFrames)
	{
		MsgError("Crop error: newEnd (%d) >= numFrames (%d)\n", newStart, bone.numFrames);
		return;
	}

	DSAnimFrame* newFrames = PPNew DSAnimFrame[newLength];

	for(int i = 0; i < newLength; i++)
		newFrames[i] = bone.keyFrames[i + newStart];

	delete [] bone.keyFrames;
	bone.keyFrames = newFrames;
	bone.numFrames = newLength;
}

//************************************
// Crops animation
//************************************
void CMotionPackageGenerator::CropAnimationDimensions(DSAnimData& animData, int newStart, int newEnd)
{
	for(int i = 0; i < m_model->numBones; i++)
		CropAnimationBoneFrames(animData.bones[i], newStart, newEnd);
}

//************************************
// Reverse animation
//************************************

void CMotionPackageGenerator::ReverseAnimation(DSAnimData& animData)
{
	for(int i = 0; i < m_model->numBones; i++)
		arrayReverse(animData.bones[i].keyFrames, 0, animData.bones[i].numFrames);
}

//************************************
// computes time from frame time
// TODO: move to bonesetup.h
//************************************
static void GetCurrAndNextFrameFromTime(float time, int max, int *curr, int *next)
{
	// compute frame numbers
	*curr = floor(time+1)-1;

	if(next)
		*next = *curr+1;

	// check frame bounds
	if(next && *next >= max)
		*next = max-1;

	if(*curr > max-2)
		*curr = max-2;

	if(*curr < 0)
		*curr = 0;

	if(next && *next < 0)
		*next = 0;
}

//************************************
// Scales bone animation length
//************************************
void CMotionPackageGenerator::RemapBoneFrames(DSBoneFrames& bone, int newLength)
{
	BitArray setFrames(PP_SL, max(bone.numFrames, newLength));

	DSAnimFrame* newFrames = PPNew DSAnimFrame[newLength];
	for(int i = 0; i < newLength; i++)
	{
		newFrames[i].position.x = BONE_NOT_SET;
		newFrames[i].angles.x = BONE_NOT_SET;
	}

	const float frameFactor = (float)newLength / (float)bone.numFrames;
	const float frameFactorToOld = (float)bone.numFrames / (float)newLength;

	setFrames.setTrue(0);
	setFrames.setTrue(newLength-1);

	newFrames[0] = bone.keyFrames[0];
	newFrames[newLength-1] = bone.keyFrames[bone.numFrames-1];

	for(int i = 0; i < bone.numFrames; i++)
	{
		if (setFrames[i])
			continue;

		const float timeFactorToNew = frameFactor * (float)i;

		int newFrameA = 0;
		int newFrameB = 0;
		GetCurrAndNextFrameFromTime(timeFactorToNew, newLength, &newFrameA, &newFrameB);

		int oldFrameA = 0;
		int oldFrameB = 0;
		const float timeFactorToOld = frameFactorToOld * (float)newFrameA;
		GetCurrAndNextFrameFromTime(timeFactorToOld, bone.numFrames, &oldFrameA, &oldFrameB);

		const float timeInterp = timeFactorToOld - (int)oldFrameA;
		InterpolateFrameTransform(bone.keyFrames[oldFrameA], bone.keyFrames[oldFrameB], timeInterp, newFrames[newFrameA]);
		setFrames.setTrue(i);
	}

	// finally, replace bones
	delete[] bone.keyFrames;

	bone.keyFrames = newFrames;
	bone.numFrames = newLength;

	InterpolateBoneAnimationFrames(bone);
}

//************************************
// Scales animation length
//************************************
void CMotionPackageGenerator::RemapAnimationLength(DSAnimData& animData, int newLength)
{
	for(int i = 0; i < m_model->numBones; i++)
		RemapBoneFrames(animData.bones[i], newLength);
}

//************************************
// Setups ESA bones for conversion
//************************************

void CMotionPackageGenerator::SetupESABones(DSModel& model, ArrayRef<animCaBoneFrames_t> bones)
{/*
	// setup each bone's transformation
	for(int8 i = 0; i < model.bones.numElem(); i++)
	{
		DSBone* bone = model.bones[i];

		// setup transformation
		Matrix4x4 localTrans = identity4;

		bones[i].nParentBone = bone->parentIdx;

		localTrans.setRotation(bone->angles);
		localTrans.setTranslation(bone->position);

		bones[i].bonematrix	= localTrans;
		bones[i].quat = Quaternion(bone->angles.x, bone->angles.y, bone->angles.z);
	}
	*/
	// NOTE: here we taking reference model bones from studiohdr
	// because I'm not sure that the bones in ESA file are valid

	// setup each bone's transformation
	for(int8 i = 0; i < m_model->numBones; i++)
	{
		studioBoneDesc_t* bone = m_model->pBone(i);

		// setup transformation
		Matrix4x4 localTrans = identity4;

		bones[i].nParentBone = bone->parent;

		localTrans.setRotation(bone->rotation);
		localTrans.setTranslation(bone->position);

		bones[i].bonematrix	= localTrans;
	}
}

//************************************
// Loads DSA frames
//************************************
static bool ReadFramesForBone(Tokenizer& tok, Array<animCaBoneFrames_t>& bones)
{
	char *str;

	bool bCouldRead = false;

	while ((str = tok.next()) != nullptr)
	{
		if(str[0] == '{')
		{
			bCouldRead = true;
		}
		else if(str[0] == '}')
		{
			// frame done, go read next
			return true;
		}
		else if(bCouldRead)
		{
			// read time
			int nBone = atoi(str);

			//Msg("bone index: %d\n", nBone);

			animframe_t frame;
			frame.vecBonePosition.x = readFloat(tok);
			frame.vecBonePosition.y = readFloat(tok);
			frame.vecBonePosition.z = readFloat(tok);

			frame.angBoneAngles.x = readFloat(tok);
			frame.angBoneAngles.y = readFloat(tok);
			frame.angBoneAngles.z = readFloat(tok);

			bones[nBone].frames.append( frame );
			// next bone
		}
		else
			tok.goToNextLine();
	}

	return false;
}

static bool ReadFrames(CMotionPackageGenerator& generator, Tokenizer& tok, DSModel& model, DSAnimData& animData)
{
	char *str;

	bool bCouldRead = false;

	int nFrameIndex = 0;

	Array<animCaBoneFrames_t> bones(PP_SL);
	bones.setNum(model.bones.numElem() );

	// FIXME: do it after ReadBones, not here
	generator.SetupESABones(model, bones);

	while ((str = tok.next()) != nullptr)
	{
		if(str[0] == '{')
		{
			bCouldRead = true;
		}
		else if(str[0] == '}')
		{
			break;
		}
		else if(bCouldRead)
		{

			// read time
			float fFrameTime = atof(str);

			//Msg("frame %g read\n", fFrameTime);

			if(!ReadFramesForBone(tok, bones))
				return false;

			nFrameIndex++;
		}
		else
			tok.goToNextLine();
	}

	// copy all data
	for(int i = 0; i < bones.numElem(); i++)
	{
		const int numFrames = bones[i].frames.numElem();
		animData.bones[i].numFrames = numFrames;
		animData.bones[i].keyFrames = PPNew DSAnimFrame[numFrames];

		// copy frames
		memcpy(animData.bones[i].keyFrames, bones[i].frames.ptr(), numFrames * sizeof(DSAnimFrame));

		// try fix and iterpolate
		//InterpolateBoneAnimationFrames( &currentAnim->bones[i] );

		// convert rotations to local

	}

	return true;
}


void CMotionPackageGenerator::LoadFBXAnimations(const MotionFBXSourceDesc& fbxSource)
{
	EqString finalFileName = fnmPathCombine(m_animPath, "anims", fbxSource.file);

	// load from exporter-supported path
	if (!g_fileSystem->FileExist(finalFileName))
		finalFileName = fnmPathCombine(m_animPath, fbxSource.file);

	SharedModel::LoadFBXAnimations(m_animations, finalFileName, fbxSource.meshFilter);
}

//************************************
// Loads animation from file
//************************************
int CMotionPackageGenerator::LoadAnimationFromESA(const char* animName)
{
	if (GetAnimationIndex(animName) != -1)
	{
		MsgError("LoadAnimationFromESA: animation was %s already loaded\n", animName);
		return -1;
	}

	EqString finalFileName = fnmPathCombine(m_animPath, "anims", animName);

	// load from exporter-supported path
	if(!g_fileSystem->FileExist(finalFileName))
		finalFileName = fnmPathCombine(m_animPath, animName);

	finalFileName = fnmPathApplyExt(finalFileName, ".esa");

	Tokenizer tok;
	{
		IFileStreamPtr pFile = g_fileSystem->Open(finalFileName, FS_OPEN_READ);
		if (!pFile)
		{
			MsgError("Failed to open '%s'\n", finalFileName.ToCString());
			return -1;
		}
		tok.setFile(pFile);
	}

	// make new model animation
	const int newAnimIndex = m_animations.numElem();
	DSAnimData& modelAnim = m_animations.append();
	modelAnim.name = animName;

	DSModel tempDSM;

	char* str;
	while ((str = tok.next()) != nullptr)
	{
		if(!CString::CompareCaseIns(str, "bones"))
		{
			if(!ReadBones(tok, tempDSM))
				return -1;
		}
		else if(!CString::CompareCaseIns(str, "frames"))
		{
			if(m_model->numBones != tempDSM.bones.numElem())
			{
				MsgError("Invalid bones! Please re-export model!\n");
				FreeAnimationData(&modelAnim, m_model->numBones);
				m_animations.removeIndex(newAnimIndex);
				return -1;
			}

			modelAnim.bones = PPNew DSBoneFrames[m_model->numBones];

			if(!ReadFrames(*this, tok, tempDSM, modelAnim))
			{
				FreeAnimationData(&modelAnim, m_model->numBones);
				m_animations.removeIndex(newAnimIndex);
				return -1;
			}
		}
		else
			tok.goToNextLine();
	}
	return newAnimIndex;
}

// duplicates the animation for further processing. Returns new index
int CMotionPackageGenerator::DuplicateAnimationByIndex(int animIndex, const char* newName)
{
	ASSERT(animIndex != -1);
	DSAnimData& sourceAnim = m_animations[animIndex];

	if(GetAnimationIndex(newName) != -1)
	{
		MsgError("DuplicateAnimation: animation was %s already created\n", newName);
		return -1;
	}

	const int newAnimIndex = m_animations.numElem();
	DSAnimData& modelAnim = m_animations.append();

	// some data should work as simple as that
	// but we have to clone keyframe data
	modelAnim = sourceAnim;

	modelAnim.bones = PPNew DSBoneFrames[m_model->numBones];
	for (int i = 0; i < m_model->numBones; ++i)
	{
		const int numFrames = sourceAnim.bones[i].numFrames;
		modelAnim.bones[i].numFrames = numFrames;
		modelAnim.bones[i].keyFrames = PPNew DSAnimFrame[numFrames];

		// copy frames
		memcpy(modelAnim.bones[i].keyFrames, sourceAnim.bones[i].keyFrames, numFrames * sizeof(DSAnimFrame));
	}

	modelAnim.name = newName;

	return newAnimIndex;
}

//************************************
// Loads animation and applies its parameters
//************************************
void CMotionPackageGenerator::LoadAnimation(const MotionAnimationDesc& animDesc)
{
	if(animDesc.path.Length() == 0)
	{
		MsgError("Animation script error! Parameter 'path' in section 'animation' is missing\n");
		return;
	}

	const char* animName = animDesc.externalFile.Length() ? animDesc.externalFile.ToCString() : animDesc.path.ToCString();

	Msg("LoadAnimation '%s' as '%s'\n", animName, animDesc.name.ToCString());

	int animIdx = GetAnimationIndex(animName);
	if(animIdx != -1)
		animIdx = DuplicateAnimationByIndex(animIdx, animDesc.name);

	if (animIdx == -1) // try to load new one if not found
		animIdx = LoadAnimationFromESA(animName);

	if(animIdx == -1)
	{
		MsgError("ERROR: Cannot open animation file '%s'!\n", animName);
		return;
	}

	// TODO: validate animation bone count

	const Vector3D animRootOffset = animDesc.offset;
	if (length(animRootOffset) > 0)
		Msg("...animation offset: %f %f %f\n", animRootOffset.x, animRootOffset.y, animRootOffset.z);

	const Vector3D animRootVelocity = animDesc.moveVelocity.velocity / animDesc.moveVelocity.rate;

	DSAnimData& currentAnim = m_animations[ animIdx ];
	for(int i = 0; i < m_model->numBones; i++)
	{
		if (m_model->pBone(i)->parent != -1)
			continue;

		TranslateAnimationFrames(currentAnim.bones[i], animRootOffset);
		VelocityBackTransform(currentAnim.bones[i], animRootVelocity);
	}

	if(animDesc.subtract.Length())
	{
		const int subtractByAnimIdx = GetAnimationIndex(animDesc.subtract);
		if(subtractByAnimIdx != -1)
		{
			for(int i = 0; i < m_model->numBones; i++)
				SubtractAnimationFrames(currentAnim.bones[i], m_animations[subtractByAnimIdx].bones[i]);
		}
		else
		{
			MsgError("Subtract: animation %s not found\n", animDesc.subtract.ToCString());
		}
	}

	const int cropFrom = animDesc.crop[0];
	const int cropTo = animDesc.crop[1];
	if (cropFrom >= 0)
	{
		Msg("...cropping from [0 %d] to [%d %d]\n", currentAnim.bones[0].numFrames, cropFrom, cropTo);
		CropAnimationDimensions(currentAnim, cropFrom, cropTo);

		if (cropFrom == cropTo)
			RemapAnimationLength(currentAnim, 2);
	}

	if (animDesc.customLength > 0)
	{
		Msg("...change length to %d\n", animDesc.customLength);
		RemapAnimationLength(currentAnim, animDesc.customLength);
	}
	else if (animDesc.customLength != -1)
	{
		MsgError("Custom length should be >= 0");
	}

	if(animDesc.reverse)
	{
		Msg("...reverse\n");
		ReverseAnimation( currentAnim );
	}
}

//************************************
// Adds sequence
//************************************
void CMotionPackageGenerator::LoadSequence(const MotionSequenceDesc& seqDesc)
{
	const char* seqName = seqDesc.name;

	sequencedesc_t desc;
	memset(&desc,0,sizeof(sequencedesc_t));
	strcpy(desc.name, seqName);

	// UNDONE: duplicate animation and translate if the key "translate" found.

	for (const EqString& layerName : seqDesc.layers)
	{
		const int seqIndex = GetSequenceIndex(layerName);
		if(seqIndex == -1)
		{
			MsgError("No such sequence '%s' for making layer in sequence '%s'\n", layerName.ToCString(), seqName);
			return;
		}

		if (desc.numSequenceBlends >= MAX_SEQUENCE_BLENDS)
		{
			MsgError("Too many sequence layers in '%s' (max %d)\n", seqName, MAX_SEQUENCE_BLENDS);
			return;
		}

		desc.sequenceblends[desc.numSequenceBlends++] = seqIndex;
	}

	// length alignment, for differrent animation lengths, takes the first animation as etalon
	bool alignAnimationLengths = seqDesc.alignLengths;

	if(g_cmdLine->Find("-forceAlign") != -1)
		alignAnimationLengths = true;

	desc.framerate = seqDesc.frameRate;

	if(seqDesc.weights.animations.numElem())
	{
		desc.numAnimations = 0;
		for(const EqString& animName : seqDesc.weights.animations)
		{
			int animIdx = GetAnimationIndex(animName);
			if(animIdx == -1) // try to load new one if not found
				animIdx = LoadAnimationFromESA(animName);

			if(animIdx == -1)
			{
				MsgError("No such animation '%s'\n", animName.ToCString());
				return;
			}

			if (desc.numAnimations >= MAX_BLEND_WIDTH)
			{
				MsgError("Too many weights in animation '%s' (max %d)\n", animName.ToCString(), MAX_BLEND_WIDTH);
				return;
			}

			desc.animations[desc.numAnimations++] = animIdx;
		}

		// check for validness
		int checkFrameCount = m_animations[desc.animations[0]].bones[0].numFrames;
		const int oldFrameCount = checkFrameCount;

		if(alignAnimationLengths)
		{
			for(int i = 0; i < desc.numAnimations; i++)
			{
				const int frameCount = m_animations[desc.animations[i]].bones[0].numFrames;
				checkFrameCount = max(checkFrameCount, frameCount);
			}

			desc.framerate *= (float)checkFrameCount / (float)oldFrameCount;
		}

		for(int i = 0; i < desc.numAnimations; i++)
		{
			const int frameCount = m_animations[desc.animations[i]].bones[0].numFrames;

			if(m_animations[desc.animations[i]].bones[0].numFrames != checkFrameCount)
			{
				if(alignAnimationLengths)
				{
					if(checkFrameCount < frameCount)
					{
						MsgWarning("WARNING! Animation quality reduction.\n");
					}

					RemapAnimationLength(m_animations[desc.animations[i]], checkFrameCount);
				}
				else
					MsgWarning("WARNING! All blending animations must use same frame count! Re-export them or use parameter 'alignlengths'\n");
			}
		}

	}
	else
	{
		desc.numAnimations = 1;

		if(seqDesc.animation.Length() == 0)
		{
			MsgError("No 'animation' key.\n");
			return;
		}

		int animIdx = GetAnimationIndex(seqDesc.animation);
		if(animIdx == -1) // try to load new one if not found
			animIdx = LoadAnimationFromESA(seqDesc.animation);

		if(animIdx == -1)
		{
			MsgError("No such animation %s\n", seqDesc.animation.ToCString());
			return;
		}

		desc.animations[0] = animIdx;
	}

	strcpy(desc.activity, seqDesc.activity);

	Msg("  Adding sequence '%s' with activity '%s'\n", desc.name, desc.activity);
	{
		desc.flags |= seqDesc.loop ? SEQFLAG_LOOP : 0;
		desc.flags |= seqDesc.slotBlend ? SEQFLAG_SLOTBLEND : 0;
	}

	desc.transitiontime = seqDesc.transitionTime;

	for (int i = 0; i < seqDesc.events.numElem(); ++i)
	{
		const MotionEventDesc& eventDesc = seqDesc.events[i];
		if (eventDesc.command.Length() == 0 || eventDesc.options.Length() == 0)
		{
			MsgWarning("Event %d for sequence %s missing command and options\n", i, desc.name);
			continue;
		}

		if (desc.numEvents >= MAX_EVENTS_PER_SEQ)
		{
			MsgError("Too many events in sequence %s (max %d)\n", seqName, MAX_EVENTS_PER_SEQ);
			return;
		}

		// create event
		sequenceevent_t seqEvent;
		memset(&seqEvent, 0, sizeof(sequenceevent_t));

		seqEvent.frame = eventDesc.frame;
		strcpy(seqEvent.command, eventDesc.command);
		strcpy(seqEvent.parameter, eventDesc.options);

		// add event to list.
		desc.events[desc.numEvents++] = m_events.append(seqEvent);
	}

	desc.posecontroller = -1;
	if (seqDesc.poseParameter.Length())
	{
		desc.posecontroller = GetPoseControllerIndex(seqDesc.poseParameter);
		if (desc.posecontroller == -1)
			MsgWarning("Pose parameter '%s' for sequence '%s' not found (poseParameter)\n", seqDesc.poseParameter.ToCString(), seqName);
	}

	desc.timecontroller = -1;
	if (seqDesc.timeParameter.Length())
	{
		desc.timecontroller = GetPoseControllerIndex(seqDesc.timeParameter);
		if (desc.timecontroller == -1)
			MsgWarning("Pose parameter '%s' for sequence '%s' not found (timeParameter)\n", seqDesc.timeParameter.ToCString(), seqName);
	}

	desc.activityslot = seqDesc.activitySlot;

	// add sequence
	m_sequences.append(desc);
}

//************************************
// Converts animations to writible format
//************************************
void CMotionPackageGenerator::ConvertAnimationsToWrite()
{
	for(DSAnimData& studioAnim : m_animations)
	{
		animationdesc_t& animDesc = m_animationdescs.append();
		memset(&animDesc, 0, sizeof(animationdesc_t));

		animDesc.firstFrame = m_animframes.numElem();
		strcpy(animDesc.name, studioAnim.name);

		// convert bones.
		for(int i = 0; i < m_model->numBones; i++)
		{
			const DSBoneFrames& boneFrame = studioAnim.bones[i];
			for(int j = 0; j < boneFrame.numFrames; ++j)
			{
				const DSAnimFrame& srcFrame = boneFrame.keyFrames[j];

				animframe_t& destFrame = m_animframes.append();
				destFrame.vecBonePosition = srcFrame.position;
				destFrame.angBoneAngles = srcFrame.angles;
			}

			animDesc.numFrames += boneFrame.numFrames;
		}	
	}
}

//************************************
// Makes standard pose.
//************************************
void CMotionPackageGenerator::MakeDefaultPoseAnimation()
{
	// make new model animation
	DSAnimData modelAnim;
	modelAnim.name = "default"; // set it externally from file name

	modelAnim.bones = PPNew DSBoneFrames[m_model->numBones];
	for (int i = 0; i < m_model->numBones; i++)
	{
		DSBoneFrames& boneFrame = modelAnim.bones[i];
		boneFrame.numFrames = 1;
		boneFrame.keyFrames = PPNew DSAnimFrame[1];
		boneFrame.keyFrames[0].angles = vec3_zero;
		boneFrame.keyFrames[0].position = vec3_zero;
	}

	m_animations.append(modelAnim);
}

//************************************
// Compiles animation script
//************************************
bool CMotionPackageGenerator::CompileScript(const char* filename, const char* outputDir)
{
	KVSection kvs;
	if (!KV_LoadFromFile(filename, -1, kvs))
	{
		MsgError("Cannot open %s!\n", filename);
		return false;
	}

	MotionScriptDesc script;
	KeyValues::ParseDesc(script, kvs);

	if (!Generate(script, fnmPathStripName(filename)))
	{
		Cleanup();
		return false;
	}

	EqString mopFilename = script.package;
	if (outputDir)
	{
		mopFilename = fnmPathCombine(outputDir, mopFilename);
		fnmPathFixSeparators(mopFilename);
		g_fileSystem->MakeDir(fnmPathStripName(mopFilename), SP_DIRECT);
	}

	// write made package
	WriteAnimationPackage(mopFilename, outputDir ? SP_DIRECT : SP_MOD);

	// master cleanup
	Cleanup();

	return true;
}

//************************************
// Generates the package of the script
//************************************
bool CMotionPackageGenerator::Generate(const MotionScriptDesc& script, const char* sourcePath)
{
	if(script.package.Length() == 0)
	{
		MsgError("No 'Package' key specified - must be output package file name\n");
		return false;
	}

	if (script.model.Length() == 0)
	{
		MsgError("No 'Model' key specified - must be EGF file name\n");
		return false;
	}

	m_model = Studio_LoadModel(script.model);
	if (m_model == nullptr)
	{
		MsgError("Failed to load studio model '%s'\n", script.model.ToCString());
		return false;
	}

	m_animPath = sourcePath;

	if (script.fbxSource.file.Length())
		LoadFBXAnimations(script.fbxSource);

	// begin script compilation
	MakeDefaultPoseAnimation();

	Msg("Processing animations\n");
	for (const MotionAnimationDesc& animDesc : script.animations)
		LoadAnimation(animDesc);

	Msg("Processing pose parameters\n");
	for (const MotionPoseParamDesc& poseParamDesc : script.poseParameters)
	{
		if (poseParamDesc.name.Length() == 0)
		{
			MsgError("Incorrect usage. Example: poseparameter <poseparam name> <min range> <max range>");
			continue;
		}

		posecontroller_t& controller = m_posecontrollers.append();
		strcpy(controller.name, poseParamDesc.name);
		controller.blendRange[0] = poseParamDesc.range.x;
		controller.blendRange[1] = poseParamDesc.range.y;
	}

	Msg("Processing sequences\n");
	for (const MotionSequenceDesc& seqDesc : script.sequences)
		LoadSequence(seqDesc);

	return true;
}


void CopyLumpToFile(IFileStream* data, int lump_type, ubyte* toCopy, int toCopySize)
{
	lumpfilelump_t lump;
	lump.size = toCopySize;
	lump.type = lump_type;
	data->Write(&lump, 1, sizeof(lump));
	data->Write(toCopy, toCopySize, 1);
}

void CMotionPackageGenerator::WriteAnimationPackage(const char* packageOutputFilename, ESearchPath searchPath)
{
	CMemoryStream lumpDataStream(PP_SL);
	lumpDataStream.Open(FS_OPEN_WRITE, nullptr, MIN_MOTIONPACKAGE_SIZE);

	lumpfilehdr_t header;
	header.ident = ANIMFILE_IDENT;
	header.version = ANIMFILE_VERSION;
	header.numLumps = 0;

	// separate m_animations on m_animationdescs and m_animframes
	ConvertAnimationsToWrite();

	CopyLumpToFile(&lumpDataStream, ANIMFILE_ANIMATIONS, (ubyte*)m_animationdescs.ptr(), m_animationdescs.numElem() * sizeof(animationdesc_t));
	header.numLumps++;

	// try to compress frame data
	const int framesLumpSize = m_animframes.numElem() * sizeof(animframe_t);

	unsigned long nCompressedFramesSize = framesLumpSize + 150;
	ubyte* pCompressedFrames = (ubyte*)PPAlloc(nCompressedFramesSize);

	memset(pCompressedFrames, 0, nCompressedFramesSize);

	int compressStatus = Z_ERRNO;

	// do not compress animation frames if option found
	if(g_cmdLine->Find("-nocompress") == -1)
		compressStatus = compress2(pCompressedFrames, &nCompressedFramesSize, (ubyte*)m_animframes.ptr(), framesLumpSize, 9);

	if(compressStatus == Z_OK)
	{
		MsgWarning("Successfully compressed frame data from %d to %d bytes\n", framesLumpSize, nCompressedFramesSize);

		// write decompression data size
		CopyLumpToFile(&lumpDataStream, ANIMFILE_UNCOMPRESSEDFRAMESIZE, (ubyte*)&framesLumpSize, sizeof(int));
		header.numLumps++;

		// write compressed frame data (decompress when loading MOP file)
		CopyLumpToFile(&lumpDataStream, ANIMFILE_COMPRESSEDFRAMES, pCompressedFrames, nCompressedFramesSize);
		header.numLumps++;

		PPFree(pCompressedFrames);
	}
	else
	{
		// write uncompressed frame data
		CopyLumpToFile(&lumpDataStream, ANIMFILE_ANIMATIONFRAMES, (ubyte*)m_animframes.ptr(), framesLumpSize);
	}

	CopyLumpToFile(&lumpDataStream, ANIMFILE_SEQUENCES, (ubyte*)m_sequences.ptr(), m_sequences.numElem() * sizeof(sequencedesc_t));
	CopyLumpToFile(&lumpDataStream, ANIMFILE_EVENTS, (ubyte*)m_events.ptr(), m_events.numElem() * sizeof(sequenceevent_t));
	CopyLumpToFile(&lumpDataStream, ANIMFILE_POSECONTROLLERS, (ubyte*)m_posecontrollers.ptr(), m_posecontrollers.numElem() * sizeof(posecontroller_t));
	header.numLumps += 3;

	IFileStreamPtr file = g_fileSystem->Open(packageOutputFilename, FS_OPEN_WRITE, searchPath);
	if(!file)
	{
		MsgError("Can't create file '%s' for writing!\n", packageOutputFilename);
		return;
	}

	file->Write(&header, 1, sizeof(header));
	lumpDataStream.WriteToStream(file);

	Msg("Total written bytes: %" PRId64 "\n", file->Tell());
}
