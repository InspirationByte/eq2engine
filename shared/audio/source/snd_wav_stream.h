//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Streamed WAVe source
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "snd_wav_cache.h"

class CSoundSource_WaveStream : public CSoundSource_WaveCache
{
public:
	int				GetSamples(void* out, int samplesToRead, int startOffset, bool loop) const;

	bool			Load();
	void			Unload();

	bool			IsStreaming() const { return true; }

private:
	virtual void    ParseData(CRIFF_Parser &chunk);

	int             ReadData(void* out, int offset, int count) const;

	int				m_dataOffset;   // data chunk

	CRIFF_Parser*	m_reader{ nullptr };
};
