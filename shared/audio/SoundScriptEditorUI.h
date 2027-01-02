//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2022
//////////////////////////////////////////////////////////////////////////////////
// Description: Sound emitter system script editor
//////////////////////////////////////////////////////////////////////////////////

#pragma once

#if !defined(_RETAIL) && !defined(_PROFILE)
#define SOUNDSCRIPT_EDITOR
#endif

struct KVSection;

void SoundScriptEditorUIDraw(bool& open);

#ifdef SOUNDSCRIPT_EDITOR
// contents of a bank opened in the editor, with the edits that are not saved. nullptr when it is not open
const KVSection* SoundScriptEditorGetBank(const char* bankName);
#endif
