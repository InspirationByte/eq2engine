//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: WAVe source
//////////////////////////////////////////////////////////////////////////////////

#pragma once

constexpr const int SOUND_SOURCE_MAX_LOOP_REGIONS = 2;
constexpr const int SOUND_SOURCE_STREAM_HEAD_SIZE = 128 * 1024;	// beginning of a streamed sound kept in memory, in bytes

class ISoundSource;
using ISoundSourcePtr = CRefPtr<ISoundSource>;

class ISoundSource
	: public RefCountedObject<ISoundSource>	// samples are also loaded by the stream thread
{
public:
	enum EFormatType
	{
		FORMAT_INVALID = 0,
		FORMAT_PCM = 1
	};

	struct Format
	{
		int dataFormat{ FORMAT_INVALID };
		int channels{ 0 };
		int bitwidth{ 0 };
		int frequency{ 0 };

		inline int GetStride() const { return (bitwidth >> 3) * channels; }
	};

	virtual ~ISoundSource() = default;

	static ISoundSourcePtr	CreateSound(const char *szFilename);

//----------------------------------------------------

	void					Ref_DeleteObject();

	int						GetNameHash() const { return m_nameHash; }
	const char*				GetFilename() const;
	void					SetFilename(const char* filename);

	virtual int             GetSamples(void* out, int samplesToRead, int startOffset, bool loop) const = 0;
	// all samples, only the beginning of the sound if it is streamed
	virtual void*			GetDataPtr(int& dataSize) const = 0;

	virtual const Format&	GetFormat() const = 0;
	virtual int				GetSampleCount() const = 0;

	virtual int				GetLoopRegions(int* samplePos) const = 0;

	virtual bool			IsStreaming() const = 0;
private:
	virtual bool			Load() = 0;
	virtual void			Unload() = 0;

	EqString				m_fileName;
	int						m_nameHash{ 0 };
};