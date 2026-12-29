//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2022
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium Sound Emitter System
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IDkCore.h"
#include "core/IEqParallelJobs.h"
#include "core/ConCommand.h"
#include "core/ConVar.h"

#include "render/IDebugOverlay.h"

#include "utils/KeyValues.h"
#include "math/Random.h"

#include "source/snd_source.h"
#include "eqSoundEmitterPrivateTypes.h"
#include "eqSoundEmitterObject.h"
#include "eqSoundEmitterSystem.h"
#include "SoundScriptEditorUI.h"


#define SOUND_DEFAULT_PATH		"sounds/"

using namespace Threading;
static Threading::CEqMutex s_soundEmitterSystemMutex;

CStaticAutoPtr<CSoundEmitterSystem> g_sounds;

static void cmd_vars_sounds_list(const ConCommandBase* base, Array<EqString>& list, const char* query)
{
	Array<SoundScriptDesc*> sndList(PP_SL);
	g_sounds->GetAllSoundsList(sndList);
	for (int i = 0; i < sndList.numElem(); ++i)
		list.append(sndList[i]->name);
}

DECLARE_CMD_VARIANTS(snd_test_scriptsound, "Test the scripted sound", cmd_vars_sounds_list, 0)
{
	if (CMD_ARGC > 0)
	{
		g_sounds->PrecacheSound(CMD_ARGV(0).ToCString());

		EmitParams ep;
		ep.flags = (EMITSOUND_FLAG_FORCE_CACHED | EMITSOUND_FLAG_FORCE_2D);
		ep.name = (char*)CMD_ARGV(0).ToCString();

		if (g_sounds->EmitSound(&ep) == CHAN_INVALID)
			MsgError("Cannot play - not valid sound '%s'\n", CMD_ARGV(0).ToCString());
	}
}

DECLARE_CVAR(snd_scriptsound_debug, "0", nullptr, CV_CHEAT);
DECLARE_CVAR(snd_scriptsound_showWarnings, "0", nullptr, 0);
DECLARE_CMD(snd_scriptsound_info, "Print script sound info", 0)
{
	g_sounds->DbgPrintInfo();
}

//----------------------------------------------------------------------------
//
//    SOUND EMITTER SYSTEM
//
//----------------------------------------------------------------------------

CSoundEmitterSystem::CSoundEmitterSystem()
	: IParallelJob("SoundEmitterSystemJob")
{
}

CSoundEmitterSystem::~CSoundEmitterSystem()
{
}

void CSoundEmitterSystem::DbgPrintInfo() const
{
	MsgInfo("Channel types:\n");
	for(const ChannelDef& chan : m_channelTypes)
		MsgInfo(" %d: %s (max %d)\n", chan.id, chan.name, chan.limit);

	MsgInfo("Banks:\n");
	for(const ScriptBank& bank : m_allSounds)
	{
		int totalSamples = 0;
		int cachedSamples = 0;
		for(const SoundScriptDesc& desc : bank.sounds)
		{
			totalSamples += desc.soundFileNames.numElem();
			cachedSamples += desc.samples.numElem();
		}
		MsgInfo(" %s: %d sounds (%d/%d cached samples)\n", bank.name.ToCString(), bank.sounds.size(), cachedSamples, totalSamples);
	}
}

void CSoundEmitterSystem::Init(float defaultMaxDistance, ArrayCRef<ChannelDef> channelDefs)
{
	if(m_isInit)
		return;

	InitSignal();

	m_channelTypes.clear();
	m_defaultMaxDistance = defaultMaxDistance;

	for (int i = 0; i < channelDefs.numElem(); ++i)
	{
		m_channelTypes.append(channelDefs[i]);
		g_audioSystem->ResetMixer(channelDefs[i].id);
	}
	m_isInit = true;
}

void CSoundEmitterSystem::Shutdown()
{
	FreeAllBanks();

	CScopedMutex m(s_soundEmitterSystemMutex);
	m_channelTypes.clear(true);

	m_isInit = false;
}

void CSoundEmitterSystem::FreeAllBanks()
{
	StopAllSounds();

	CScopedMutex m(s_soundEmitterSystemMutex);
	m_allSounds.clear(true);
}

bool CSoundEmitterSystem::IsValidSound(const char* pszName)
{
	if (*pszName == 0)
		return false;

	// find the present sound file
	SoundScriptDesc* script = FindSoundScript(pszName);
	if (!script)
		return false;

	return script->samples.numElem() > 0;
}

static EqString GetSampleFileName(const char* name)
{
	if (name[0] == '$')
		return name + 1;
	return fnmPathCombine(SOUND_DEFAULT_PATH, name);
}

bool CSoundEmitterSystem::PrecacheSound(const char* pszName)
{
	if (*pszName == 0)
		return false;

	// find the present sound file
	SoundScriptDesc* script = FindSoundScript(pszName);
	if (!script)
	{
		if (snd_scriptsound_showWarnings.GetBool())
			MsgError("PrecacheSound: script '%s' not loaded\n", pszName);
		return false;
	}

	CScopedMutex m(s_soundEmitterSystemMutex);
	if(script->samples.isEmpty())
	{
		script->sampleRequests.clear();
		for(const EqString& name : script->soundFileNames)
		{
			const EqString soundName = GetSampleFileName(name);
			ISoundSourcePtr sample = g_audioSystem->GetSample(soundName);
			if (sample)
				script->samples.append(sample);
			else
				MsgError("Can't precache sample '%s' for '%s'\n", soundName.ToCString(), pszName);
		}
	}

	return script->samples.numElem() > 0;
}

bool CSoundEmitterSystem::PrecacheSoundAsync(const char* pszName)
{
	CScopedMutex m(s_soundEmitterSystemMutex);

	// unknown sounds are reported by EmitSound
	SoundScriptDesc* script = FindSoundScript(pszName);
	if (!script || script->samples.numElem())
		return true;

	Array<Future<ISoundSourcePtr>>& requests = script->sampleRequests;
	if (requests.isEmpty())
	{
		for (const EqString& name : script->soundFileNames)
			requests.append(g_audioSystem->GetSampleAsync(GetSampleFileName(name)));
	}

	for (const Future<ISoundSourcePtr>& request : requests)
	{
		if (!request.HasResult())
			return false;
	}

	for (int i = 0; i < requests.numElem(); ++i)
	{
		const ISoundSourcePtr& sample = requests[i].GetResult();
		if (sample)
			script->samples.append(sample);
		else
			MsgError("Can't precache sample '%s' for '%s'\n", script->soundFileNames[i].ToCString(), pszName);
	}
	requests.clear();
	return true;
}

SoundScriptDesc* CSoundEmitterSystem::FindSoundScript(const char* soundName) const
{
	const uint nameHash = StringId(soundName, true );
	for (auto bankIt = m_allSounds.begin(); !bankIt.atEnd(); ++bankIt)
	{
		auto it = bankIt.value().sounds.find(nameHash);
		if (!it.atEnd())
		{
			return &(*it);
		}
	}

	return nullptr;
}

// simple sound emitter
int CSoundEmitterSystem::EmitSound(EmitParams* ep)
{
	return EmitSoundInternal(ep, -1, nullptr);
}

int CSoundEmitterSystem::EmitSoundInternal(EmitParams* ep, int objUniqueId, CSoundingObject* soundingObj)
{
	ASSERT(ep);

	const bool forceStartOnUpdate = (ep->flags & EMITSOUND_FLAG_START_ON_UPDATE);
	if(forceStartOnUpdate && !(ep->flags & EMITSOUND_FLAG_PENDING))
	{
		CScopedMutex m(s_soundEmitterSystemMutex);
		PendingSound& pending = m_pendingStartSounds.append();
		pending.params = (*ep);
		pending.params.flags &= ~EMITSOUND_FLAG_START_ON_UPDATE;
		pending.params.flags |= EMITSOUND_FLAG_PENDING;
		pending.objUniqueId = objUniqueId;
		pending.soundingObj.Assign(soundingObj);
		
		return CHAN_INVALID;
	}

	SoundScriptDesc* script = FindSoundScript(ep->name.ToCString());
	if (!script)
	{
		if (snd_scriptsound_showWarnings.GetBool())
			MsgError("EmitSound: unknown sound '%s'\n", ep->name.ToCString());

		return CHAN_INVALID;
	}
#ifndef _RETAIL
	if(m_isolateSound && script != m_isolateSound)
		return CHAN_INVALID;
#endif

	if(script->samples.isEmpty() && (ep->flags & EMITSOUND_FLAG_FORCE_CACHED))
	{
		if(snd_scriptsound_showWarnings.GetBool())
			MsgWarning("Warning! use of EMITSOUND_FLAG_FORCE_CACHED flag on %s!\n", ep->name.ToCString());
		PrecacheSound(ep->name.ToCString());
	}

	if (!script->samples.numElem())
	{
		MsgWarning("WARNING! Script sound '%s' is not cached!\n", script->name.ToCString());
		return CHAN_INVALID;
	}

	const maVec3 listenerPos = g_audioSystem->GetListenerPosition();

	const bool releaseOnStop = soundingObj == nullptr || (ep->flags & EMITSOUND_FLAG_RELEASE_ON_STOP);
	const bool is2Dsound = script->is2d || (ep->flags & EMITSOUND_FLAG_FORCE_2D);
	const bool startSilent = (ep->flags & EMITSOUND_FLAG_STARTSILENT);
	bool isAudibleToStart = !startSilent;
	if (!is2Dsound)
	{
		const float distToSoundSqr = maLengthSqr(ep->origin - listenerPos);
		isAudibleToStart = !startSilent && (distToSoundSqr < maSqr(script->maxDistance));
	}
	
	if (!isAudibleToStart && releaseOnStop)
	{
		return CHAN_INVALID;
	}

	if (!releaseOnStop && !soundingObj)
	{
		ASSERT_FAIL("Invalid value for releaseOnStop set\n");
	}
	
	const int channelType = (ep->channelType != CHAN_INVALID) ? ep->channelType : script->channelType;

	SoundEmitterData tmpEmit;
	SoundEmitterData* edata = &tmpEmit;
	if(soundingObj)
	{
		if (objUniqueId != CSoundingObject::ID_RANDOM)
			soundingObj->StopEmitter(objUniqueId, true);

		const int usedSounds = soundingObj->GetChannelSoundCount(channelType);

		// if entity reached the maximum sound count for self
		// at specific channel, we stop first sound
		if(usedSounds >= m_channelTypes[channelType].limit)
			soundingObj->StopFirstEmitterByChannel(channelType);

		edata = PPNew SoundEmitterData();
		{
			CScopedMutex m(s_soundEmitterSystemMutex);
			m_soundingObjects.insert(soundingObj);
		}
	}

	// fill in start params
	edata->script.Assign(script);
	edata->soundingObj = soundingObj;
	edata->channelType = channelType;

	const float randPitch = (ep->flags & EMITSOUND_FLAG_RANDOM_PITCH) ? maRandomFloat(-0.05f, 0.05f) : 0.0f;
	edata->epPitch = ep->pitch + randPitch;
	edata->epVolume = ep->volume;
	edata->epRadiusMultiplier = ep->radiusMultiplier;
	edata->sampleId = ep->sampleId;

	edata->CreateNodeRuntime();
	
	// apply inputs (if any) to emitter data
	edata->SetInputValue(s_loopRemainTimeFactorNameHash, 0, 1.0f);
	for (int i = 0; i < ep->inputs.numElem(); ++i)
		edata->SetInputValue(ep->inputs[i].nameHash, 0, ep->inputs[i].value);
	
	if (isAudibleToStart)
		edata->UpdateNodes();

	IEqAudioSource::Params& virtualParams = edata->virtualParams;
	virtualParams.set_looping(script->loop);		// TODO: auto loop if repeat marker
	virtualParams.set_relative(is2Dsound);
	virtualParams.set_position(ep->origin);
	virtualParams.set_channel(channelType);
	virtualParams.set_state(startSilent ? IEqAudioSource::STOPPED : IEqAudioSource::PLAYING);
	virtualParams.set_releaseOnStop(releaseOnStop);
	virtualParams.set_effectSlot(ep->effectSlot);

	ep->channelType = channelType;

	if (soundingObj && channelType != CHAN_INVALID)
		++soundingObj->m_numChannelSounds[channelType];

	// try start sound
	// TODO: EMITSOUND_FLAG_STARTSILENT handling here?
	if(soundingObj)
		soundingObj->AddEmitter(objUniqueId, edata);
	else
		SwitchSourceState(edata, !isAudibleToStart);

	return ep->channelType;
}

bool CSoundEmitterSystem::SwitchSourceState(SoundEmitterData* emit, bool isVirtual)
{
	SoundScriptDesc* script = emit->script;

	CRefPtr<IEqAudioSource> soundSource = emit->soundSource;

#ifndef _RETAIL
	if (m_isolateSound && script != m_isolateSound)
	{
		g_audioSystem->DestroySource(soundSource);
		emit->soundSource = nullptr;
		return false;
	}
#endif

	// start the real sound
	if (!isVirtual && emit->virtualParams.state != IEqAudioSource::STOPPED && !soundSource)
	{
		FixedArray<const ISoundSource*, 16> samples;
		bool hasLoop = script->loop;
		if (script->randomSample || emit->sampleId != -1)
		{
			const ISoundSource* bestSample = script->GetBestSample(emit->sampleId);
			ASSERT(bestSample);	// shouldn't really happen

			samples.append(bestSample);
			hasLoop = hasLoop || bestSample->GetLoopRegions(nullptr) > 0;
		}
		else
		{
			// put all samples
			samples.append(script->samples);
			for(const ISoundSource* sample : samples)
				hasLoop = hasLoop || sample->GetLoopRegions(nullptr) > 0;
		}

		// sound parameters to initialize SoundEmitter
		emit->virtualParams.set_looping(hasLoop);
		IEqAudioSource::Params startParams = emit->virtualParams;

		CRefPtr<IEqAudioSource> source = g_audioSystem->CreateSource();
		emit->soundSource = source;

		if (!emit->soundingObj)
		{
			// no sounding object
			// set looping sound to self destruct when outside max distance

			auto callbackFunc = [script](IEqAudioSource* source, IEqAudioSource::Params& params) -> int 
			{
				return LoopSourceUpdateCallback(source, params, script);
			};

			if(hasLoop)
				source->Setup(startParams.channel, samples, callbackFunc);
			else
				source->Setup(startParams.channel, samples, nullptr);

			emit->CalcFinalParameters(1.0f, startParams);
		}
		else
		{
			auto callbackFunc = [script, emit = CWeakPtr(emit)](IEqAudioSource* source, IEqAudioSource::Params& params) -> int
			{
				return EmitterUpdateCallback(source, params, emit);
			};

			source->Setup(startParams.channel, samples, callbackFunc);

			emit->UpdateNodes();
			emit->CalcFinalParameters(emit->soundingObj->GetSoundVolumeScale(), startParams);
		}

		// start sound
		source->UpdateParams(startParams);

#ifdef ENABLE_DEBUG_DRAWING
		if (snd_scriptsound_debug.GetBool() && (!m_dbgFilterSound || m_dbgFilterSound == script))
		{
			DbgSphere()
				.Position(startParams.position).Radius(startParams.referenceDistance)
				.Color(color_yellow)
				.Name(EqString::Format("emit %x", emit))
				.Time(30.0f);

			EqString inputParams;
			for (int i = 0; i < script->nodeDescs.numElem(); ++i)
			{
				const SoundNodeDesc& nodeDesc = script->nodeDescs[i];
				if (nodeDesc.type != SOUND_NODE_INPUT)
					continue;
				inputParams.AppendFmt("  %s: %.2f\n", nodeDesc.name, emit->GetInputValue(i, 0));
			}

			DbgText3D()
				.Position(startParams.position)
				.Distance(50.0f)
				.Text("start %s\nv=%.2f\np=%.2f\n\n%s", script->name.ToCString(), startParams.volume[0], startParams.pitch, inputParams.ToCString())
				.Time(30.0f)
				.Name(EqString::Format("emit %x", emit));
		
		}
#endif
		return true;
	}
	
	if (soundSource)
	{
#ifdef ENABLE_DEBUG_DRAWING
		if (snd_scriptsound_debug.GetBool() && (!m_dbgFilterSound || m_dbgFilterSound == script))
		{
			DbgText3D()
				.Position(emit->virtualParams.position)
				.Distance(50.0f)
				.Color(color_red)
				.Text("stop/destroy %s", script->name.ToCString())
				.Time(30.0f)
				.Name(EqString::Format("emit %x", emit));

		}
#endif

		// stop and drop the sound
		if (isVirtual || soundSource->GetState() == IEqAudioSource::STOPPED)
		{
			// new voice would start the loop again
			if ((emit->loopCommand & 31) == LOOPCMD_TAIL)
				emit->virtualParams.set_state(IEqAudioSource::STOPPED);

			g_audioSystem->DestroySource(soundSource);
			emit->soundSource = nullptr;
		}

		return true;
	}

	return false;
}

void CSoundEmitterSystem::StopAllSounds()
{
	CScopedMutex m(s_soundEmitterSystemMutex);

	// remove pending sounds
	m_pendingStartSounds.clear();

	for (auto it = m_soundingObjects.begin(); !it.atEnd(); ++it)
	{
		CSoundingObject* obj = it.key();
		obj->StopEmitter(CSoundingObject::ID_ALL, true);
	}
	m_soundingObjects.clear(true);
}

int CSoundEmitterSystem::EmitterUpdateCallback(IEqAudioSource* soundSource, IEqAudioSource::Params& params, CWeakPtr<SoundEmitterData> emitter)
{
	if (!emitter)
		return 0;

	const SoundScriptDesc* script = emitter->script;
	CSoundingObject* soundingObj = emitter->soundingObj;

	if (!script || !soundingObj)
		return 0;

	IEqAudioSource::Params& virtualParams = emitter->virtualParams;
	IEqAudioSource::Params& nodeParams = emitter->nodeParams;

	const bool loopCommandChanged = (emitter->loopCommand & LOOPCMD_FLAG_CHANGED);
	const ELoopCommand loopCommand = (ELoopCommand)(emitter->loopCommand & 31);

	if (loopCommand == LOOPCMD_FADE_IN || loopCommand == LOOPCMD_FADE_OUT)
	{
		float loopRemainTimeFactor = emitter->loopCommandTimeFactor;
		const float remainTimeFactorTarget = (loopCommand == LOOPCMD_FADE_IN) ? 1.0f : 0.0f;
		const float diff = remainTimeFactorTarget - loopRemainTimeFactor;
		if (maAbs(static_cast<double>(diff)) > F_EPS)
		{
			loopRemainTimeFactor += g_sounds->m_deltaTime * emitter->loopCommandRatePerSecond * maSign(diff);
			loopRemainTimeFactor = maClamp(loopRemainTimeFactor, 0.0f, 1.0f);

			emitter->SetInputValue(s_loopRemainTimeFactorNameHash, 0, loopRemainTimeFactor);
			emitter->loopCommandTimeFactor = loopRemainTimeFactor;
		}
		else
		{
			// target reached
			if (loopCommand == LOOPCMD_FADE_OUT)
				params.set_state(IEqAudioSource::STOPPED);

			emitter->loopCommand = LOOPCMD_NONE;
			emitter->loopCommandTimeFactor = remainTimeFactorTarget;
		}
	}
	else if(loopCommandChanged)
	{
		emitter->SetInputValue(s_loopRemainTimeFactorNameHash, 0, 1.0f);
	}

	emitter->loopCommand &= ~LOOPCMD_FLAG_CHANGED;

	emitter->UpdateNodes();
	emitter->CalcFinalParameters(soundingObj->GetSoundVolumeScale(), params);

#ifdef ENABLE_DEBUG_DRAWING
	if (snd_scriptsound_debug.GetBool() && (!g_sounds->m_dbgFilterSound || g_sounds->m_dbgFilterSound == script))
	{
		DbgSphere()
			.Position(params.position).Radius(params.referenceDistance)
			.Color(color_white)
			.Name(EqString::Format("strt emit %x", emitter.Ptr()))
			.Time(10.0f);

		EqString inputParams;
		for (int i = 0; i < script->nodeDescs.numElem(); ++i)
		{
			const SoundNodeDesc& nodeDesc = script->nodeDescs[i];
			if (nodeDesc.type != SOUND_NODE_INPUT)
				continue;
			inputParams.AppendFmt("  %s: %.2f\n", nodeDesc.name, emitter->GetInputValue(i, 0));
		}

		DbgText3D()
			.Position(params.position)
			.Distance(50.0f)
			.Text("update %s\nv=%.2f\np=%.2f\n\n%s", script->name.ToCString(), params.volume[0], params.pitch, inputParams.ToCString())
			.Time(10.0f)
			.Name(EqString::Format("strt emit %x", emitter.Ptr()));
	}
#endif

	// update samples volume if they were
	{
		for (int i = 0; i < soundSource->GetSampleCount(); ++i)
		{
			const float playbackPos = emitter->samplePos[i];
			soundSource->SetSampleVolume(i, emitter->sampleVolume[i]);
			soundSource->SetSamplePitch(i, emitter->samplePitch[i]);

			if (playbackPos >= 0.0f)
			{
				soundSource->SetSamplePlaybackPosition(i, playbackPos);
				emitter->samplePos[i] = -1.0f;
			}
		}
	}

	// clear out update flags here only since we're applied everything
	nodeParams.updateFlags = 0;
	virtualParams.state = params.state;

	if (!params.relative)
	{
		const maVec3 listenerPos = g_audioSystem->GetListenerPosition();

		const float distToSoundSqr = maLengthSqr(params.position - listenerPos);
		const float maxDistSqr = maSqr(script->maxDistance);
		const bool isAudible = distToSoundSqr < maxDistSqr;

		// switch emitter between virtual and real here
		g_sounds->SwitchSourceState(emitter, !isAudible);
	}

	return 0;
}

int CSoundEmitterSystem::LoopSourceUpdateCallback(IEqAudioSource* source, IEqAudioSource::Params& params, SoundScriptDesc* script)
{
	if (params.relative)
		return 0;

	const maVec3 listenerPos = g_audioSystem->GetListenerPosition();

	const float distToSoundSqr = maLengthSqr(params.position - listenerPos);
	const float maxDistSqr = maSqr(script->maxDistance);
	if (distToSoundSqr > maxDistSqr)
	{
		params.set_state(IEqAudioSource::STOPPED);
	}
	return 0;
}

void CSoundEmitterSystem::Execute()
{
	g_audioSystem->BeginUpdate();

	const maVec3 listenerPos = g_audioSystem->GetListenerPosition();
	{
		CScopedMutex m(s_soundEmitterSystemMutex);

		for (auto it = m_soundingObjects.begin(); !it.atEnd(); ++it)
		{
			CSoundingObject* obj = it.key();

			if (!obj->UpdateEmitters(listenerPos))
				m_soundingObjects.remove(it);
		}

		// start all pending sounds we accumulated during sound pause
		for (PendingSound& pending : m_pendingStartSounds)
		{
			EmitSoundInternal(&pending.params, pending.objUniqueId, pending.soundingObj);
		}
		m_pendingStartSounds.clear();
	}

	g_audioSystem->EndUpdate();
}

//
// Updates all emitters and sound system itself
//
void CSoundEmitterSystem::Update()
{
	CEqJobManager* jobMng = g_parallelJobs->GetJobMng();
	if(!GetSignal() || GetSignal()->Wait(0))
	{
		InitJob();
		jobMng->StartJob(this);
	}

	m_deltaTime = m_updateTimer.GetTime(true);
}

void CSoundEmitterSystem::OnRemoveSoundingObject(CSoundingObject* obj)
{
	CScopedMutex m(s_soundEmitterSystemMutex);
	m_soundingObjects.remove(obj);
}

//
// Loads sound scripts
//
void CSoundEmitterSystem::LoadScriptBank(const char* scriptFileName)
{
#ifdef SOUNDSCRIPT_EDITOR
	// the edits stay after the bank is loaded again
	const KVSection* editedBank = SoundScriptEditorGetBank(scriptFileName);
	if (editedBank)
	{
		LoadScriptBank(scriptFileName, *editedBank);
		return;
	}
#endif

	KVSection kvs;
	if(!KV_LoadFromFile(scriptFileName, -1, kvs))
	{
		MsgError("*** Error! Failed to open sound script bank file '%s'!\n", scriptFileName);
		return;
	}

	LoadScriptBank(scriptFileName, kvs);
}

// default <key> <value>
static void AddBankDefault(KVSection& defaultsSec, const KVSection& bankKey)
{
	if (CString::CompareCaseIns("default", bankKey.GetName()))
		return;

	EqStringRef paramName, value;
	bankKey.GetValues(paramName, value);
	defaultsSec.AddKey(paramName, value.ToCString());
}

//
// Loads sound scripts from the section, bankName is used to free the bank
//
void CSoundEmitterSystem::LoadScriptBank(const char* bankName, const KVSection& bankSection)
{
	const uint nameHash = StringId(bankName, true);

	CScopedMutex m(s_soundEmitterSystemMutex);
	if (!m_allSounds.find(nameHash).atEnd())
		return;

	ScriptBank& scriptBank = *m_allSounds.insert(nameHash);
	scriptBank.name = bankName;

	DevMsg(DEVMSG_SOUND, "Loading sound script bank '%s'\n", bankName);

	KVSection defaultsSec;
	for(const KVSection& sec : bankSection.Keys())
	{
		if (sec.IsSection())
		{
			CreateSoundScript(scriptBank, sec, &defaultsSec);
		}
		else
		{
			AddBankDefault(defaultsSec, sec);
		}
	}
}

void CSoundEmitterSystem::FreeScriptBank(const char* bankName)
{
	CScopedMutex m(s_soundEmitterSystemMutex);
	const uint nameHash = StringId(bankName, true);
	m_allSounds.remove(nameHash);
}

bool CSoundEmitterSystem::CreateSoundScript(ScriptBank& scriptBank, const KVSection& scriptSection, const KVSection* defaultsSec)
{
	const EqStringRef soundName = scriptSection.GetName();
	const uint nameHash = StringId(soundName, true);

	// try finding this sound in loaded banks
	for (auto bankIt = m_allSounds.begin(); !bankIt.atEnd(); ++bankIt)
	{
		const ScriptBank& otherBank = bankIt.value();
		auto it = otherBank.sounds.find(nameHash);
		if (!it.atEnd())
		{
			ASSERT_FAIL("Bank %s: sound '%s' already exist in bank %s", scriptBank.name.ToCString(), soundName.ToCString(), otherBank.name.ToCString());
			return false;
		}
	}

	SoundScriptDesc& newSound = *scriptBank.sounds.insert(nameHash);
	newSound.name = soundName;

	ParseSoundScript(newSound, scriptSection, defaultsSec);

	return true;
}

void CSoundEmitterSystem::ParseSoundScript(SoundScriptDesc& script, const KVSection& scriptSection, const KVSection* defaultsSec) const
{
	SoundScriptDesc::ParseDesc(script, scriptSection, defaultsSec);

	auto sectionGetOrDefault = [&, defaultsSec](const char* name) {
		const KVSection* sec = scriptSection.FindSection(name);
		if (!sec && defaultsSec)
			sec = defaultsSec->FindSection(name);
		return sec;
	};

	script.maxDistance = KV_GetValueFloat(sectionGetOrDefault("maxDistance"), 0, m_defaultMaxDistance);
	script.startLoopTime = KV_GetValueFloat(sectionGetOrDefault("startLoopTime"), 0, 0.0f);
	script.stopLoopTime = KV_GetValueFloat(sectionGetOrDefault("stopLoopTime"), 0, 0.0f);
	script.loop = KV_GetValueBool(sectionGetOrDefault("loop"), 0, false);
	script.is2d = KV_GetValueBool(sectionGetOrDefault("is2d"), 0, false);

	{
		const KVSection* chanKey = sectionGetOrDefault("channel");

		if (chanKey)
		{
			const char* chanName = KV_GetValueString(chanKey);
			script.channelType = ChannelTypeByName(chanName);

			if (script.channelType == CHAN_INVALID)
			{
				Msg("Invalid channel '%s' for sound %s\n", chanName, script.name.ToCString());
				script.channelType = 0;
			}
		}
		else
			script.channelType = 0;
	}
}

int CSoundEmitterSystem::ChannelTypeByName(const char* str) const
{
	for (int i = 0; i < m_channelTypes.numElem(); i++)
	{
		if (!CString::CompareCaseIns(str, m_channelTypes[i].name))
			return m_channelTypes[i].id;
	}

	return CHAN_INVALID;
}

void CSoundEmitterSystem::GetAllSoundsList(Array<SoundScriptDesc*>& list) const
{
	for (auto bankIt = m_allSounds.begin(); !bankIt.atEnd(); ++bankIt)
	{
		for (auto it = bankIt.value().sounds.begin(); !it.atEnd(); ++it)
			list.append(&(*it));
	}
}

const char* CSoundEmitterSystem::GetScriptName(SoundScriptDesc* desc)
{
	return desc->name;
}

#ifdef SOUNDSCRIPT_EDITOR

// Applies the edited bank. Sounds with the same section as in oldBankSection are not touched
void CSoundEmitterSystem::UpdateScriptBank(const char* bankName, const KVSection& bankSection, const KVSection* oldBankSection)
{
	// emitters are updated by the job
	GetSignal()->Wait();

	CScopedMutex m(s_soundEmitterSystemMutex);

	auto bankIt = m_allSounds.find(StringId(bankName, true));
	if (bankIt.atEnd())
		return;

	ScriptBank& scriptBank = *bankIt;
	for (auto it = scriptBank.sounds.begin(); !it.atEnd();)
	{
		SoundScriptDesc& script = *it;
		if (bankSection.FindSection(script.name, KV_FLAG_SECTION))
		{
			++it;
			continue;
		}

		if (m_isolateSound == &script)
			m_isolateSound = nullptr;
		if (m_dbgFilterSound == &script)
			m_dbgFilterSound = nullptr;

		// voices without an owner use the script
		for (ISoundSource* sample : script.samples)
			g_audioSystem->OnSampleDeleted(sample);
		it = scriptBank.sounds.remove(it);
	}

	KVSection defaultsSec;
	for (const KVSection& sec : bankSection.Keys())
	{
		if (!sec.IsSection())
		{
			AddBankDefault(defaultsSec, sec);
			continue;
		}

		const KVSection* oldSec = oldBankSection ? oldBankSection->FindSection(sec.GetName(), KV_FLAG_SECTION) : nullptr;
		if (oldSec && oldSec->Equals(sec))
			continue;

		auto it = scriptBank.sounds.find(StringId(sec.GetName(), true));
		if (it.atEnd())
			CreateSoundScript(scriptBank, sec, &defaultsSec);
		else
			UpdateSoundScript(*it, sec, &defaultsSec);
	}
}

// Running emitters get the new parameters, they start again only when the samples or their playback are changed
void CSoundEmitterSystem::UpdateSoundScript(SoundScriptDesc& script, const KVSection& scriptSection, const KVSection* defaultsSec)
{
	const Array<EqString> oldFileNames = script.soundFileNames;
	const bool oldRandomSample = script.randomSample;
	const bool oldLoop = script.loop;
	const bool wasPrecached = script.samples.numElem() > 0;

	script.nodeDescs.clear();
	script.splineDescs.clear();
	script.soundFileNames.clear();
	ParseSoundScript(script, scriptSection, defaultsSec);

	bool sameSamples = oldFileNames.numElem() == script.soundFileNames.numElem();
	for (int i = 0; i < oldFileNames.numElem() && sameSamples; ++i)
		sameSamples = !oldFileNames[i].Compare(script.soundFileNames[i]);

	if (!sameSamples)
	{
		script.samples.clear();
		script.sampleRequests.clear();
		if (wasPrecached)
			PrecacheSound(script.name);
	}

	const bool needRestart = !sameSamples || oldRandomSample != script.randomSample || oldLoop != script.loop;

	for (auto it = m_soundingObjects.begin(); !it.atEnd(); ++it)
	{
		for (SoundEmitterData* emitter : it.key()->m_emitters)
		{
			if (emitter->script != &script)
				continue;

			// the emitter is deleted when it has nothing to play
			if (script.samples.isEmpty())
			{
				emitter->script = nullptr;
				continue;
			}

			emitter->nodesNeedUpdate = true;
			emitter->CreateNodeRuntime();
			if (!needRestart)
				continue;

			emitter->SetInputValue(s_loopRemainTimeFactorNameHash, 0, 1.0f);
			SwitchSourceState(emitter, true);
			SwitchSourceState(emitter, false);
		}
	}
}

#endif // SOUNDSCRIPT_EDITOR
