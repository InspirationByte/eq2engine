//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Animation event ids (declared in SC files also)
//////////////////////////////////////////////////////////////////////////////////

#pragma once

enum AnimationEvent
{
	EV_INVALID = -1,

	EV_SOUND,
	EV_MUZZLEFLASH,

	EV_IK_WORLDATTACH = 100,
	EV_IK_LOCALATTACH,
	EV_IK_GROUNDATTACH,
	EV_IK_DETACH,

	EV_COUNT,
};

// the name of an event in motion scripts (sequence event commands)
struct AnimationEventName
{
	const char*		name;
	AnimationEvent	event;
};

ArrayCRef<AnimationEventName>	GetAnimationEventNames();

AnimationEvent	GetEventByName(const char* name);
const char*		GetEventName(AnimationEvent event);
