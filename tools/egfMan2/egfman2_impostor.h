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

// bake parameters, stored in <model>.imp, defaults are egfman_imp* ConVars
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

	enum EPathState
	{
		PATH_NOT_LISTED = 0,
		PATH_LISTED,			// the path is a line of ImpostorPaths.cfg
		PATH_IN_LISTED_DIR,		// a parent directory is listed
	};

	EPathState	GetPathState(const EqString& path);

	// appends the paths missing in ImpostorPaths.cfg
	void		AddToPathsFile(ArrayCRef<EqString> paths);

	// removes the lines of the path from ImpostorPaths.cfg
	void		RemoveFromPathsFile(const EqString& path);

private:
	struct PathEntry
	{
		EqString		path;		// model or directory, relative to the game dir
		Array<EqString>	models{ PP_SL };
		bool			selected{ false };
	};

	enum EBakeStep
	{
		BAKE_RENDER = 0,
		BAKE_READBACK,
	};

	void		LoadPaths();
	bool		ReadPathsFile(EqString& content) const;
	bool		WritePathsFile(const EqString& content) const;
	bool		PreloadQueue();
	bool		RenderModel(const EqString& modelPath);
	bool		ReadbackModel(const EqString& modelPath);
	void		RunTexCooker();

	IMaterialPtr	GetBakeMaterial(IMaterial* material);

	Array<PathEntry>			m_paths{ PP_SL };
	Map<int, IMaterialPtr>		m_bakeMaterials{ PP_SL };

	Array<EqString>				m_queue{ PP_SL };
	EBakeStep					m_step{ BAKE_RENDER };
	int							m_loadingModels{ 0 };		// of the queue, rendering waits for them
	int							m_loadingMaterials{ 0 };
	ImpostorBakeSettings		m_bakeSettings;		// of the model being baked
	int							m_bakeAtlasSize{ 0 };
	Vector4D					m_bakeSphere{ 0.0f };	// center, radius

	ITexturePtr					m_albedoTarget;
	ITexturePtr					m_normalTarget;
	ITexturePtr					m_depthTarget;

	bool						m_pathsLoaded{ false };
	bool						m_bakeFinished{ false };
	Array<EqString>				m_bakedMaterials{ PP_SL };	// source material names, converted by TexCooker
};

extern CImpostorBaker g_impostorBaker;
