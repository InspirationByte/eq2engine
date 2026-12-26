//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2022
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Engine Audio system
//////////////////////////////////////////////////////////////////////////////////

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/efx.h>

#include "core/core_common.h"
#include "core/ConVar.h"
#include "core/ICommandLine.h"
#include "core/IDkCore.h"
#include "utils/KeyValues.h"

#include "render/IDebugOverlay.h"

#include "eqSoundCommonAL.h"
#include "eqAudioSystemAL.h"
#include "eqAudioSourceAL.h"
#include "source/snd_al_source.h"

using namespace Threading;
static CEqMutex s_audioSysMutex;

static CEqAudioSystemAL s_audioSystemAL;
IEqAudioSystem* g_audioSystem = &s_audioSystemAL;

#define EQSND_STREAM_RING_SIZE		(1024 * 512)	// 2.7 seconds of 48 kHz 16 bit stereo
#define EQSND_STREAM_CHUNK_SIZE		(1024 * 16)
#define EQSND_STREAM_THREAD_SLEEP	10

// Protects the rings. The mixer locks it, so never read files or decode under it
static CEqMutex s_streamRingMutex;

// Held by the stream thread while it uses a sample. Locked before s_streamRingMutex
static CEqMutex s_streamReadMutex;

// Held while a sample is loaded, so two threads do not load the same one. Locked before s_audioSysMutex
static CEqMutex s_sampleLoadMutex;

// Reads streamed samples ahead, so neither long frames nor slow disk are heard. Loads the requested samples
class CEqAudioStreamThread : public CEqThread
{
	int Run() override
	{
		while (!IsTerminating())
		{
			const bool ringFilled = s_audioSystemAL.FillNextStreamRing();
			if (!s_audioSystemAL.LoadNextSample() && !ringFilled)
				Platform_Sleep(EQSND_STREAM_THREAD_SLEEP);
		}
		return 0;
	}
};
static CEqAudioStreamThread s_audioStreamThread;

// AL context functions
static LPALCGETSTRINGISOFT alcGetStringiSOFT = nullptr;
static LPALCRESETDEVICESOFT alcResetDeviceSOFT = nullptr;

#define AL_LOAD_PROC(T, x)		x = (T)alGetProcAddress(#x)
#define ALC_LOAD_PROC(d, T, x)  x = (T)alcGetProcAddress(d, #x)

//---------------------------------------------------------

static void snd_hrtf_changed(ConVar* pVar, char const* pszOldValue)
{
	if(!g_audioSystem)
		return;

	((CEqAudioSystemAL*)g_audioSystem)->UpdateDeviceHRTF();
}

DECLARE_CVAR(snd_device, "0", nullptr, CV_ARCHIVE);
DECLARE_CVAR_CHANGE(snd_hrtf, "0", snd_hrtf_changed, nullptr, CV_ARCHIVE);
DECLARE_CVAR(snd_debug, "0", nullptr, CV_CHEAT);

//---------------------------------------------------------

CEqAudioSystemAL::CEqAudioSystemAL()
{
}

CEqAudioSystemAL::~CEqAudioSystemAL()
{
}

// init AL context
bool CEqAudioSystemAL::InitContext()
{
	if (g_cmdLine->Find("-noaudio") != -1)
		return false;

	Msg(" \n--------- AudioSystem Init --------- \n");

	// Init openAL
	Array<const char*> tempListChars(PP_SL);

	// check devices list
	const char* devices = (char*)alcGetString(nullptr, ALC_DEVICE_SPECIFIER);

	// go through device list (each device terminated with a single NULL, list terminated with double NULL)
	while ((*devices) != '\0')
	{
		tempListChars.append(devices);

		Msg("found sound device: %s\n", devices);
		devices += strlen(devices) + 1;
	}

	if (snd_device.GetInt() >= tempListChars.numElem())
	{
		MsgWarning("snd_device: Invalid audio device selected, reset to 0\n");
		snd_device.SetInt(0);
	}

	Msg("Audio device: %s\n", tempListChars[snd_device.GetInt()]);
	m_dev = alcOpenDevice((ALCchar*)tempListChars[snd_device.GetInt()]);

	if (!m_dev)
	{
		ALCheckDeviceForErrors(nullptr, "alcOpenDevice");
		return false;
	}

	if (alcIsExtensionPresent(m_dev, "ALC_SOFT_HRTF"))
	{
		ALC_LOAD_PROC(m_dev, LPALCGETSTRINGISOFT, alcGetStringiSOFT);
		ALC_LOAD_PROC(m_dev, LPALCRESETDEVICESOFT, alcResetDeviceSOFT);

		DevMsg(DEVMSG_SOUND, "Enumerate HRTF modes:\n");

		ALCint numHrtf;
		alcGetIntegerv(m_dev, ALC_NUM_HRTF_SPECIFIERS_SOFT, 1, &numHrtf);

		for (int i = 0; i < numHrtf; i++)
		{
			const ALCchar* name = alcGetStringiSOFT(m_dev, ALC_HRTF_SPECIFIER_SOFT, i);
			DevMsg(DEVMSG_SOUND, "    %d: %s\n", i+1, name);
		}
	}
	else
	{
		MsgInfo("EqAudio: HRTF is NOT supported.\n");
	}

	// configure context
	ContextParamsList al_context_params;
	GetContextParams(al_context_params);

	m_ctx = alcCreateContext(m_dev, al_context_params.ptr());
	if (!ALCheckDeviceForErrors(m_dev, "alcCreateContext"))
		return false;

	alcMakeContextCurrent(m_ctx);
	if (!ALCheckDeviceForErrors(m_dev, "alcMakeContextCurrent"))
		return false;

	// check HRTF state
	{
		ALCint hrtfState;
		alcGetIntegerv(m_dev, ALC_HRTF_SOFT, 1, &hrtfState);
		if (hrtfState)
		{
			const ALchar* name = alcGetString(m_dev, ALC_HRTF_SPECIFIER_SOFT);
			if(name)
				MsgInfo("EqAudio: HRTF enabled, using %s\n", name);
		}
	}

	// buffer callback is required for multi-source mixing
#if USE_ALSOFT_BUFFER_CALLBACK
	if (alIsExtensionPresent("AL_SOFT_callback_buffer"))
	{
		GetAlExt().AL_LOAD_PROC(LPALBUFFERCALLBACKSOFT, alBufferCallbackSOFT);
	}
	else
		ErrorMsg("AL_SOFT_callback_buffer is not supported, OpenAL-soft needs to be updated\n");
#endif


	return true;
}

void CEqAudioSystemAL::GetContextParams(ContextParamsList& paramsList) const
{
	const int frequency[] = { ALC_FREQUENCY, 44100 };
	const int effectSlots[] = { ALC_MAX_AUXILIARY_SENDS, EQSND_EFFECT_SLOTS };
	const int hrtfOn[] = { 
		ALC_HRTF_SOFT, snd_hrtf.GetBool(),
		ALC_HRTF_ID_SOFT, snd_hrtf.GetInt()-1,
	};

	paramsList.append(frequency, elementsOf(frequency));
	paramsList.append(effectSlots, elementsOf(effectSlots));
	paramsList.append(hrtfOn, elementsOf(hrtfOn));

	// must be always last
	const int terminator[] = {0, 0};
	paramsList.append(terminator, elementsOf(terminator));
}

void CEqAudioSystemAL::UpdateDeviceHRTF()
{
	if(!m_ctx || !alcResetDeviceSOFT)
		return;

	ContextParamsList al_context_params;
	GetContextParams(al_context_params);

	alcResetDeviceSOFT(m_dev, al_context_params.ptr());
}

// destroy AL context
void CEqAudioSystemAL::DestroyContext()
{
	// destroy context
	alcMakeContextCurrent(nullptr);
	alcDestroyContext(m_ctx);
	alcCloseDevice(m_dev);
}

// Initializes context and voices
void CEqAudioSystemAL::Init()
{
	// init OpenAL
	if (!InitContext())
		return;

	m_mixerChannels.setNum(EQSND_MIXER_CHANNELS);
	InitEffects();

	s_audioStreamThread.StartThread("AudioStream", TP_ABOVE_NORMAL);

	m_noSound = false;

	// set other properties
	alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);
}

void CEqAudioSystemAL::InitEffects()
{
	GetAlExt().AL_LOAD_PROC(LPALGENFILTERS, alGenFilters);
	GetAlExt().AL_LOAD_PROC(LPALDELETEFILTERS, alDeleteFilters);
	GetAlExt().AL_LOAD_PROC(LPALISFILTER, alIsFilter);
	GetAlExt().AL_LOAD_PROC(LPALFILTERI, alFilteri);
	GetAlExt().AL_LOAD_PROC(LPALFILTERIV, alFilteriv);
	GetAlExt().AL_LOAD_PROC(LPALFILTERF, alFilterf);
	GetAlExt().AL_LOAD_PROC(LPALFILTERFV, alFilterfv);
	GetAlExt().AL_LOAD_PROC(LPALGETFILTERI, alGetFilteri);
	GetAlExt().AL_LOAD_PROC(LPALGETFILTERIV, alGetFilteriv);
	GetAlExt().AL_LOAD_PROC(LPALGETFILTERF, alGetFilterf);
	GetAlExt().AL_LOAD_PROC(LPALGETFILTERFV, alGetFilterfv);

	if (!alcIsExtensionPresent(m_dev, ALC_EXT_EFX_NAME))
	{
		MsgWarning("Sound effects are NOT supported!\n");
		return;
	}

	GetAlExt().AL_LOAD_PROC(LPALGENEFFECTS, alGenEffects);
	GetAlExt().AL_LOAD_PROC(LPALDELETEEFFECTS, alDeleteEffects);
	GetAlExt().AL_LOAD_PROC(LPALISEFFECT, alIsEffect);
	GetAlExt().AL_LOAD_PROC(LPALEFFECTI, alEffecti);
	GetAlExt().AL_LOAD_PROC(LPALEFFECTIV, alEffectiv);
	GetAlExt().AL_LOAD_PROC(LPALEFFECTF, alEffectf);
	GetAlExt().AL_LOAD_PROC(LPALEFFECTFV, alEffectfv);
	GetAlExt().AL_LOAD_PROC(LPALGETEFFECTI, alGetEffecti);
	GetAlExt().AL_LOAD_PROC(LPALGETEFFECTIV, alGetEffectiv);
	GetAlExt().AL_LOAD_PROC(LPALGETEFFECTF, alGetEffectf);
	GetAlExt().AL_LOAD_PROC(LPALGETEFFECTFV, alGetEffectfv);

	GetAlExt().AL_LOAD_PROC(LPALGENAUXILIARYEFFECTSLOTS, alGenAuxiliaryEffectSlots);
	GetAlExt().AL_LOAD_PROC(LPALDELETEAUXILIARYEFFECTSLOTS, alDeleteAuxiliaryEffectSlots);
	GetAlExt().AL_LOAD_PROC(LPALISAUXILIARYEFFECTSLOT, alIsAuxiliaryEffectSlot);
	GetAlExt().AL_LOAD_PROC(LPALAUXILIARYEFFECTSLOTI, alAuxiliaryEffectSloti);
	GetAlExt().AL_LOAD_PROC(LPALAUXILIARYEFFECTSLOTIV, alAuxiliaryEffectSlotiv);
	GetAlExt().AL_LOAD_PROC(LPALAUXILIARYEFFECTSLOTF, alAuxiliaryEffectSlotf);
	GetAlExt().AL_LOAD_PROC(LPALAUXILIARYEFFECTSLOTFV, alAuxiliaryEffectSlotfv);
	GetAlExt().AL_LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTI, alGetAuxiliaryEffectSloti);
	GetAlExt().AL_LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTIV, alGetAuxiliaryEffectSlotiv);
	GetAlExt().AL_LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTF, alGetAuxiliaryEffectSlotf);
	GetAlExt().AL_LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTFV, alGetAuxiliaryEffectSlotfv);

	int maxEffectSlots = 0;
	alcGetIntegerv(m_dev, ALC_MAX_AUXILIARY_SENDS, 1, &maxEffectSlots);
	m_effectSlots.setNum(maxEffectSlots);

	GetAlExt().alGenAuxiliaryEffectSlots(maxEffectSlots, m_effectSlots.ptr());

	//
	// Load effect presets from file
	//
	const KVSection* soundSettings = g_eqCore->GetConfig().FindSection("Sound");

	const char* effectFilePath = soundSettings ? KV_GetValueString(soundSettings->FindSection("EFXScript"), 0, nullptr) : nullptr;
	if (effectFilePath == nullptr)
	{
		MsgError("InitEFX: EQCONFIG missing Sound:EFXScript !\n");
		return;
	}

	KVSection kvs;
	if (!KV_LoadFromFile(effectFilePath, -1, kvs))
	{
		MsgError("InitEFX: Can't init EFX from '%s'\n", effectFilePath);
		return;
	}

	for (const KVSection& effectSec : kvs.Keys())
	{
		const int nameHash = StringId24(effectSec.GetName(), true);

		EffectInfo effect;
		strcpy(effect.name, effectSec.GetName());

		const KVSection* typeNameKey = effectSec.FindSection("type");
		if (typeNameKey)
		{
			if (!CreateALEffect(KV_GetValueString(typeNameKey), effectSec, effect))
			{
				MsgError("SOUND: Cannot create effect '%s' with type %s!\n", effect.name, KV_GetValueString(typeNameKey));
				continue;
			}
		}
		else
		{
			MsgError("SOUND: Effect '%s' doesn't have type!\n", effect.name);
			continue;
		}

		DevMsg(DEVMSG_SOUND, "registering sound effect '%s'\n", effect.name);

		m_effects.insert(nameHash, effect);
	}
}

bool CEqAudioSystemAL::CreateALEffect(const char* pszName, const KVSection& section, EffectInfo& effect)
{
#define PARAM_VALUE(type, name, str_name)  AL_##type##_##name, maClamp(KV_GetValueFloat(section.FindSection(str_name), 0, AL_##type##_DEFAULT_##name), AL_##type##_MIN_##name, AL_##type##_MAX_##name)


	if (!CString::CompareCaseIns(pszName, "reverb"))
	{
		GetAlExt().alGenEffects(1, &effect.nAlEffect);
		if (!ALCheckError("gen buffers"))
			return false;

		GetAlExt().alEffecti(effect.nAlEffect, AL_EFFECT_TYPE, AL_EFFECT_REVERB);

		GetAlExt().alEffectf(effect.nAlEffect, PARAM_VALUE(REVERB, GAIN, "gain"));
		GetAlExt().alEffectf(effect.nAlEffect, PARAM_VALUE(REVERB, GAINHF, "gain_hf"));

		GetAlExt().alEffectf(effect.nAlEffect, PARAM_VALUE(REVERB, DECAY_TIME, "decay_time"));
		GetAlExt().alEffectf(effect.nAlEffect, PARAM_VALUE(REVERB, DECAY_HFRATIO, "decay_hf"));
		GetAlExt().alEffectf(effect.nAlEffect, PARAM_VALUE(REVERB, REFLECTIONS_DELAY, "reflection_delay"));
		GetAlExt().alEffectf(effect.nAlEffect, PARAM_VALUE(REVERB, REFLECTIONS_GAIN, "reflection_gain"));
		GetAlExt().alEffectf(effect.nAlEffect, PARAM_VALUE(REVERB, DIFFUSION, "diffusion"));
		GetAlExt().alEffectf(effect.nAlEffect, PARAM_VALUE(REVERB, DENSITY, "density"));
		GetAlExt().alEffectf(effect.nAlEffect, PARAM_VALUE(REVERB, AIR_ABSORPTION_GAINHF, "airabsorption_gain"));

		return true;
	}
	else if (!CString::CompareCaseIns(pszName, "echo"))
	{
		GetAlExt().alGenEffects(1, &effect.nAlEffect);
		if (!ALCheckError("gen buffers"))
			return false;

		GetAlExt().alEffecti(effect.nAlEffect, AL_EFFECT_TYPE, AL_EFFECT_ECHO);

		return true;
	}

#undef PARAM_VALUE

	return false;
}

void CEqAudioSystemAL::DestroyEffects()
{
	for (auto it = m_effects.begin(); !it.atEnd(); ++it)
		GetAlExt().alDeleteEffects(1, &it.value().nAlEffect);

	if(m_effectSlots.numElem())
		GetAlExt().alDeleteAuxiliaryEffectSlots(m_effectSlots.numElem(), m_effectSlots.ptr());
	m_effectSlots.clear(true);
	m_effects.clear(true);
}

// Destroys context and vocies
void CEqAudioSystemAL::Shutdown()
{
	StopAllSounds();
	DestroyEffects();

	// clear voices
	m_sources.clear(true);

	// the voices have released their rings, delete them
	s_audioStreamThread.StopThread();
	FillNextStreamRing();
	m_streamRings.clear(true);
	m_sampleRequests.clear(true);

	// delete sample sources
	m_samples.clear(true);

	// destroy context
	DestroyContext();

	m_noSound = true;
}

CRefPtr<IEqAudioSource> CEqAudioSystemAL::CreateSource()
{
	CScopedMutex m(s_audioSysMutex);
	const int index = m_sources.append(CRefPtr_new(CEqAudioSourceAL, this));

	return static_cast<CRefPtr<IEqAudioSource>>(m_sources[index]);
}

void CEqAudioSystemAL::DestroySource(IEqAudioSource* source)
{
	if (!source)
		return;

	CEqAudioSourceAL* src = static_cast<CEqAudioSourceAL*>(source);

	src->m_releaseOnStop = true;
	src->m_forceStop = true;
}

void CEqAudioSystemAL::StopAllSounds(int chanId /*= -1*/)
{
	// suspend all sources
	for (int i = 0; i < m_sources.numElem(); i++)
	{
		CEqAudioSourceAL* source = m_sources[i].Ptr();
		if (chanId == -1 || source->m_channel == chanId)
		{
			source->m_forceStop = true;
		}
	}
}

void CEqAudioSystemAL::PauseAllSounds(int chanId /*= -1*/)
{
	IEqAudioSource::Params param;
	param.set_state(IEqAudioSource::PAUSED);

	// suspend all sources
	for (int i = 0; i < m_sources.numElem(); i++)
	{
		CEqAudioSourceAL* source = m_sources[i].Ptr();
		if (chanId == -1 || source->m_channel == chanId)
			source->UpdateParams(param);
	}
}

void CEqAudioSystemAL::ResumeAllSounds(int chanId /*= -1*/)
{
	IEqAudioSource::Params param;
	param.set_state(IEqAudioSource::PLAYING);

	// suspend all sources
	for (int i = 0; i < m_sources.numElem(); i++)
	{
		CEqAudioSourceAL* source = m_sources[i].Ptr();
		if (chanId == -1 || source->m_channel == chanId)
			source->UpdateParams(param);
	}
}

void CEqAudioSystemAL::ResetMixer(int chanId)
{
	if (!m_mixerChannels.inRange(chanId))
		return;

	m_mixerChannels[chanId] = MixerChannel{};
}

void CEqAudioSystemAL::SetChannelVolume(int chanType, float value)
{
	if (!m_mixerChannels.inRange(chanType))
		return;

	MixerChannel& channel = m_mixerChannels[chanType];
	channel.volume = value;
	channel.updateFlags |= IEqAudioSource::UPDATE_VOLUME;
}

void CEqAudioSystemAL::SetChannelPitch(int chanType, float value)
{
	if (!m_mixerChannels.inRange(chanType))
		return;

	MixerChannel& channel = m_mixerChannels[chanType];
	channel.pitch = value;
	channel.updateFlags |= IEqAudioSource::UPDATE_PITCH;
}

// loads sample source data
ISoundSourcePtr CEqAudioSystemAL::GetSample(const char* filename)
{
	const int nameHash = StringId24(filename, true);
	{
		CScopedMutex m(s_audioSysMutex);
		auto it = m_samples.find(nameHash);
		if (!it.atEnd())
			return ISoundSourcePtr(*it);
	}

	CScopedMutex loadMutex(s_sampleLoadMutex);
	{
		// other thread could load it while this one waited
		CScopedMutex m(s_audioSysMutex);
		auto it = m_samples.find(nameHash);
		if (!it.atEnd())
			return ISoundSourcePtr(*it);
	}

	ISoundSourcePtr sampleSource = ISoundSource::CreateSound(filename);
	if (!sampleSource)
		return sampleSource;

	const ISoundSource::Format& fmt = sampleSource->GetFormat();
	if (fmt.dataFormat != ISoundSource::FORMAT_PCM || fmt.bitwidth > 16)	// not PCM or 32 bit
	{
		MsgWarning("Sound '%s' has unsupported format!\n", filename);
		return nullptr;
	}
	else if (fmt.channels > 2)
	{
		MsgWarning("Sound '%s' has unsupported channel count (%d)!\n", filename, fmt.channels);
		return nullptr;
	}

#if USE_ALSOFT_BUFFER_CALLBACK
	if (!GetAlExt().alBufferCallbackSOFT && !sampleSource->IsStreaming())
#else
	if (!sampleSource->IsStreaming())
#endif
	{
		// Set memory to OpenAL and destroy original source (as it's not needed anymore)
		sampleSource = ISoundSourcePtr(CRefPtr_new(CSoundSource_OpenALCache, sampleSource));
	}

	AddSample(sampleSource);
	return sampleSource;
}

Future<ISoundSourcePtr> CEqAudioSystemAL::GetSampleAsync(const char* filename)
{
	// there is no thread without a sound device
	if (!s_audioStreamThread.IsRunning())
		return Future<ISoundSourcePtr>::Succeed(GetSample(filename));

	CScopedMutex m(s_audioSysMutex);
	SampleRequest& request = m_sampleRequests.append();
	request.filename = filename;
	return request.promise.CreateFuture();
}

// Loads one of the samples requested by GetSampleAsync. Returns false when there is nothing to load
bool CEqAudioSystemAL::LoadNextSample()
{
	SampleRequest request;
	{
		CScopedMutex m(s_audioSysMutex);
		if (m_sampleRequests.isEmpty())
			return false;

		request = m_sampleRequests.front();
		m_sampleRequests.removeIndex(0);
	}

	PROF_EVENT("AudioSystemAL load sample");

	request.promise.SetResult(GetSample(request.filename));
	return true;
}

void CEqAudioSystemAL::AddSample(ISoundSource* sample)
{
	const int nameHash = sample->GetNameHash();

	{
		CScopedMutex m(s_audioSysMutex);
		auto it = m_samples.find(nameHash);
		ASSERT_MSG(it.atEnd(), "Audio sample '%s' is already registered\n", sample->GetFilename());
	}

	CScopedMutex m(s_audioSysMutex);
	m_samples.insert(nameHash, sample);
}

void CEqAudioSystemAL::OnSampleDeleted(ISoundSource* sampleSource)
{
	if (!sampleSource)
		return;

	{
		// was not added: failed to load or replaced by the OpenAL cache
		CScopedMutex m(s_audioSysMutex);
		auto it = m_samples.find(sampleSource->GetNameHash());
		if (it.atEnd() || *it != sampleSource)
			return;
	}

	// stop voices using that sample
	SuspendSourcesWithSample(sampleSource);

	// the stream thread may still be reading it
	if (sampleSource->IsStreaming())
	{
		CScopedMutex m(s_streamReadMutex);
	}

	DevMsg(DEVMSG_SOUND, "freeing sample %s\n", sampleSource->GetFilename());

	// remove from list
	{
		CScopedMutex m(s_audioSysMutex);
		m_samples.remove(sampleSource->GetNameHash());
	}
}

// finds the effect. May return EFFECTID_INVALID
AudioEffectId CEqAudioSystemAL::FindEffect(const char* name) const
{
	const int nameHash = StringId24(name, true);
	auto it = m_effects.find(nameHash);

	if (!it.atEnd())
		return it.value().nAlEffect;

	return EFFECT_ID_NONE;
}

// sets the new effect
void CEqAudioSystemAL::SetEffect(int slot, AudioEffectId effect)
{
	if (!m_effectSlots.inRange(slot))
		return;

	// used directly
	GetAlExt().alAuxiliaryEffectSloti(m_effectSlots[slot], AL_EFFECTSLOT_EFFECT, effect);
}

int	CEqAudioSystemAL::GetEffectSlotCount() const
{
	return m_effectSlots.numElem();
}

//-----------------------------------------------

void CEqAudioSystemAL::SuspendSourcesWithSample(ISoundSource* sample)
{
	CScopedMutex m(s_audioSysMutex);
	for (CEqAudioSourceAL* src : m_sources)
	{
		const int idx = arrayFindIndexF(src->m_streams, [&](const CEqAudioSourceAL::SourceStream& stream) {
			return stream.sample == sample;
		});

		// sadly, entire sound source has to be stopped
		if (idx != -1) 
			src->Release();
	}
}

AudioStreamRing* CEqAudioSystemAL::CreateStreamRing(const ISoundSource* sample)
{
	AudioStreamRing* ring = PPNew AudioStreamRing();
	ring->sample = sample;
	ring->capacity = EQSND_STREAM_RING_SIZE / sample->GetFormat().GetStride();
	ring->data = (ubyte*)PPAlloc(EQSND_STREAM_RING_SIZE);
	RestartStreamRing(ring, 0, false);

	CScopedMutex m(s_streamRingMutex);
	m_streamRings.append(ring);
	return ring;
}

void CEqAudioSystemAL::ReleaseStreamRing(AudioStreamRing* ring)
{
	CScopedMutex m(s_streamRingMutex);
	ring->released = true;
}

void CEqAudioSystemAL::RestartStreamRing(AudioStreamRing* ring, int samplePos, bool looping)
{
	const ISoundSource* sample = ring->sample;
	const int stride = sample->GetFormat().GetStride();

	// the beginning of the sound is in memory and plays while the thread reads the rest
	int headSize = 0;
	const ubyte* headData = (const ubyte*)sample->GetDataPtr(headSize);
	int headEnd = headSize / stride;

	if (looping)
	{
		int loopPoints[SOUND_SOURCE_MAX_LOOP_REGIONS * 2];
		const int numLoopRegions = sample->GetLoopRegions(loopPoints);
		for (int i = 0; i < numLoopRegions; ++i)
		{
			if (loopPoints[i * 2 + 1] > samplePos)
				headEnd = maMin(headEnd, loopPoints[i * 2 + 1]);
		}
	}

	const int numHeadSamples = maClamp(headEnd - samplePos, 0, ring->capacity);

	CScopedMutex m(s_streamRingMutex);
	++ring->restartCount;
	ring->looping = looping;
	ring->ended = false;
	ring->readPos = 0;
	ring->count = numHeadSamples;
	ring->fillPos = WrapAroundSampleOffset(samplePos + numHeadSamples, sample, looping);
	if (numHeadSamples > 0)
		memcpy(ring->data, headData + samplePos * stride, numHeadSamples * stride);
}

// Takes samples out of the ring, they are skipped if out is null.
// starved is set when the samples have not been read from the file yet
int CEqAudioSystemAL::ReadStreamRing(AudioStreamRing* ring, void* out, int numSamples, bool& starved)
{
	const int stride = ring->sample->GetFormat().GetStride();

	CScopedMutex m(s_streamRingMutex);
	const int numToRead = maMin(numSamples, ring->count);
	starved = numToRead < numSamples && !ring->ended;
	if (out)
	{
		const int numToEnd = maMin(numToRead, ring->capacity - ring->readPos);
		memcpy(out, ring->data + ring->readPos * stride, numToEnd * stride);
		memcpy((ubyte*)out + numToEnd * stride, ring->data, (numToRead - numToEnd) * stride);
	}
	ring->readPos = (ring->readPos + numToRead) % ring->capacity;
	ring->count -= numToRead;
	return numToRead;
}

// Reads one chunk for the ring that has the least samples. Returns false when there is nothing to read
bool CEqAudioSystemAL::FillNextStreamRing()
{
	static ubyte chunk[EQSND_STREAM_CHUNK_SIZE];

	CScopedMutex readMutex(s_streamReadMutex);

	AudioStreamRing* ring = nullptr;
	int restartCount = 0;
	int fillPos = 0;
	bool looping = false;
	{
		CScopedMutex m(s_streamRingMutex);
		for (int i = 0; i < m_streamRings.numElem(); ++i)
		{
			AudioStreamRing* checkRing = m_streamRings[i];
			if (checkRing->released)
			{
				PPFree(checkRing->data);
				delete checkRing;
				m_streamRings.fastRemoveIndex(i--);
				continue;
			}

			const int chunkSamples = EQSND_STREAM_CHUNK_SIZE / checkRing->sample->GetFormat().GetStride();
			if (checkRing->ended || checkRing->capacity - checkRing->count < chunkSamples)
				continue;

			if (!ring || checkRing->count < ring->count)
				ring = checkRing;
		}

		if (!ring)
			return false;

		restartCount = ring->restartCount;
		fillPos = ring->fillPos;
		looping = ring->looping;
	}

	PROF_EVENT("AudioSystemAL read stream");

	const ISoundSource* sample = ring->sample;
	const int stride = sample->GetFormat().GetStride();
	const int chunkSamples = EQSND_STREAM_CHUNK_SIZE / stride;

	// silence if the file cannot be read
	memset(chunk, 0, sizeof(chunk));
	const int numRead = sample->GetSamples(chunk, chunkSamples, fillPos, looping);

	CScopedMutex m(s_streamRingMutex);
	if (ring->released || ring->restartCount != restartCount)
		return true;

	const int writePos = (ring->readPos + ring->count) % ring->capacity;
	const int numToEnd = maMin(numRead, ring->capacity - writePos);
	memcpy(ring->data + writePos * stride, chunk, numToEnd * stride);
	memcpy(ring->data, chunk + numToEnd * stride, (numRead - numToEnd) * stride);

	ring->count += numRead;
	ring->fillPos = WrapAroundSampleOffset(fillPos + numRead, sample, looping);
	ring->ended = numRead < chunkSamples;
	return true;
}

// updates all channels
void CEqAudioSystemAL::BeginUpdate()
{
	if (m_begunUpdate)
		return;

	m_begunUpdate = true;
	alcSuspendContext(m_ctx);
}

void CEqAudioSystemAL::EndUpdate()
{
	if (!m_begunUpdate)
		return;

	m_begunUpdate = false;

	PROF_EVENT("AudioSystemAL EndUpdate");

	CScopedMutex m(s_audioSysMutex);
	for (int i = 0; i < m_sources.numElem(); i++)
	{
		CEqAudioSourceAL* src = m_sources[i].Ptr();
		if (src->m_forceStop)
		{
			src->Release();
			src->m_forceStop = false;
		}

		if (!src->DoUpdate() && src->m_releaseOnStop)
		{
			m_sources.fastRemoveIndex(i);
			i--;
		}
	}

	// setup orientation parameters
	const float orient[] = { m_listener.orientF.x,  m_listener.orientF.y,  m_listener.orientF.z, -m_listener.orientU.x, -m_listener.orientU.y, -m_listener.orientU.z };

	alListenerfv(AL_POSITION, m_listener.position);
	alListenerfv(AL_VELOCITY, m_listener.velocity);
	alListenerfv(AL_ORIENTATION, orient);

	alcProcessContext(m_ctx);

	for (MixerChannel& mixChan : m_mixerChannels)
		mixChan.updateFlags = 0;

#ifdef ENABLE_DEBUG_DRAWING
	if (snd_debug.GetBool())
	{
		uint sampleMem = 0;
		for (auto it = m_samples.begin(); !it.atEnd(); ++it)
		{
			const ISoundSource* sample = *it;
			if (sample->IsStreaming())
				continue;

			sampleMem += sample->GetSampleCount() * sample->GetFormat().GetStride();
		}

		uint playing = 0;
		for (CEqAudioSourceAL* src : m_sources)
			playing += (src->GetState() == IEqAudioSource::PLAYING);

		debugoverlay->Text(color_white, "-----SOUND STATISTICS-----");
		debugoverlay->Text(color_white, "  sources: %d, (%d allocated)", playing, m_sources.numElem());
		debugoverlay->Text(color_white, "  samples: %d, mem: %d kbytes (non-streamed)", m_samples.size(), sampleMem / 1024);
	}
#endif // ENABLE_DEBUG_DRAWING
}

void CEqAudioSystemAL::SetMasterVolume(float value)
{
	alListenerf(AL_GAIN, value);
}

// sets listener properties
void CEqAudioSystemAL::SetListener(const maVec3& position,
	const maVec3& velocity,
	const maVec3& forwardVec,
	const maVec3& upVec)
{
	m_listener.position = position;
	m_listener.velocity = velocity;
	m_listener.orientF = forwardVec;
	m_listener.orientU = upVec;
}

// gets listener properties
const maVec3& CEqAudioSystemAL::GetListenerPosition() const
{
	return m_listener.position;
}
