//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2022
//////////////////////////////////////////////////////////////////////////////////
// Description:
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "dsm_loader.h"
#include "egf/model.h"
#include "egf/motionpackage.h"
#include "utils/KeyValuesDesc.h"

struct KVSection;
enum ESearchPath : int;
struct animCaBoneFrames_t;

// animCa script (.asc) description: a motion package of an EGF model

// moveVelocity <x y z> [rate]: the root moves back by velocity / rate per frame
struct MotionVelocityDesc
{
	DEFINE_KEYVALUES_DESC();
	Vector3D	velocity{ vec3_zero };
	float		rate{ 1.0f };
};

// animation <name> { path ...; }
struct MotionAnimationDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString			name;
	EqString			path;				// animation of the FBX source or ESA file name
	EqString			externalFile;		// replaces path
	EqString			subtract;			// animation subtracted by its first frame
	MotionVelocityDesc	moveVelocity;
	Vector3D			offset{ vec3_zero };
	int					crop[2]{ -1, -1 };	// first and last frame
	int					customLength{ -1 };
	bool				reverse{ false };
};

// events { <frame> { command ...; options ...; } }
struct MotionEventDesc
{
	float		frame{ 0.0f };
	EqString	command;
	EqString	options;
};

// weights { animation <name>; ... }
struct MotionWeightsDesc
{
	DEFINE_KEYVALUES_DESC();
	Array<EqString>		animations{ PP_SL };
};

// sequence <name> { animation <name>; or weights { ... } }
struct MotionSequenceDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString				name{ "unnamed_seq" };
	EqString				animation;
	MotionWeightsDesc		weights;		// replaces animation, blended by poseParameter
	Array<EqString>			layers{ PP_SL };	// sequenceLayer <sequence name>
	Array<MotionEventDesc>	events{ PP_SL };
	EqString				activity{ "ACT_INVALID" };
	EqString				poseParameter;
	EqString				timeParameter;
	float					frameRate{ 30.0f };
	float					transitionTime{ SEQ_DEFAULT_TRANSITION_TIME };
	int						activitySlot{ 0 };
	bool					loop{ false };
	bool					slotBlend{ false };
	bool					alignLengths{ false };
};

// poseParameter <name> <min> <max>
struct MotionPoseParamDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString	name;
	Vector2D	range{ vec2_zero };
};

// FBXSource <file> { meshFilter <mesh name>; }
struct MotionFBXSourceDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString	file;
	EqString	meshFilter;
};

struct MotionScriptDesc
{
	DEFINE_KEYVALUES_DESC();
	EqString					package;	// output .mop
	EqString					model;		// .egf the animations are made for
	MotionFBXSourceDesc			fbxSource;
	Array<MotionAnimationDesc>	animations{ PP_SL };
	Array<MotionPoseParamDesc>	poseParameters{ PP_SL };
	Array<MotionSequenceDesc>	sequences{ PP_SL };
};

class CMotionPackageGenerator
{
public:
	~CMotionPackageGenerator();

	// loads the script, generates and writes the package; outputDir replaces the game directory
	// as the root of the package path of the script
	bool CompileScript(const char* filename, const char* outputDir = nullptr);

	// generates the package of the script, the sources are looked up in sourcePath
	bool Generate(const MotionScriptDesc& script, const char* sourcePath);
	void WriteAnimationPackage(const char* packageOutputFilename, ESearchPath searchPath);

	// Setups ESA bones for conversion
	void SetupESABones(SharedModel::DSModel& model, ArrayRef<animCaBoneFrames_t> bones);

private:

	void Cleanup();

	// Finds and returns sequence index by name
	int	GetSequenceIndex(const char* name);

	// Finds and returns animation index by name
	int	GetAnimationIndex(const char* name);

	// Finds and returns pose controller index by name
	int	GetPoseControllerIndex(const char* name);

	// Loads all animations from FBX
	void LoadFBXAnimations(const MotionFBXSourceDesc& fbxSource);

	// Loads animation from file
	int LoadAnimationFromESA(const char* filename);

	// duplicates the animation for further processing. Returns new index
	int DuplicateAnimationByIndex(int animIndex, const char* newName);

	// Loads animation and applies its parameters
	void LoadAnimation(const MotionAnimationDesc& animDesc);

	// Adds sequence
	void LoadSequence(const MotionSequenceDesc& seqDesc);

	// Converts animations to writible format
	void ConvertAnimationsToWrite();

	// Makes standard pose.
	void MakeDefaultPoseAnimation();

	// Shifts animation start
	//void ShiftAnimationFrames(studioBoneFrame_t* bone, int new_start_frame);
	void TranslateAnimationFrames(SharedModel::DSBoneFrames& bone, const Vector3D& offset);

	// Subtracts the animation frames
	// IT ONLY SUBTRACTS BY FIRST FRAME OF otherbone
	void SubtractAnimationFrames(SharedModel::DSBoneFrames& bone, const SharedModel::DSBoneFrames& otherbone);

	// Advances every frame position on reversed velocity
	// Helps with motion capture issues.
	void VelocityBackTransform(SharedModel::DSBoneFrames& bone, const Vector3D& velocity);

	// Fills empty frames of animation
	// and interpolates non-empty to them.
	void InterpolateBoneAnimationFrames(SharedModel::DSBoneFrames& bone);

	// Crops animated bones
	void CropAnimationBoneFrames(SharedModel::DSBoneFrames& bone, int newStart, int newEnd);

	// Crops animation
	void CropAnimationDimensions(SharedModel::DSAnimData& animData, int newStart, int newEnd);

	// Reverse animation
	void ReverseAnimation(SharedModel::DSAnimData& animData);

	// Scales bone animation length
	void RemapBoneFrames(SharedModel::DSBoneFrames& bone, int newLength);

	// Scales animation length
	void RemapAnimationLength(SharedModel::DSAnimData& animData, int newLength);

	studioHdr_t*					m_model{ nullptr };
	Array<SharedModel::DSAnimData>	m_animations{ PP_SL };
	Array<sequencedesc_t>			m_sequences{ PP_SL };
	Array<sequenceevent_t>			m_events{ PP_SL };
	Array<posecontroller_t>			m_posecontrollers{ PP_SL };
	Array<animationdesc_t>			m_animationdescs{ PP_SL };
	Array<animframe_t>				m_animframes{ PP_SL };

	EqString						m_animPath{ "./" };
};