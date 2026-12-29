#include <AL/al.h>
#include <AL/alc.h>
#include <AL/efx.h>

#include "core/core_common.h"
#include "core/ConVar.h"

#include "eqSoundCommonAL.h"
#include "eqAudioSourceAL.h"
#include "eqAudioSystemAL.h"
#include "eqSoundMixer.h"

#include "source/snd_al_source.h"

DECLARE_CVAR(snd_effectRolloff, "0.25", "Distance attenuation of the sound in the effect slot (reverb), fraction of the source rolloff", CV_ARCHIVE);

static int GetLoopRegionIdx(int offsetInSamples, int* points, int regionCount)
{
	for (int i = 0; i < regionCount; ++i)
	{
		if (offsetInSamples >= points[i * 2]) //&& offsetInSamples <= points[i*2+1])
			return i;
	}
	return -1;
}

int WrapAroundSampleOffset(int sampleOffset, const ISoundSource* sample, bool looping)
{
	const int sampleCount = sample->GetSampleCount();

	if (looping)
	{
		int loopPoints[SOUND_SOURCE_MAX_LOOP_REGIONS * 2];
		const int numLoopRegions = sample->GetLoopRegions(loopPoints);

		const int loopRegionIdx = GetLoopRegionIdx(sampleOffset, loopPoints, numLoopRegions);
		const int sampleMin = (loopRegionIdx == -1) ? 0 : loopPoints[loopRegionIdx * 2];
		const int sampleMax = (loopRegionIdx == -1) ? sampleCount : loopPoints[loopRegionIdx * 2 + 1];

		const int sampleRange = sampleMax - sampleMin;

		if (sampleRange > 0)
			sampleOffset = sampleMin + ((sampleOffset - sampleMin) % sampleRange);
		else
			sampleOffset = sampleMin;
	}
	else
		sampleOffset = maMin(sampleOffset, sampleCount);

	return sampleOffset;
}

// the loop was turned off and the rest of the sample after it is playing
static bool IsInLoopTail(int sampleOffset, const ISoundSource* sample)
{
	int loopPoints[SOUND_SOURCE_MAX_LOOP_REGIONS * 2];
	const int numLoopRegions = sample->GetLoopRegions(loopPoints);

	const int loopRegionIdx = GetLoopRegionIdx(sampleOffset, loopPoints, numLoopRegions);
	return loopRegionIdx != -1 && sampleOffset > loopPoints[loopRegionIdx * 2 + 1];
}

//----------------------------------------------------------------------------------------------
// Sound source
//----------------------------------------------------------------------------------------------

CEqAudioSourceAL::CEqAudioSourceAL(CEqAudioSystemAL* owner) 
	: m_owner(owner)
{
}

CEqAudioSourceAL::~CEqAudioSourceAL()
{
	Release();
}

// Updates channel with user parameters
void CEqAudioSourceAL::UpdateParams(const Params& params, int overrideUpdateFlags)
{
	int mask = overrideUpdateFlags == -1 ? params.updateFlags : overrideUpdateFlags;

	// apply update flags from mixer
	if (mask & UPDATE_CHANNEL)
	{
		m_channel = params.channel;
		mask &= ~UPDATE_CHANNEL;
	}

	ArrayCRef<CEqAudioSystemAL::MixerChannel> channels = m_owner->m_mixerChannels;
	CEqAudioSystemAL::MixerChannel mixChannel = channels.inRange(m_channel) ? channels[m_channel] : CEqAudioSystemAL::MixerChannel{};

	mask |= mixChannel.updateFlags;
	if (mask == 0)
		return;

	const ALuint thisSource = m_source;

	// is that source needs setup again?
	if (thisSource == 0)
		return;

	if (mask & UPDATE_POSITION)
		alSourcefv(thisSource, AL_POSITION, params.position);

	if (mask & UPDATE_VELOCITY)
		alSourcefv(thisSource, AL_VELOCITY, params.velocity);

	if (mask & UPDATE_DIRECTION)
		alSourcefv(thisSource, AL_DIRECTION, params.direction);

	if (mask & UPDATE_CONE_ANGLES)
	{
		alSourcef(thisSource, AL_CONE_INNER_ANGLE, params.coneAngles.x);
		alSourcef(thisSource, AL_CONE_OUTER_ANGLE, params.coneAngles.y);
	}

	if(params.updateFlags & UPDATE_VOLUME)
		m_volume = params.volume;

	if (params.updateFlags & UPDATE_PITCH)
		m_pitch = params.pitch;

	if (mask & UPDATE_VOLUME)
	{
		alSourcef(thisSource, AL_GAIN, m_volume.x * mixChannel.volume);
		alSourcef(thisSource, AL_CONE_OUTER_GAIN, m_volume.y);
		alSourcef(thisSource, AL_CONE_OUTER_GAINHF, m_volume.z);
	}

	if (mask & UPDATE_PITCH)
		alSourcef(thisSource, AL_PITCH, m_pitch * mixChannel.pitch);

	if (mask & UPDATE_REF_DIST)
		alSourcef(thisSource, AL_REFERENCE_DISTANCE, params.referenceDistance);

	if (mask & UPDATE_AIRABSORPTION)
		alSourcef(thisSource, AL_AIR_ABSORPTION_FACTOR, params.airAbsorption);

	if (mask & UPDATE_ROLLOFF)
		alSourcef(thisSource, AL_ROLLOFF_FACTOR, params.rolloff);

	if (GetAlExt().alGenFilters)
	{
		if (mask & UPDATE_BANDPASS)
		{
			if (!m_filter)
			{
				GetAlExt().alGenFilters(1, &m_filter);
				ALCheckError("gen buffers");

				GetAlExt().alFilteri(m_filter, AL_FILTER_TYPE, AL_FILTER_BANDPASS);
				GetAlExt().alFilterf(m_filter, AL_BANDPASS_GAIN, 1.0f);
			}

			GetAlExt().alFilterf(m_filter, AL_BANDPASS_GAINLF, params.bandPass.x);
			GetAlExt().alFilterf(m_filter, AL_BANDPASS_GAINHF, params.bandPass.y);

			alSourcei(thisSource, AL_DIRECT_FILTER, m_filter);
		}
	}

	if (mask & UPDATE_EFFECTSLOT)
		m_effectSlot = params.effectSlot;

	// without it the effect does not get quieter with the distance and drowns the source
	if (mask & (UPDATE_ROLLOFF | UPDATE_EFFECTSLOT))
	{
		float rolloff;
		alGetSourcef(thisSource, AL_ROLLOFF_FACTOR, &rolloff);
		alSourcef(thisSource, AL_ROOM_ROLLOFF_FACTOR, maClamp(rolloff * snd_effectRolloff.GetFloat(), 0.0f, 10.0f));
	}

	// source copies the filter, set it again when the filter changes so the effect does not play the filtered out sound
	if (mask & (UPDATE_EFFECTSLOT | UPDATE_BANDPASS))
	{
		const ALint effectSlot = m_owner->m_effectSlots.inRange(m_effectSlot) ? m_owner->m_effectSlots[m_effectSlot] : AL_EFFECTSLOT_NULL;
		alSource3i(thisSource, AL_AUXILIARY_SEND_FILTER, effectSlot, 0, m_filter);
	}

	if (mask & UPDATE_RELATIVE)
	{
		const int tempValue = params.relative == true ? AL_TRUE : AL_FALSE;
		alSourcei(thisSource, AL_SOURCE_RELATIVE, tempValue);

		// temporary enable direct channels on relative sources (as spec says it will be only for non-mono sources)
		alSourcei(thisSource, AL_DIRECT_CHANNELS_SOFT, tempValue);
	}

	if (mask & UPDATE_LOOPING)
	{
		const bool loopingChanged = m_looping != params.looping;
		m_looping = params.looping;

		// samples were read ahead for the old state
		if (loopingChanged)
			RestartStreamRings();

		alSourcei(thisSource, AL_LOOPING, m_looping ? AL_TRUE : AL_FALSE);
	}

	if (mask & UPDATE_DO_REWIND)
	{
		for (int i = 0; i < m_streams.numElem(); ++i)
			m_streams[i].curPos = 0;
		RestartStreamRings();

#ifdef USE_ALSOFT_BUFFER_CALLBACK
		if(!GetAlExt().alBufferCallbackSOFT)
#endif
		{
			alSourceRewind(thisSource);
		}
	}

	if (mask & UPDATE_RELEASE_ON_STOP)
		m_releaseOnStop = params.releaseOnStop;

	// change state
	if (mask & UPDATE_STATE)
	{
		if (params.state == STOPPED)
		{
			alSourceStop(thisSource);
		}
		else if (params.state == PAUSED)
		{
			// HACK: make source armed
			if (m_state != PLAYING)
				alSourcePlay(thisSource);

			alSourcePause(thisSource);
		}
		else if (params.state == PLAYING)
		{
			alSourcePlay(thisSource);
		}

		m_state = params.state;
	}

	ALCheckError("source update");
}

void CEqAudioSourceAL::SetSamplePlaybackPosition(int sourceIdx, float seconds)
{
	for (int i = 0; i < m_streams.numElem(); ++i)
	{
		if (sourceIdx != -1 && sourceIdx != i)
			continue;

		SourceStream& stream = m_streams[i];
		const ISoundSource::Format& fmt = stream.sample->GetFormat();
		stream.curPos = WrapAroundSampleOffset(seconds * fmt.frequency, stream.sample, m_looping);

		if (stream.ring)
			m_owner->RestartStreamRing(stream.ring, stream.curPos, m_looping);
	}
}

float CEqAudioSourceAL::GetSamplePlaybackPosition(int sourceIdx) const
{
	if (m_streams.inRange(sourceIdx))
	{
		const SourceStream& stream = m_streams[sourceIdx];
		const ISoundSource::Format& fmt = stream.sample->GetFormat();
		return static_cast<float>(stream.curPos) / fmt.frequency;
	}
	return 0.0f;
}

void CEqAudioSourceAL::SetSampleVolume(int sourceIdx, float volume)
{
	if (sourceIdx == -1)
	{
		for (int i = 0; i < m_streams.numElem(); ++i)
			m_streams[i].volume = volume;

		return;
	}

	if(m_streams.inRange(sourceIdx))
		m_streams[sourceIdx].volume = volume;
}

float CEqAudioSourceAL::GetSampleVolume(int sourceIdx) const
{
	if (m_streams.inRange(sourceIdx))
		return m_streams[sourceIdx].volume;
	return 0.0f;
}

void CEqAudioSourceAL::SetSamplePitch(int sourceIdx, float pitch)
{
	if (sourceIdx == -1)
	{
		for (int i = 0; i < m_streams.numElem(); ++i)
			m_streams[i].pitch = pitch;

		return;
	}

	if (m_streams.inRange(sourceIdx))
		m_streams[sourceIdx].pitch = pitch;
}

float CEqAudioSourceAL::GetSamplePitch(int sourceIdx) const
{
	if (m_streams.inRange(sourceIdx))
		return m_streams[sourceIdx].pitch;
	return 0.0f;
}

int	CEqAudioSourceAL::GetSampleCount() const
{
	return m_streams.numElem();
}

void CEqAudioSourceAL::GetParams(Params& params) const
{
	const ALuint thisSource = m_source;
	if (thisSource == AL_NONE)
		return;

	params.channel = m_channel;

	// get current state of alSource
	alGetSourcefv(thisSource, AL_POSITION, params.position);
	alGetSourcefv(thisSource, AL_VELOCITY, params.velocity);
	params.volume = m_volume;
	params.pitch = m_pitch;
	alGetSourcef(thisSource, AL_REFERENCE_DISTANCE, &params.referenceDistance);
	alGetSourcef(thisSource, AL_ROLLOFF_FACTOR, &params.rolloff);
	alGetSourcef(thisSource, AL_AIR_ABSORPTION_FACTOR, &params.airAbsorption);

	params.looping = m_looping;
	
	int tempValue;
	alGetSourcei(thisSource, AL_SOURCE_RELATIVE, &tempValue);
	params.relative = (tempValue == AL_TRUE);

	if (m_filter != AL_NONE)
	{
		GetAlExt().alGetFilterf(m_filter, AL_BANDPASS_GAINLF, &params.bandPass.x);
		GetAlExt().alGetFilterf(m_filter, AL_BANDPASS_GAINHF, &params.bandPass.y);
	}

	int sourceState;
	alGetSourcei(thisSource, AL_SOURCE_STATE, &sourceState);

	// use AL state
	if (sourceState == AL_INITIAL || sourceState == AL_STOPPED)
		params.state = STOPPED;
	else if (sourceState == AL_PLAYING)
		params.state = PLAYING;
	else if (sourceState == AL_PAUSED)
		params.state = PAUSED;

	params.releaseOnStop = m_releaseOnStop;
}

void CEqAudioSourceAL::Setup(int chanId, const ISoundSource* sample, UpdateCallback fnCallback /*= nullptr*/)
{
	Setup(chanId, ArrayCRef<const ISoundSource*>(&sample, 1), fnCallback);
}

void CEqAudioSourceAL::Setup(int chanId, ArrayCRef<const ISoundSource*> samples, UpdateCallback fnCallback /*= nullptr*/)
{
	Release();
	InitSource();

	m_callback = fnCallback;
	m_channel = chanId;
	m_releaseOnStop = !m_callback;

	SetupSamples(samples);
}

void CEqAudioSourceAL::RestartStreamRings()
{
	for (SourceStream& stream : m_streams)
	{
		if (stream.ring)
			m_owner->RestartStreamRing(stream.ring, stream.curPos, m_looping);
	}
}

bool CEqAudioSourceAL::InitSource()
{
	ALuint source;

	// initialize source
	alGenSources(1, &source);
	if (!ALCheckError("gen source"))
	{
		m_source = source;
		return false;
	}

	alSourcei(source, AL_LOOPING, AL_FALSE);
	alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);
	alSourcei(source, AL_AUXILIARY_SEND_FILTER_GAIN_AUTO, AL_TRUE);
	alSourcef(source, AL_MIN_GAIN, 0.0f);
	alSourcef(source, AL_MAX_GAIN, 2.0f);
	alSourcef(source, AL_DOPPLER_FACTOR, 1.0f);
	alSourcef(source, AL_MAX_DISTANCE, F_INFINITY);

	// TODO: enable AL_SOURCE_SPATIALIZE_SOFT for non-relative sources by default
	// TODO: add support mixing for different sources using AL_SOFT_callback_buffer ext

	m_source = source;

	alGenBuffers(1, &m_buffer);
	ALCheckError("gen buffer");

	return true;
}

void CEqAudioSourceAL::Release()
{
	m_callback = nullptr;
	m_channel = -1;
	m_effectSlot = -1;
	m_state = STOPPED;

	if (m_source != AL_NONE)
	{
		alSourceStop(m_source);
		alSourcei(m_source, AL_BUFFER, 0);

		alDeleteBuffers(1, &m_buffer);
		alDeleteSources(1, &m_source);

		m_buffer = AL_NONE;
		m_source = AL_NONE;

		for (SourceStream& stream : m_streams)
		{
			if (stream.ring)
				m_owner->ReleaseStreamRing(stream.ring);
		}
		m_streams.clear();
	}

	if (m_filter != AL_NONE)
	{
		GetAlExt().alDeleteFilters(1, &m_filter);
		m_filter = AL_NONE;
	}
}

// updates channel (in cycle)
bool CEqAudioSourceAL::DoUpdate()
{
	if (!alIsSource(m_source))
	{
		// force destroy invalid source
		Release();
		m_releaseOnStop = true;
		return false;
	}

	// process user callback
	if (m_callback)
	{
		Params params;
		GetParams(params);

		m_callback(this, params);

		// update channel parameters
		UpdateParams(params);
	}
	else
	{
		// monitor mixer state
		const int channel = m_channel;
		if (m_owner->m_mixerChannels.inRange(channel))
		{
			const CEqAudioSystemAL::MixerChannel& mixChannel = m_owner->m_mixerChannels[channel];
			if (mixChannel.updateFlags)
			{
				Params params;
				GetParams(params);
				UpdateParams(params);
			}
		}
	}

	if (!m_streams.numElem())
	{
		return (m_releaseOnStop == false);
	}

	// get source state again
	int sourceState = AL_STOPPED;
	alGetSourcei(m_source, AL_SOURCE_STATE, &sourceState);

	if (sourceState == AL_INITIAL || sourceState == AL_STOPPED)
		m_state = STOPPED;
	else if (sourceState == AL_PLAYING)
		m_state = PLAYING;
	else if (sourceState == AL_PAUSED)
		m_state = PAUSED;

	// release channel if stopped
	if (m_releaseOnStop && m_state == STOPPED)
	{
		// drop voice
		Release();
	}

	return true;
}

static ALsizei AL_APIENTRY eqAlSoundSourceSampleDataCallback(void* userPtr, void* data, ALsizei size)
{
	CEqAudioSourceAL* audioSrc = reinterpret_cast<CEqAudioSourceAL*>(userPtr);
	return audioSrc->GetSampleBuffer(data, size);
}

ALsizei CEqAudioSourceAL::GetSampleBuffer(void* data, ALsizei size)
{
	const bool looping = m_looping;

	// silence before mix
	memset(data, 0, size);

	int numChannels;
	alGetBufferi(m_buffer, AL_CHANNELS, &numChannels);
	
	// We are mixing always into 16 bit no matter what
	const int sizeOfChannels = sizeof(short) * numChannels;
	const int requestedSamples = size / sizeOfChannels;
	int totalMixed = 0;

	constexpr const int MIN_SAMPLES = 2;
	constexpr const int EXTRA_SAMPLES_CORRECTION = 1;

	// we can mix up to 8 samples simultaneously
	for(SourceStream& stream : m_streams)
	{
		const ISoundSource* sample = stream.sample;
		const float sampleVolume = maMin(stream.volume, 1.0f);
		const float samplePitch = maMin(stream.pitch, 8.0f);

		// the loop is turned on again in the tail, it starts from the beginning and the tail plays to its end
		if (looping && !stream.ring && IsInLoopTail(stream.curPos, sample))
		{
			stream.tailPos = stream.curPos;
			stream.curPos = 0;
		}

		const int numSamplesToRead = maMax(MIN_SAMPLES, requestedSamples * samplePitch + (samplePitch < 1.0f ? EXTRA_SAMPLES_CORRECTION : 0));

		if (sampleVolume <= 0.0f || !stream.mixFunc)
		{
			// update playback progress still but don't mix
			bool starved;
			const int samplesSkipped = stream.ring ? m_owner->ReadStreamRing(stream.ring, nullptr, numSamplesToRead, starved) : numSamplesToRead;
			stream.curPos = WrapAroundSampleOffset(stream.curPos + samplesSkipped, sample, looping);
			stream.tailPos = -1;

			// silent sample must not hold the source when it has ended
			if (looping || stream.curPos < sample->GetSampleCount())
				totalMixed = requestedSamples;
			continue;
		}

		void* streamSamples = stackalloc(numSamplesToRead * sample->GetFormat().GetStride());

		if (stream.tailPos != -1)
		{
			const int tailSamples = sample->GetSamples(streamSamples, numSamplesToRead, stream.tailPos, false);
			stream.mixFunc(streamSamples, tailSamples, data, requestedSamples, sampleVolume, samplePitch);
			stream.tailPos = (tailSamples == numSamplesToRead) ? stream.tailPos + tailSamples : -1;
		}

		bool starved = false;
		const int samplesRead = stream.ring
			? m_owner->ReadStreamRing(stream.ring, streamSamples, numSamplesToRead, starved)
			: sample->GetSamples(streamSamples, numSamplesToRead, stream.curPos, looping);

		// the disk is late: play silence, a short read would stop the source
		if (starved)
			totalMixed = requestedSamples;

		const int mixedSamples = stream.mixFunc(streamSamples, samplesRead, data, requestedSamples, sampleVolume, samplePitch);
		
		stream.curPos = WrapAroundSampleOffset(stream.curPos + samplesRead, sample, looping);
		totalMixed = maMax(totalMixed, mixedSamples);
	}

	return totalMixed * sizeOfChannels;
}

void CEqAudioSourceAL::SetupStreamMixer(SourceStream& stream) const
{
	stream.mixFunc = nullptr;

	const ISoundSource::Format& fmt = stream.sample->GetFormat();
	const int sampleUnit = (fmt.bitwidth >> 3);
	if (sampleUnit == sizeof(uint8))
	{
		if (fmt.channels == 1)
			stream.mixFunc = Mixer::MixMono8;
		else if (fmt.channels == 2)
			stream.mixFunc = Mixer::MixStereo8;
	}
	else if (sampleUnit == sizeof(uint16))
	{
		if (fmt.channels == 1)
			stream.mixFunc = Mixer::MixMono16;
		else if (fmt.channels == 2)
			stream.mixFunc = Mixer::MixStereo16;
	}

	ASSERT_MSG(stream.mixFunc, "Unsupported audio sample '%s' format (bits=%d, channels=%d)", stream.sample->GetFilename(), fmt.bitwidth, fmt.channels);
}

void CEqAudioSourceAL::SetupSamples(ArrayCRef<const ISoundSource*> samples)
{
#if !USE_ALSOFT_BUFFER_CALLBACK
	ASSERT_MSG(samples.numElem() == 1, "SetupSample - USE_ALSOFT_BUFFER_CALLBACK required to setup more than one samples");
#endif

	ASSERT_MSG(samples.numElem() > 0, "SetupSample - No samples");
	ASSERT_MSG(samples.numElem() < EQSND_SAMPLE_COUNT, "SetupSamples - exceeding EQSND_SAMPLE_COUNT (%d), required %d", EQSND_SAMPLE_COUNT, samples.numElem());

	// create streams
	for (const ISoundSource* sample : samples)
	{
		SourceStream& stream = m_streams.append();
		stream.sample = const_cast<ISoundSource*>(sample);
	}

#if USE_ALSOFT_BUFFER_CALLBACK // all this possible because of this
	if (GetAlExt().alBufferCallbackSOFT)
	{
		int channels = 1;
		for (SourceStream& stream : m_streams)
		{
			ASSERT(stream.sample);
			if (stream.sample->IsStreaming())
				stream.ring = m_owner->CreateStreamRing(stream.sample);
			SetupStreamMixer(stream);
			channels = maMax(stream.sample->GetFormat().channels, channels);
		}

		// For multi-sample sound we need to specify the best format to work with if they are different
		// So we're mixing always into 16 bit no matter what
		ALenum alFormat;
		if (channels == 1)
			alFormat = AL_FORMAT_MONO16;
		else if (channels == 2)
			alFormat = AL_FORMAT_STEREO16;

		// TODO: choose device frequency?
		const ISoundSource::Format fmt = m_streams.front().sample->GetFormat();

		// set the callback on AL buffer
		// alBufferData will reset this to NULL for us
		GetAlExt().alBufferCallbackSOFT(m_buffer, alFormat, fmt.frequency, eqAlSoundSourceSampleDataCallback, this);
		alSourcei(m_source, AL_BUFFER, m_buffer);
		return;
	}
#endif // USE_ALSOFT_BUFFER_CALLBACK

	if (samples.front()->IsStreaming())
	{
		MsgError("Streamed sample '%s' requires AL_SOFT_callback_buffer\n", samples.front()->GetFilename());
		return;
	}

	const CSoundSource_OpenALCache* alSource = static_cast<const CSoundSource_OpenALCache*>(samples.front());
	alSourcei(m_source, AL_BUFFER, alSource->m_alBuffer);
}
