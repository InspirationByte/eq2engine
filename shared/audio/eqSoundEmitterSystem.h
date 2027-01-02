//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2022
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Sound Emitter System
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "core/IEqParallelJobs.h"
#include "audio/IEqAudioSystem.h"
#include "eqSoundEmitterCommon.h"
#include "eqSoundScript.h"

struct SoundScriptDesc;
struct SoundEmitterData;
struct KVSection;
struct ChannelDef;
class CSoundingObject;
class CEmitterObjectSound;
class CSoundScriptEditor;
class ConCommandBase;

// the sound emitter system
class CSoundEmitterSystem : public IParallelJob
{
	friend class CSoundingObject;
	friend class CEmitterObjectSound;
	friend class CSoundScriptEditor;
public:
	CSoundEmitterSystem();
	~CSoundEmitterSystem();

	void				Init(float defaultMaxDistance, ArrayCRef<ChannelDef> channelDefs);
	void				Shutdown();

	void				FreeAllBanks();
	void				LoadScriptBank(const char* scriptFileName);
	void				LoadScriptBank(const char* bankName, const KVSection& bankSection);
	void				FreeScriptBank(const char* bankName);

	bool				IsValidSound(const char* pszName);
	bool				PrecacheSound(const char* pszName);

	// Loads the samples in the background, call it until it returns true: the sound can be emitted
	// (or its files cannot be loaded). Use it for long sounds like music that are started during the game
	bool				PrecacheSoundAsync(const char* pszName);
	int					EmitSound(EmitParams* emit);
	void				StopAllSounds();

	void				Update();

	void				GetAllSoundsList(Array<SoundScriptDesc*>& list) const;
	static const char*	GetScriptName(SoundScriptDesc* desc);

	void				DbgPrintInfo() const;
private:
	struct ScriptBank
	{
		EqString					name;
		Map<uint, SoundScriptDesc>	sounds{ PP_SL };
	};

	bool				CreateSoundScript(ScriptBank& scriptBank, const KVSection& scriptSection, const KVSection* defaultsSec = nullptr);
	void				ParseSoundScript(SoundScriptDesc& script, const KVSection& scriptSection, const KVSection* defaultsSec) const;

	int					EmitSoundInternal(EmitParams* emit, int objUniqueId, CSoundingObject* soundingObj);

	SoundScriptDesc*	FindSoundScript(const char* soundName) const;
	void				OnRemoveSoundingObject(CSoundingObject* obj);

	static int			EmitterUpdateCallback(IEqAudioSource* source, IEqAudioSource::Params& params, CWeakPtr<SoundEmitterData> emitter);
	static int			LoopSourceUpdateCallback(IEqAudioSource* source, IEqAudioSource::Params& params, SoundScriptDesc* script);

	bool				SwitchSourceState(SoundEmitterData* emit, bool isVirtual);
	int					ChannelTypeByName(const char* str) const;

	// for SoundScript editor
	void				UpdateScriptBank(const char* bankName, const KVSection& bankSection, const KVSection* oldBankSection);
	void				UpdateSoundScript(SoundScriptDesc& script, const KVSection& scriptSection, const KVSection* defaultsSec);

	void				Execute() override;

	using ChannelTypes = FixedArray<ChannelDef, CHAN_MAX>;

	struct PendingSound
	{
		EmitParams					params;
		int							objUniqueId;
		CWeakPtr<CSoundingObject>	soundingObj;
	};

	CEqTimer				m_updateTimer;
	ChannelTypes			m_channelTypes;

	Map<uint, ScriptBank>	m_allSounds{ PP_SL };

	Set<CSoundingObject*>	m_soundingObjects{ PP_SL };
	Array<PendingSound>		m_pendingStartSounds{ PP_SL };
	SoundScriptDesc*		m_isolateSound{ nullptr };
	SoundScriptDesc*		m_dbgFilterSound{ nullptr };
	
	float					m_defaultMaxDistance{ 100.0f };
	float					m_deltaTime{ 0.0f };
	bool					m_isInit{ false };
};

extern CStaticAutoPtr<CSoundEmitterSystem> g_sounds;
