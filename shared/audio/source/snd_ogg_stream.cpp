//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Ogg Vorbis source stream
//////////////////////////////////////////////////////////////////////////////////

#include <minivorbis.h>
#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "snd_ogg_stream.h"

bool CSoundSource_OggStream::Load()
{
	// Open for binary reading
	m_oggFile = g_fileSystem->Open(GetFilename(), FS_OPEN_READ);
	if(!m_oggFile)
		return false;

	int ovResult = ov_open_callbacks(m_oggFile, &m_oggStream, nullptr, 0, eqVorbisFile::callbacks);
	if(ovResult < 0)
	{
		m_oggFile = nullptr;

		MsgError("Failed to load sound '%s', because it is not a valid Ogg file (%d)\n", GetFilename(), ovResult);
		return false;
	}

	vorbis_info* info = ov_info(&m_oggStream, -1);
	ParseFormat(*info);

	ParseData(&m_oggStream);

	if (m_numSamples <= 0)
		return false;

	const int stride = m_format.GetStride();
	const int headSamples = maMin(m_numSamples, SOUND_SOURCE_STREAM_HEAD_SIZE / stride);
	m_cacheSize = headSamples * stride;
	m_dataCache = (ubyte*)PPAlloc(m_cacheSize);
	GetSamples(m_dataCache, headSamples, 0, false);

	return true;
}

void CSoundSource_OggStream::Unload()
{
	if(m_oggFile)
	{
		ov_clear( &m_oggStream );
	}

	m_oggFile = nullptr;
	CSoundSource_OggCache::Unload();
}

void CSoundSource_OggStream::ParseData(OggVorbis_File* file)
{
	// only get number of samples
	m_numSamples = (uint)ov_pcm_total(file, -1);
}

int CSoundSource_OggStream::GetSamples(void* out, int samplesToRead, int startOffset, bool loop) const
{
	const int sampleSize = m_format.channels * (m_format.bitwidth >> 3);

	const int minSample = 0;
	const int maxSample = m_numSamples;

	int currentOffset = startOffset;
	int numSamplesRead = 0;
	int remainingSamples = samplesToRead;
	while (remainingSamples > 0)
	{
		const int numToRead = maMin(remainingSamples, maxSample - currentOffset);
		ReadData((ubyte*)out + numSamplesRead * sampleSize, currentOffset * sampleSize, numToRead * sampleSize);
		numSamplesRead += numToRead;

		if (numToRead < remainingSamples)
		{
			if (loop)
				currentOffset = minSample;
			else
				break;
		}
		remainingSamples -= numToRead;
	}

	return numSamplesRead;
}

int CSoundSource_OggStream::ReadData(void* out, int offset, int count) const
{
	const int sampleSize = m_format.channels * (m_format.bitwidth >> 3);
	OggVorbis_File* oggStream = const_cast<OggVorbis_File*>(&m_oggStream);

	// seek is slow, it reads and decodes again
	const int samplePos = offset / sampleSize;
	if (ov_pcm_tell(oggStream) != samplePos)
		ov_pcm_seek(oggStream, samplePos);

	int totalBytes = 0;
	while(totalBytes < count)
	{
		char* dest = ((char*)out) + totalBytes;
		const int readBytes = ov_read(oggStream, dest, count - totalBytes, 0, 2, 1, nullptr);

		if (readBytes <= 0)
			break;

		totalBytes += readBytes;
	}

	return 0;
}