//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Events for animations and AI
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "anim_events.h"

#define ANIMATION_EVENT_NAME(event) { #event, event }

static const AnimationEventName s_animationEventNames[] =
{
	ANIMATION_EVENT_NAME(EV_SOUND),
	ANIMATION_EVENT_NAME(EV_MUZZLEFLASH),
	ANIMATION_EVENT_NAME(EV_IK_WORLDATTACH),
	ANIMATION_EVENT_NAME(EV_IK_LOCALATTACH),
	ANIMATION_EVENT_NAME(EV_IK_GROUNDATTACH),
	ANIMATION_EVENT_NAME(EV_IK_DETACH),
};

#undef ANIMATION_EVENT_NAME

ArrayCRef<AnimationEventName> GetAnimationEventNames()
{
	return s_animationEventNames;
}

AnimationEvent GetEventByName(const char* name)
{
	for (const AnimationEventName& eventName : s_animationEventNames)
	{
		if (!CString::CompareCaseIns(eventName.name, name))
			return eventName.event;
	}

	return EV_INVALID;
}

const char* GetEventName(AnimationEvent event)
{
	for (const AnimationEventName& eventName : s_animationEventNames)
	{
		if (eventName.event == event)
			return eventName.name;
	}

	return "EV_INVALID";
}
