//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2022
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Engine Audio system
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "audio/IEqAudioSystem.h"

// this allows us to mix between samples in single source
// and also eliminates few reallocations to just copy to single AL buffer
#define USE_ALSOFT_BUFFER_CALLBACK		1

//-----------------------------------------------------------------

struct KVSection;
class CEqAudioSourceAL;

// Samples of a streamed sound read ahead for one voice: written by the stream thread, read by the OpenAL mixer
struct AudioStreamRing
{
	const ISoundSource*	sample{ nullptr };
	ubyte*				data{ nullptr };
	int					capacity{ 0 };		// all of these are in samples
	int					readPos{ 0 };
	int					count{ 0 };
	int					fillPos{ 0 };		// position in the sound to read next
	int					restartCount{ 0 };	// changes when the samples being read are not needed anymore
	bool				looping{ false };
	bool				ended{ false };		// nothing more to read
	bool				released{ false };	// the stream thread deletes it
};

// Audio system, controls voices
class CEqAudioSystemAL : public IEqAudioSystem
{
	friend class CEqAudioSourceAL;
	friend class CEqAudioStreamThread;
public:
	CEqAudioSystemAL();
	~CEqAudioSystemAL();

	void						Init();
	void						Shutdown();

	CRefPtr<IEqAudioSource>		CreateSource();
	void						DestroySource(IEqAudioSource* source);

	void						BeginUpdate();
	void						EndUpdate();

	void						StopAllSounds(int chanId = -1);
	void						PauseAllSounds(int chanId = -1);
	void						ResumeAllSounds(int chanId = -1);

	void						ResetMixer(int chanId);
	void						SetChannelVolume(int chanId, float value);
	void						SetChannelPitch(int chanId, float value);

	void						SetMasterVolume(float value);

	// sets listener properties
	void						SetListener(const maVec3& position,
											const maVec3& velocity,
											const maVec3& forwardVec,
											const maVec3& upVec);

	const maVec3&				GetListenerPosition() const;

	// loads sample source data
	ISoundSourcePtr				GetSample(const char* filename);
	Future<ISoundSourcePtr>		GetSampleAsync(const char* filename);
	void						AddSample(ISoundSource* sample);
	void						OnSampleDeleted(ISoundSource* sample);

	// finds the effect. May return EFFECT_ID_NONE
	AudioEffectId				FindEffect(const char* name) const;

	// sets the new effect
	void						SetEffect(int slot, AudioEffectId effect);
	int							GetEffectSlotCount() const;

	void						UpdateDeviceHRTF();

private:
	struct EffectInfo
	{
		char		name[32];
		ALuint		nAlEffect;
	};

	struct MixerChannel
	{
		// TODO: set lowPass / highPass there too

		float		volume{ 1.0f };
		float		pitch{ 1.0f };
		int			updateFlags{ 0 }; // IAudioSource::Update enum
	};

	struct SampleRequest
	{
		EqString					filename;
		Promise<ISoundSourcePtr>	promise;
	};

	using ContextParamsList = FixedArray<int, 32>;
	using MixerChannelList = FixedArray<MixerChannel, EQSND_MIXER_CHANNELS>;
	using EffectSlotList = FixedArray<ALuint, EQSND_EFFECT_SLOTS>;
	using SourceList = Array<CRefPtr<CEqAudioSourceAL>>;
	using SampleList = Map<int, ISoundSource*>;
	using EffectsList = Map<int, EffectInfo>;

	bool			CreateALEffect(const char* pszName, const KVSection& section, EffectInfo& effect);
	void			SuspendSourcesWithSample(ISoundSource* sample);

	AudioStreamRing* CreateStreamRing(const ISoundSource* sample);
	void			ReleaseStreamRing(AudioStreamRing* ring);
	void			RestartStreamRing(AudioStreamRing* ring, int samplePos, bool looping);
	int				ReadStreamRing(AudioStreamRing* ring, void* out, int numSamples, bool& starved);
	bool			FillNextStreamRing();
	bool			LoadNextSample();

	void			GetContextParams(ContextParamsList& paramsList) const;

	bool			InitContext();
	void			InitEffects();

	void			DestroyContext();
	void			DestroyEffects();

	MixerChannelList		m_mixerChannels;

	EffectSlotList			m_effectSlots;
	SourceList				m_sources{ PP_SL };	// tracked sources
	SampleList				m_samples{ PP_SL };
	Array<SampleRequest>	m_sampleRequests{ PP_SL };	// loaded by the stream thread
	EffectsList				m_effects{ PP_SL };
	Array<AudioStreamRing*>	m_streamRings{ PP_SL };

	struct Listener
	{
		maVec3 position{ vec3_zero };
		maVec3 velocity{ vec3_zero };
		maVec3 orientF{ vec3_forward };
		maVec3 orientU{ vec3_up };
	} m_listener;

	ALCcontext*				m_ctx{ nullptr };
	ALCdevice*				m_dev{ nullptr };
	bool					m_noSound{ true };
	bool					m_begunUpdate{ false };
};
