//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - octahedral impostor baker
//////////////////////////////////////////////////////////////////////////////////

#pragma once

class IMaterial;
using IMaterialPtr = CRefPtr<IMaterial>;
class ITexture;
using ITexturePtr = CRefPtr<ITexture>;

// bake parameters, stored in <model>.imp. Groups of ImpostorPaths.cfg have their own, models out of
// the groups use egfman_imp* ConVars
struct ImpostorBakeSettings
{
	float	distance{ 100.0f };		// LOD switch distance
	float	texelsPerMeter{ 8.0f };	// atlas size is frames * model diameter * texelsPerMeter
	int		frames{ 12 };			// frames per atlas side
	int		slices{ 8 };			// horizontal slices of the quad
	bool	hemi{ true };			// only the upper hemisphere
};

// Bakes octahedral impostors (CEqStudioGeom::Impostor) of the models listed in ImpostorPaths.cfg
// or picked in the model browser: atlas textures and material to materialsSRC, <model>.imp next
// to the model. The frames are rendered in one frame and read back in the next one.
// ImpostorPaths.cfg is a list of groups, each has bake settings and model or directory paths.
class CImpostorBaker
{
public:
	void		Shutdown();

	void		DrawWindow(bool& open, const char* currentModel);

	// renders and reads back the queued models, call every frame outside of render passes
	void		Update();
	bool		IsBaking() const { return m_queue.numElem() > 0; }

	// returns true when the baked models need reload
	bool		PopBakeFinished();

	// models or directories (all models in them, recursively), paths relative to the game dir
	void		QueuePaths(ArrayCRef<EqString> paths);

	int			GetGroupCount();
	const char*	GetGroupName(int groupIdx) const;

	// group of the path line or of the closest listed parent directory (inherited), -1 if not listed
	int			GetPathGroup(const EqString& path, bool* inherited = nullptr);

	// moves the path lines to the group, -1 removes them from ImpostorPaths.cfg
	void		SetPathsGroup(ArrayCRef<EqString> paths, int groupIdx);

private:
	struct PathEntry
	{
		EqString		path;		// model or directory, relative to the game dir
		Array<EqString>	models{ PP_SL };
		bool			selected{ false };
	};

	struct Group
	{
		EqString				name;
		ImpostorBakeSettings	settings;
		Array<PathEntry>		paths{ PP_SL };
		bool					bake{ false };	// Bake selected groups
	};

	enum EBakeStep
	{
		BAKE_RENDER = 0,
		BAKE_READBACK,
	};

	void		LoadGroups();
	void		SaveGroups();
	EqString	MakeGroupName(const char* name, int ignoreIdx) const;
	void		GetModelSettings(const EqString& modelPath, ImpostorBakeSettings& settings);

	void		DrawGroups();
	void		DrawSettings();
	void		DrawGroupPaths(Group& group);
	void		DrawGroupPopups();

	bool		PreloadQueue();
	void		PrepareOutputFiles();
	void		FinishSourceControl();
	bool		RenderModel(const EqString& modelPath);
	bool		ReadbackModel(const EqString& modelPath);
	void		RunTexCooker();

	IMaterialPtr	GetBakeMaterial(IMaterial* material);

	Array<Group>				m_groups{ PP_SL };
	int							m_currentGroup{ -1 };
	bool						m_groupsLoaded{ false };
	bool						m_groupsChanged{ false };	// saved when no widget is edited
	int							m_nameGroup{ -1 };			// group of the name popup, -1 adds a new one
	char						m_groupName[64]{ 0 };
	char						m_pathsFilter[128]{ 0 };	// list filter by the path, case insensitive
	Map<int, IMaterialPtr>		m_bakeMaterials{ PP_SL };

	Array<EqString>				m_queue{ PP_SL };
	EBakeStep					m_step{ BAKE_RENDER };
	int							m_loadingModels{ 0 };		// of the queue, rendering waits for them
	int							m_loadingMaterials{ 0 };
	bool						m_sourceControlScope{ false };	// changelist scope of the whole queue
	bool						m_outputsPrepared{ false };		// output files of the queue are checked out
	ImpostorBakeSettings		m_bakeSettings;		// of the model being baked
	int							m_bakeAtlasSize{ 0 };
	maVec4					m_bakeSphere{ 0.0f };	// center, radius
	float					m_bakeShadow{ 1.0f };	// shadow of the model on itself, FluffyShadow of the leaves

	ITexturePtr					m_albedoTarget;
	ITexturePtr					m_normalTarget;
	ITexturePtr					m_depthTarget;

	bool						m_bakeFinished{ false };
	Array<EqString>				m_bakedMaterials{ PP_SL };	// source material names, converted by TexCooker
};

extern CImpostorBaker g_impostorBaker;
