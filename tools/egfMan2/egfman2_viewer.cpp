//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - model viewer application state
//////////////////////////////////////////////////////////////////////////////////

#include <SDL_keyboard.h>
#include <SDL_messagebox.h>
#include <SDL_mouse.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "core/core_common.h"
#include "core/ICommandLine.h"
#include "core/IFileSystem.h"
#include "core/ConVar.h"
#include "utils/KeyValues.h"
#include "math/Utility.h"
#include "imgui_backend/imgui_scale.h"

#include "sys/sys_host.h"
#include "input/in_keys_ident.h"

#include "studio/StudioCache.h"
#include "egf/ScriptBatch.h"
#include "egfman2_preview.h"
#include "studio/StudioGeom.h"
#include "physics/eqPhysics_World.h"
#include "physics/eqPhysics_Body.h"
#include "physics/PhysicsCollisionGroup.h"

#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/MeshBuilder.h"
#include "render/IDebugOverlay.h"
#include "render/ViewParams.h"

#include "CAnimatedModel.h"
#include "grid.h"
#include "egfman2_filedialog.h"
#include "egfman2_physics.h"
#include "egfman2_impostor.h"

#include "egfman2_viewer.h"

// sizes at the scale 1, see ImGuiScaled
static constexpr const float s_panelMinWidth = 150.0f;
static constexpr const float s_sceneMinWidth = 200.0f;
static constexpr const float s_splitterThickness = 4.0f;
static constexpr const char* s_browserRootDir = "models";

static constexpr ImGuiWindowFlags s_panelFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
	| ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
static constexpr const float s_dragSpring = 10.0f;
static constexpr const float s_dragDamping = 0.5f;
static constexpr const float s_orthoDepth = 500.0f;			// the depth of the orthographic view on both sides of the camera
static constexpr const float s_minCameraDistance = 0.1f;
static constexpr const float s_orthoRayDistance = 10000.0f;

enum EMouseButtonBits
{
	MOUSE_BIT_LEFT		= (1 << 0),
	MOUSE_BIT_RIGHT		= (1 << 1),
	MOUSE_BIT_MIDDLE	= (1 << 2),
};

// View menu, saved to cfg/egfman2.cfg
DECLARE_CVAR(egfman_drawPhysics, "0", "Show physics objects of the model", CV_ARCHIVE);
DECLARE_CVAR(egfman_drawBones, "0", "Show bones of the model", CV_ARCHIVE);
DECLARE_CVAR(egfman_drawAttachments, "0", "Show attachments of the model", CV_ARCHIVE);
DECLARE_CVAR(egfman_drawFloor, "0", "Show ground under the model", CV_ARCHIVE);
DECLARE_CVAR(egfman_drawGrid, "1", "Show grid and axes", CV_ARCHIVE);
DECLARE_CVAR(egfman_wireframe, "0", "Draw the scene in wireframe", CV_ARCHIVE);
DECLARE_CVAR(egfman_drawImpostorSlices, "0", "Show slice quads of the drawn impostor LOD", CV_ARCHIVE);
DECLARE_CVAR(egfman_showBrowser, "1", "Show the model browser", CV_ARCHIVE);
DECLARE_CVAR(egfman_showImpostorBaker, "0", "Show the impostor baker window", CV_ARCHIVE);
DECLARE_CVAR(egfman_browserWidth, "260", "Width of the model browser at the scale 1, changed by dragging its edge", CV_ARCHIVE);
DECLARE_CVAR(egfman_inspectorWidth, "420", "Width of the inspector at the scale 1, changed by dragging its edge", CV_ARCHIVE);

CStaticAutoPtr<CState_EGFViewer> g_stateViewer;

CAnimatedModel			g_viewerModel;
static CPreviewPackageReaderPtr	s_previewPackage;
static CViewParams		s_cameraParams(maVec3(0, 0, -100), vec3_zero, 70);

//-------------------------------------------------------------------------------------------------

static void FlushCache()
{
	g_studioCache->ReleaseCache();
	g_studioCache->PrecacheModel("models/error.egf");
}

static void viewerMenuItemConVar(const char* label, const char* shortcut, ConVar& cvar)
{
	bool value = cvar.GetBool();
	if (ImGui::MenuItem(label, shortcut, &value))
		cvar.SetBool(value);
}

static void viewerToggleConVar(ConVar& cvar)
{
	cvar.SetBool(!cvar.GetBool());
}

// strip at the scene viewport edge, dragging it changes the panel width (dragSign 1 for a panel on the left)
static void viewerPanelSplitter(const char* id, float height, ConVar& widthVar, float width, float dragSign)
{
	ImGui::InvisibleButton(id, ImVec2(ImGuiScaled(s_splitterThickness), height));
	if (ImGui::IsItemActive())
		widthVar.SetFloat((width + ImGui::GetIO().MouseDelta.x * dragSign) / ImGuiScale());

	if (!ImGui::IsItemActive() && !ImGui::IsItemHovered())
		return;

	ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
	const ImU32 splitterColor = ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_SeparatorActive : ImGuiCol_SeparatorHovered);
	ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), splitterColor);
}

static int viewerMouseButtonBit(int button)
{
	if (button == MOU_B1)
		return MOUSE_BIT_LEFT;
	if (button == MOU_B2)
		return MOUSE_BIT_RIGHT;
	if (button == MOU_B3)
		return MOUSE_BIT_MIDDLE;
	return 0;
}

//-------------------------------------------------------------------------------------------------

void CState_EGFViewer::OnEnter(CAppStateBase* from)
{
	PhysicsSceneInit();

	s_previewPackage = CRefPtr_new(CPreviewPackageReader, CPreviewPackageReader::PREVIEW_PREFIX);
	g_fileSystem->AddPackage(IPackFileReaderPtr(s_previewPackage), SP_MOD);
	g_fileSystem->AddPackage(IPackFileReaderPtr(m_script.receivedSources), SP_MOD);

	m_blink.SetSourceCallback([this](const char* fileName) { SourceReceived(fileName); });
	m_blink.Start();

	FogInfo fog;
	fog.enableFog = true;
	fog.fogColor = ColorRGB(0.25f, 0.25f, 0.25f);
	fog.fogDensity = 1.0f;
	fog.fogFar = 14250;
	fog.fogNear = -2750;
	g_matSystem->SetFogInfo(fog);

	g_matSystem->GetConfiguration().editormode = true;
	g_matSystem->GetConfiguration().enableShadows = false;

	g_studioCache->PrecacheModel("models/error.egf");

	const int modelArgIdx = g_cmdLine->Find("-model");
	if (modelArgIdx != -1)
	{
		const EqString modelPath(g_cmdLine->GetArgumentsOf(modelArgIdx));
		LoadModel(modelPath.ToCString());
		SetOptimalCameraDistance();
	}

	InitTransformGizmo();
	RefreshGUI();
}

void CState_EGFViewer::OnLeave(CAppStateBase* to)
{
	// the window is closed, closing can't be cancelled
	if (m_script.HasUnsavedChanges())
	{
		const EqString message(EqString::Format("%s has unsaved changes, do you want to save it?", fnmPathExtractName(m_script.fileName).ToCString()));
		const SDL_MessageBoxButtonData buttons[] = {
			{ SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Yes" },
			{ SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No" },
		};

		SDL_MessageBoxData msgBox{};
		msgBox.flags = SDL_MESSAGEBOX_WARNING;
		msgBox.title = "Unsaved script";
		msgBox.message = message.ToCString();
		msgBox.numbuttons = elementsOf(buttons);
		msgBox.buttons = buttons;

		int buttonId = 0;
		if (SDL_ShowMessageBox(&msgBox, &buttonId) == 0 && buttonId == 1)
			SaveScript();
	}

	CloseShapeEditor();
	m_blink.Stop();
	m_transformGizmo.Cancel();
	m_dragObj = nullptr;
	g_viewerModel.SetModel(nullptr);
	g_fileSystem->RemovePackage(IPackFileReaderPtr(s_previewPackage));
	g_fileSystem->RemovePackage(IPackFileReaderPtr(m_script.receivedSources));
	s_previewPackage = nullptr;
	PhysicsSceneShutdown();
	m_viewport.ReleaseTargets();
	m_impostorWireMaterial = nullptr;
}

//-------------------------------------------------------------------------------------------------

// the drawn impostor once more with its material in wireframe: slice quads over the model, without
// depth test (yellow over the empty atlas texels, red over the covered ones)
void CState_EGFViewer::RenderImpostorSlices(IGPURenderPassRecorder* rendPassRecorder)
{
	const CEqStudioGeom* geom = g_viewerModel.m_model;
	if (!geom || geom->GetImpostorLod() == -1 || g_viewerModel.GetDrawnLod() != geom->GetImpostorLod())
		return;

	IMaterial* impostorMaterial = geom->GetImpostor().material;
	const EqString wireMaterialName = EqString::Format("_impostorWire_%s", impostorMaterial->GetName());
	if (!m_impostorWireMaterial || CString::CompareCaseIns(wireMaterialName, m_impostorWireMaterial->GetName()))
	{
		m_impostorWireMaterial = nullptr;

		// same lookup as the material system: cooked materials, then sources
		const char* materialPaths[] = { g_matSystem->GetMaterialPath(), g_matSystem->GetMaterialSRCPath() };
		KVSection materialKvs;
		for (const char* materialPath : materialPaths)
		{
			const EqString fileName = fnmPathApplyExt(fnmPathCombine(materialPath, impostorMaterial->GetName()), "mat");
			if (KV_LoadFromFile(fileName, SP_DATA | SP_MOD, materialKvs) && materialKvs.KeyCount())
				break;
		}

		if (!materialKvs.KeyCount() || !materialKvs.KeyAt(0).IsSection())
			return;

		KVSection shaderSec;
		materialKvs.KeyAt(0).CopyTo(shaderSec);
		shaderSec.SetName(materialKvs.KeyAt(0).GetName());
		shaderSec.SetKey("Wireframe", true);
		shaderSec.SetKey("ZTest", false);
		shaderSec.SetKey("ZWrite", false);

		m_impostorWireMaterial = g_matSystem->CreateMaterial(wireMaterialName, &shaderSec);
		m_impostorWireMaterial->LoadShaderAndTextures();
	}

	g_matSystem->SetMatrix(MATRIXMODE_WORLD, g_viewerModel.GetWorldMatrix());

	MeshInstanceData instData;
	instData.count = 1;

	CEqStudioGeom::DrawProps drawProps;
	drawProps.lod = geom->GetImpostorLod();

	RenderPassContext passContext(rendPassRecorder, nullptr);
	passContext.beforeMaterialSetup = [this](IMaterial* material) -> IMaterial* {
		return m_impostorWireMaterial;
	};
	geom->Draw(drawProps, instData, passContext);
}

//-------------------------------------------------------------------------------------------------

void CState_EGFViewer::LoadModel(const char* modelPath, bool keepShapeEditor)
{
	if (!keepShapeEditor)
		CloseShapeEditor();
	m_transformGizmo.Cancel();
	m_dragObj = nullptr;
	m_impostorWireMaterial = nullptr;
	FlushCache();

	const int cacheIndex = g_studioCache->PrecacheModel(modelPath);
	if (cacheIndex == STUDIOCACHE_INVALID_IDX)
		ErrorMsg("Can't open %s\n", modelPath);

	g_viewerModel.SetModel(g_studioCache->GetModel(cacheIndex));
}

void CState_EGFViewer::ReloadModel()
{
	CEqStudioGeom* model = g_viewerModel.m_model;
	if (!model)
		return;

	LoadModel(model->GetName());
	RefreshGUI();
}

void CState_EGFViewer::OpenModelDialog()
{
	const EqString modelsPath(g_fileSystem->GetAbsoluteFullPath(SP_MOD, "models"));

	EqString modelPath;
	if (FileDialogOpen(modelPath, "Open EGF model", "Entity Geometry File", "egf", modelsPath))
		LoadModel(modelPath.ToCString());

	SetOptimalCameraDistance();
	RefreshGUI();
}

void CState_EGFViewer::CompileScriptsDialog()
{
	Array<EqString> paths(PP_SL);
	if (!FileDialogOpenMultiple(paths, "Select script files to compile", "Script", "esc,asc", nullptr))
		return;

	// motion packages first, models may use them; the batch is one source control changelist
	Array<EqString> scripts(PP_SL);
	for (const EqString& fileName : paths)
	{
		if (!fnmPathExtractExt(fileName).CompareCaseIns("asc"))
			scripts.append(fileName);
	}
	const int numMotionScripts = scripts.numElem();
	for (const EqString& fileName : paths)
	{
		if (fnmPathExtractExt(fileName).CompareCaseIns("asc"))
			scripts.append(fileName);
	}

	const int numFailed = EGFCompileScripts(scripts, nullptr);
	if (numFailed)
		ErrorMsg("%d of %d scripts failed to compile, see the console", numFailed, scripts.numElem());

	// a single model script shows its model, otherwise the model is reloaded with the new files
	ModelScriptDesc modelScript;
	if (scripts.numElem() == numMotionScripts + 1 && EGFLoadScriptDesc(scripts.back(), modelScript) && modelScript.modelFileName.Length())
	{
		LoadModel(modelScript.modelFileName);
		SetOptimalCameraDistance();
		g_matSystem->PreloadNewMaterials();
		RefreshGUI();
	}
	else
	{
		ReloadModel();
	}
}

void CState_EGFViewer::OpenScriptDialog()
{
	EqString scriptPath;
	if (FileDialogOpen(scriptPath, "Open script", "Script", "esc,asc", nullptr))
		SwitchScript(scriptPath);
}

// a text field of an EqString with a hint shown while it is empty
static bool viewerInputTextHint(const char* label, const char* hint, EqString& value)
{
	char buffer[512];
	strncpy(buffer, value.ToCString(), sizeof(buffer) - 1);
	buffer[sizeof(buffer) - 1] = 0;
	if (!ImGui::InputTextWithHint(label, hint, buffer, sizeof(buffer)))
		return false;

	value = buffer;
	return true;
}

void CState_EGFViewer::NewScriptDialog()
{
	m_newScript = NewScriptState{};
	m_newScript.ask = true;

	// a motion script is usually made for the model of the open model script
	if (m_script.IsOpen() && !m_script.IsMotion() && m_script.model.modelFileName.Length())
		m_newScript.model = m_script.model.modelFileName;
}

void CState_EGFViewer::DrawNewScriptPopup()
{
	static constexpr const char* popupName = "New script##newScript";
	if (m_newScript.ask)
	{
		ImGui::OpenPopup(popupName);
		m_newScript.ask = false;
	}

	if (!ImGui::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	NewScriptState& state = m_newScript;
	const char* ext = state.motion ? "asc" : "esc";

	if (ImGui::RadioButton("Model script (.esc)", !state.motion))
	{
		state.motion = false;
		state.base.Clear();
	}
	ImGui::SetItemTooltip("Compiles the source models into an .egf model (egfCa)");
	ImGui::SameLine();
	if (ImGui::RadioButton("Motion script (.asc)", state.motion))
	{
		state.motion = true;
		state.base.Clear();
	}
	ImGui::SetItemTooltip("Compiles the animations and sequences of a model into an .mop motion package (animCa)");

	ImGui::Separator();

	// a base script is in the directory of the script (EGFScriptChain): the new script is saved next to it
	ImGui::Text("Base script: %s", state.base.Length() ? fnmPathExtractName(state.base).ToCString() : "None");
	ImGui::SameLine();
	if (ImGui::Button("..."))
	{
		EqString basePath;
		const EqString baseDir(m_script.IsOpen() ? EqString(fnmPathStripName(m_script.fileName)) : EqString());
		if (FileDialogOpen(basePath, "Base script", "Script", ext, baseDir.ToCString()))
			state.base = basePath;
	}
	ImGui::SetItemTooltip("The new script adds to the base script and changes it, it is saved in the directory of the base script");
	ImGui::SameLine();
	if (ImGui::Button("None"))
		state.base.Clear();

	const float fieldWidth = ImGui::GetFontSize() * 24.0f;
	if (state.motion)
	{
		ImGui::SetNextItemWidth(fieldWidth);
		viewerInputTextHint("Model", "models/characters/ped01.egf", state.model);
		ImGui::SetItemTooltip("The .egf model the animations are made for: its skeleton is used");

		ImGui::SetNextItemWidth(fieldWidth);
		const EqString defaultPackage(state.model.Length() ? EqString(fnmPathApplyExt(state.model, "mop")) : EqString());
		viewerInputTextHint("Package", defaultPackage.Length() ? defaultPackage.ToCString() : "models/characters/ped01.mop", state.package);
		ImGui::SetItemTooltip("The .mop motion package the script writes, empty: the model path with .mop");

		const bool canAddPackage = m_script.IsOpen() && !m_script.IsMotion();
		ImGui::BeginDisabled(!canAddPackage);
		bool addPackage = canAddPackage && state.addPackage;
		if (ImGui::Checkbox("Add to the motion packages of the open model script", &addPackage))
			state.addPackage = addPackage;
		ImGui::EndDisabled();
	}
	else
	{
		ImGui::SetNextItemWidth(fieldWidth);
		viewerInputTextHint("Model file", "models/vehicles/vette.egf", state.model);
		ImGui::SetItemTooltip("The .egf model the script writes, empty: a base script that writes nothing by itself");
	}

	bool created = false;
	if (ImGui::Button("Create..."))
		created = CreateNewScript();
	ImGui::SetItemTooltip("Asks for the file of the new script");

	ImGui::SameLine();
	if (ImGui::Button("Cancel"))
		ImGui::CloseCurrentPopup();

	if (created)
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();

	if (created)
		SwitchScript(EqString(state.fileName));
}

bool CState_EGFViewer::CreateNewScript()
{
	NewScriptState& state = m_newScript;
	const char* ext = state.motion ? "asc" : "esc";

	EqString defaultDir;
	if (state.base.Length())
		defaultDir = fnmPathStripName(state.base);
	else if (m_script.IsOpen())
		defaultDir = fnmPathStripName(m_script.fileName);

	EqString defaultName;
	if (state.model.Length())
		defaultName = EqString(fnmPathExtractName(fnmPathApplyExt(state.model, ext)));

	EqString scriptPath;
	if (!FileDialogSave(scriptPath, "New script", state.motion ? "Motion script" : "Model script", ext, defaultDir.ToCString(), defaultName.Length() ? defaultName.ToCString() : nullptr))
		return false;

	if (fnmPathExtractExt(scriptPath).CompareCaseIns(ext))
		scriptPath = fnmPathApplyExt(scriptPath, ext);

	if (state.base.Length() && fnmPathStripName(state.base).CompareCaseIns(fnmPathStripName(scriptPath)))
	{
		ErrorMsg("The script must be in the directory of its base script %s", state.base.ToCString());
		return false;
	}
	if (!state.base.CompareCaseIns(scriptPath))
	{
		ErrorMsg("A script can't be its own base");
		return false;
	}

	KVSection section;
	if (state.base.Length())
		section.SetKey("base", EqString(fnmPathExtractName(state.base)));

	EqString package;
	if (state.motion)
	{
		package = state.package.Length() ? state.package : EqString(fnmPathApplyExt(state.model, "mop"));
		if (package.Length())
			section.SetKey("Package", package);
		if (state.model.Length())
			section.SetKey("Model", state.model);
	}
	else if (state.model.Length())
		section.SetKey("modelfilename", state.model);

	IFileStreamPtr file = g_fileSystem->Open(scriptPath, FS_OPEN_WRITE, SP_ROOT);
	if (!file)
	{
		ErrorMsg("Can't write %s", scriptPath.ToCString());
		return false;
	}
	KeyValues::WriteText(file, section);
	file = nullptr;

	// the model loads the package by its name next to the model file
	if (state.motion && state.addPackage && package.Length() && m_script.IsOpen() && !m_script.IsMotion())
	{
		const EqString packageName(fnmPathExtractName(fnmPathStripExt(package)));
		if (!EGFManHasName(m_script.model.motionPackages, packageName))
		{
			m_script.model.motionPackages.append(packageName);
			ScriptEdited();
		}
	}

	state.fileName = scriptPath;
	return true;
}

void CState_EGFViewer::SwitchScript(const char* scriptFileName)
{
	if (m_script.HasUnsavedChanges())
	{
		m_switchScriptTo = scriptFileName ? scriptFileName : "";
		m_switchScriptAsk = true;
		return;
	}

	if (scriptFileName && *scriptFileName)
		OpenScript(scriptFileName);
	else
		CloseScript();
}

void CState_EGFViewer::DrawSwitchScriptPopup()
{
	static constexpr const char* popupName = "Unsaved script##switchScript";
	if (m_switchScriptAsk)
	{
		ImGui::OpenPopup(popupName);
		m_switchScriptAsk = false;
	}

	if (!ImGui::BeginPopupModal(popupName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	ImGui::Text("%s has unsaved changes", fnmPathExtractName(m_script.fileName).ToCString());

	bool switchScript = false;
	if (ImGui::Button("Save"))
	{
		SaveScript();
		switchScript = !m_script.HasUnsavedChanges();
		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();
	if (ImGui::Button("Discard"))
	{
		m_script.Discard();
		switchScript = true;
		ImGui::CloseCurrentPopup();
	}

	ImGui::SameLine();
	if (ImGui::Button("Cancel"))
		ImGui::CloseCurrentPopup();

	ImGui::EndPopup();

	if (switchScript)
		SwitchScript(EqString(m_switchScriptTo));
}

void CState_EGFViewer::OpenScript(const char* scriptFileName)
{
	CloseShapeEditor();
	if (!m_script.Load(scriptFileName))
	{
		ErrorMsg("Can't open script %s, see the console", scriptFileName);
		return;
	}

	m_selectScriptTab = true;
	m_selectMotionTab = false;
	m_autoPreviewTimer = -1.0f;
	m_gizmoGlobalOffset = false;
	g_viewerModel.m_skinIdx = 0;
	s_previewPackage->Clear();
	m_blink.ScriptChanged();

	if (m_script.IsBase())
		return;

	// the outputs of a motion script are not needed to show its model
	if (m_script.IsMotion() || g_fileSystem->FileExist(m_script.GetModelFileName(), SP_MOD))
		ShowScriptModel(false);
	else
		PreviewScript();

	SetOptimalCameraDistance();
}

void CState_EGFViewer::PreviewScript(bool showErrors)
{
	m_autoPreviewTimer = -1.0f;
	if (!m_script.IsOpen())
		return;

	if (m_script.IsBase())
	{
		MsgWarning("'%s' is a base script, it is compiled through the scripts based on it\n", m_script.fileName.ToCString());
		return;
	}

	// the Script tab shows the errors at their places
	Array<EGFScriptOutputFile> outputFiles(PP_SL);
	if (!m_script.Compile(outputFiles))
	{
		MsgError("%s failed to compile\n", m_script.fileName.ToCString());
		if (showErrors)
			m_selectScriptTab = true;
		return;
	}

	s_previewPackage->SetFiles(outputFiles);
	ShowScriptModel(true);
}

void CState_EGFViewer::CompileScriptToDisk()
{
	if (!m_script.IsOpen() || m_script.IsBase())
		return;

	if (m_script.HasUnsavedChanges())
	{
		ErrorMsg("%s has unsaved changes, save it before compiling to disk", m_script.fileName.ToCString());
		return;
	}

	if (EGFCompileScripts(ArrayCRef(&m_script.fileName, 1), nullptr))
	{
		ErrorMsg("%s failed to compile, see the console", m_script.fileName.ToCString());
		return;
	}

	s_previewPackage->Clear();
	ShowScriptModel(false);
}

void CState_EGFViewer::CloseScript()
{
	m_gizmoGlobalOffset = false;
	if (IsShapeInScript())
		CloseShapeEditor();
	m_script.Close();
	s_previewPackage->Clear();
	m_blink.ScriptChanged();
}

void CState_EGFViewer::SourceReceived(const char* fileName)
{
	// a base script keeps the file too, it is not compiled by itself
	if (!m_script.IsBase())
		PreviewScript(false);
}

// the model of the script, from the preview package or from the game files
void CState_EGFViewer::ShowScriptModel(bool preview)
{
	// the shown skin, the selected transform, the played sequences and the pose controller values
	// stay when the script model is shown again, they are found by name
	const int skinIdx = g_viewerModel.m_skinIdx;
	const int bodyGroupFlags = g_viewerModel.m_bodyGroupFlags;
	const EqString selectedTransform = GetSelectedTransformName();

	struct TimerState
	{
		EqString			sequenceName;
		AnimSequenceTimer	timer;
		MotionTimer			motion;
		bool				playing{ false };
	};
	TimerState timerStates[MAX_SEQUENCE_TIMERS];
	for (int slot = 0; slot < MAX_SEQUENCE_TIMERS; ++slot)
	{
		TimerState& state = timerStates[slot];
		state.motion = m_motionTimers[slot];
		if (!m_motionItems.inRange(state.motion.selection))
			continue;
		state.sequenceName = m_motionItems[state.motion.selection].name;
		state.timer = g_viewerModel.GetSequenceTimer(slot);
		state.playing = g_viewerModel.IsSequencePlaying(slot);
	}

	ArrayCRef<AnimPoseController> poseControllers = g_viewerModel.GetPoseControllers();
	struct PoseValue
	{
		EqString	name;
		float		value;
	};
	Array<PoseValue> poseValues(PP_SL);
	for (const AnimPoseController& poseController : poseControllers)
		poseValues.append(PoseValue{ poseController.desc->name, poseController.value });

	const EqString& modelPath = m_script.GetModelFileName();
	LoadModel(preview ? CPreviewPackageReader::GetPreviewPath(modelPath) : modelPath, IsShapeInScript());
	g_matSystem->PreloadNewMaterials();
	RefreshGUI();
	g_viewerModel.m_skinIdx = skinIdx;

	// the shapes are made from the shown body groups
	if (m_shapeEditor.IsOpen())
		g_viewerModel.m_bodyGroupFlags = bodyGroupFlags;
	if (!g_viewerModel.m_model)
		return;

	if (selectedTransform.Length())
		g_viewerModel.m_selectedAttachment = Studio_FindTransformId(&g_viewerModel.m_model->GetStudioHdr(), selectedTransform);

	for (const PoseValue& poseValue : poseValues)
	{
		const int poseControllerIdx = g_viewerModel.FindPoseController(poseValue.name);
		if (poseControllerIdx != -1)
			g_viewerModel.SetPoseControllerValue(poseControllerIdx, poseValue.value);
	}

	for (int slot = 0; slot < MAX_SEQUENCE_TIMERS; ++slot)
	{
		const TimerState& state = timerStates[slot];
		MotionTimer& motionTimer = m_motionTimers[slot];
		motionTimer.weight = state.motion.weight;
		motionTimer.selection = state.sequenceName.Length() ? arrayFindIndexF(m_motionItems, [&](const MotionItem& item) { return item.name == state.sequenceName; }) : -1;
		if (motionTimer.selection == -1)
			continue;

		OnSequenceSelected(slot);
		CString::PrintF(motionTimer.framerate, sizeof(motionTimer.framerate), "%s", state.motion.framerate);
		g_viewerModel.SetSequenceTime(state.timer.seqTime, slot);
		g_viewerModel.SetPlaybackSpeedScale(state.timer.playbackSpeedScale, slot);
		if (!state.playing)
			g_viewerModel.StopSequence(slot);
	}
}

void CState_EGFViewer::SaveScript()
{
	if (m_shapeModified)
		SavePhysShape();

	if (!m_script.IsOpen())
		return;

	if (!m_script.Save())
		ErrorMsg("Can't save script %s, see the console", m_script.fileName.ToCString());

	// the received files are saved
	m_blink.ScriptChanged();
}

//-------------------------------------------------------------------------------------------------

void CState_EGFViewer::ResetView()
{
	SetCameraView(CAMERA_VIEW_PERSPECTIVE);
	m_cameraTarget = vec3_zero;
	SetOptimalCameraDistance();
}

void CState_EGFViewer::SetOptimalCameraDistance()
{
	if (!g_viewerModel.m_model)
		return;

	const maBox& bbox = g_viewerModel.m_model->GetBoundingBox();
	m_cameraDistance = maLength(bbox.GetSize()) * 2.0f;
}

void CState_EGFViewer::RefreshGUI()
{
	m_motionItems.clear();
	for (MotionTimer& motionTimer : m_motionTimers)
		motionTimer = MotionTimer{};
	m_selectedMeshGroup = -1;
	m_selectedMesh = -1;
	g_viewerModel.m_bodyGroupFlags = 0xFFFFFFFF;
	g_viewerModel.m_skinIdx = 0;
	g_viewerModel.m_selectedPhysObject = -1;
	g_viewerModel.m_selectedBone = -1;
	g_viewerModel.m_selectedAttachment = -1;

	if (!g_viewerModel.m_model)
		return;

	if (m_animMode == 0)
	{
		for (const AnimSequence* seq : g_viewerModel.m_sequencesList)
		{
			MotionItem& item = m_motionItems.append();
			item.name = EqString::Format("%s.%s", seq->motionData->name, seq->desc->name);
			item.sequenceId = g_viewerModel.FindSequence(item.name);
		}
	}
	// TODO: animation mode is not supported yet
}

void CState_EGFViewer::OnSequenceSelected(int slot)
{
	MotionTimer& motionTimer = m_motionTimers[slot];
	if (motionTimer.selection == -1)
	{
		// the timer plays nothing
		g_viewerModel.SetSequence(-1, slot);
		g_viewerModel.StopSequence(slot);
		return;
	}

	g_viewerModel.SetSequence(m_motionItems[motionTimer.selection].sequenceId, slot);
	g_viewerModel.ResetSequenceTime(slot);
	g_viewerModel.PlaySequence(slot);
	g_viewerModel.SetSequenceBlending(motionTimer.weight, slot);

	const AnimSequence* seq = g_viewerModel.m_sequencesList[motionTimer.selection];
	CString::PrintF(motionTimer.framerate, sizeof(motionTimer.framerate), "%g", seq->desc->framerate);

	motionTimer.frame = 0;
	motionTimer.frameMax = g_viewerModel.GetCurrentAnimationDurationInFrames(slot) - 1;
	g_viewerModel.SetPlaybackSpeedScale(1.0f, slot);
}

//-------------------------------------------------------------------------------------------------

void CState_EGFViewer::ShowFPS(float frameTime)
{
	static float s_accTime = 0.1f;
	static int s_fps = 0;
	static int s_numFrames = 0;

	if (s_accTime > 0.1f)
	{
		s_fps = static_cast<int>(s_numFrames / s_accTime + 0.5f);
		s_numFrames = 0;
		s_accTime = 0;
	}

	s_accTime += frameTime;
	s_numFrames++;

	ColorRGBA col(1, 0, 0, 1);
	if (s_fps > 25)
	{
		col = ColorRGBA(1, 1, 0, 1);
		if (s_fps > 45)
			col = ColorRGBA(0, 1, 0, 1);
	}

	debugoverlay->Text(col, "FPS: %d (%g s)", s_fps, frameTime);
}

void CState_EGFViewer::RenderFloor(IGPURenderPassRecorder* rendPassRecorder)
{
	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh());
	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(g_matSystem->GetDefaultMaterial());

	MatSysDefaultRenderPass defaultRenderPass;
	defaultRenderPass.blendMode = SHADER_BLEND_TRANSLUCENT;
	defaultRenderPass.cullMode = CULL_FRONT;
	defaultRenderPass.drawColor = maColor(1.0f, 1.0f, 0.0f, 0.15f);

	meshBuilder.Begin(PRIM_TRIANGLE_STRIP);
	meshBuilder.TexturedQuad3(
		maVec3(-64, 0, -64),
		maVec3(64, 0, -64),
		maVec3(-64, 0, 64),
		maVec3(64, 0, 64),
		vec2_zero, vec2_zero, vec2_zero, vec2_zero);

	if (meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(rendPassRecorder, &defaultRenderPass));
}

// as the editors rotate the points around a pivot with the gizmo rotation
static maVec3 viewerRotateVector(const maVec3& vec, const maMat3& rotation)
{
	return maTranspose(maMat4(rotation) * maTranslate(vec)).getTranslationComponent();
}

EqString CState_EGFViewer::GetSelectedTransformName() const
{
	const int transformIdx = g_viewerModel.m_selectedAttachment;
	if (!g_viewerModel.m_model || transformIdx < 0 || transformIdx >= g_viewerModel.m_model->GetStudioHdr().numTransforms)
		return EqString::EmptyStr;
	return g_viewerModel.GetTransform(transformIdx).name;
}

void CState_EGFViewer::SetScriptGizmo(const EGFManScriptGizmo& gizmo)
{
	m_transformGizmo.Cancel();
	m_gizmoGlobalOffset = gizmo.globalOffset;
	if (m_transformGizmo.GetMode() != gizmo.mode)
		m_transformGizmo.SetMode(gizmo.mode);
	g_viewerModel.m_selectedAttachment = -1;
	if (gizmo.attachment.Length() && IsScriptModelShown())
		g_viewerModel.m_selectedAttachment = Studio_FindTransformId(&g_viewerModel.m_model->GetStudioHdr(), gizmo.attachment);
}

bool CState_EGFViewer::IsScriptModelShown() const
{
	if (!m_script.IsOpen() || m_script.IsMotion() || !g_viewerModel.m_model)
		return false;

	EqString gamePath(m_script.GetModelFileName());
	EqString previewPath(CPreviewPackageReader::GetPreviewPath(gamePath));
	fnmPathFixSeparators(gamePath);
	fnmPathFixSeparators(previewPath);

	const char* shownPath = g_viewerModel.m_model->GetName();
	return !gamePath.CompareCaseIns(shownPath) || !previewPath.CompareCaseIns(shownPath);
}

void CState_EGFViewer::InitTransformGizmo()
{
	m_transformGizmo.SetDragHandlers([this](int axes) {
		if (!UpdateTransformGizmo())
			return false;
		if (m_gizmoGlobalOffset)
			m_gizmoOffsetStart = m_script.model.globalOffset;
		else
			m_gizmoDragStart = g_viewerModel.GetLocalStudioTransformMatrix(g_viewerModel.m_selectedAttachment);
		return true;
	}, [this](const maVec3& movement) {
		if (m_gizmoGlobalOffset)
		{
			m_script.model.globalOffset += movement;
			return;
		}
		maMat4 transform = g_viewerModel.GetLocalStudioTransformMatrix(g_viewerModel.m_selectedAttachment);
		transform.rows[3] += maVec4(movement, 0.0f);
		g_viewerModel.SetModelSpaceTransform(g_viewerModel.m_selectedAttachment, transform);
	}, [this](const maMat3& rotation) {
		if (m_gizmoGlobalOffset)
			return;
		maMat4 transform = m_gizmoDragStart;
		for (int i = 0; i < 3; ++i)
			transform.rows[i] = maVec4(viewerRotateVector(m_gizmoDragStart.rows[i].xyz(), rotation), 0.0f);
		g_viewerModel.SetModelSpaceTransform(g_viewerModel.m_selectedAttachment, transform);
	}, [this](bool cancel) {
		// global_offset is moved in the script, the model moves after the preview
		if (m_gizmoGlobalOffset)
		{
			if (cancel)
				m_script.model.globalOffset = m_gizmoOffsetStart;
			else if (m_script.model.globalOffset != m_gizmoOffsetStart)
				ScriptEdited();
			return;
		}

		const int transformIdx = g_viewerModel.m_selectedAttachment;
		if (cancel)
		{
			g_viewerModel.SetModelSpaceTransform(transformIdx, m_gizmoDragStart);
			return;
		}

		// the attachment of the open model script is set from the moved transform of its model
		if (!IsScriptModelShown())
			return;

		const int attachmentIdx = m_script.model.FindAttachment(g_viewerModel.GetTransform(transformIdx).name);
		if (attachmentIdx == -1)
			return;

		m_script.model.SetAttachmentTransform(attachmentIdx, g_viewerModel.GetTransform(transformIdx).transform);
		ScriptEdited();
	});
}

bool CState_EGFViewer::UpdateTransformGizmo()
{
	// global_offset of the open script, moved on its shown model
	if (m_gizmoGlobalOffset)
	{
		if (!IsScriptModelShown() || g_viewerModel.IsPhysicsEnabled())
		{
			m_transformGizmo.Cancel();
			return false;
		}

		if (!m_transformGizmo.IsDragging())
		{
			if (m_transformGizmo.GetMode() != EGizmoMode::TRANSLATE)
				m_transformGizmo.SetMode(EGizmoMode::TRANSLATE);
			m_transformGizmo.SetProps(identity3, m_script.model.globalOffset);
		}
		return true;
	}

	const int transformIdx = g_viewerModel.m_selectedAttachment;
	if (!g_viewerModel.m_model || g_viewerModel.IsPhysicsEnabled() || transformIdx < 0 || transformIdx >= g_viewerModel.m_model->GetStudioHdr().numTransforms)
	{
		m_transformGizmo.Cancel();
		return false;
	}

	// the dragged gizmo follows the mouse itself
	if (!m_transformGizmo.IsDragging())
	{
		const maMat4 transform = g_viewerModel.GetLocalStudioTransformMatrix(transformIdx);
		m_transformGizmo.SetProps(maMat3(maNormalize(transform.rows[0].xyz()), maNormalize(transform.rows[1].xyz()), maNormalize(transform.rows[2].xyz())), transform.rows[3].xyz());
	}
	return true;
}

bool CState_EGFViewer::Update(float fDt)
{
	m_blink.Update();

	// sets its own matrices, before the view ones
	g_impostorBaker.Update();
	if (g_impostorBaker.PopBakeFinished())
	{
		ReloadModel();
		m_browserDirs.clear();	// impostor marks
	}

	// the script edits are previewed once they stop for a while, a failed compile goes to the console
	if (m_autoPreviewTimer >= 0.0f)
	{
		m_autoPreviewTimer -= fDt;
		if (m_autoPreviewTimer < 0.0f)
			PreviewScript(false);
	}

	const maIntVec2 screenSize = m_viewport.GetSize();

	maVec3 forward, right;
	maAngleVectors(m_cameraRotation, forward, right);

	s_cameraParams.SetAngles(m_cameraRotation);
	s_cameraParams.SetOrigin(m_cameraTarget - forward * m_cameraDistance);

	ShowFPS(fDt);

	FogInfo fog;
	g_matSystem->GetFogInfo(fog);
	fog.viewPos = s_cameraParams.GetOrigin();
	g_matSystem->SetFogInfo(fog);

	if (m_cameraOrtho)
	{
		// as big as the perspective view shows the target
		const float halfHeight = maTan(maDeg2Rad(s_cameraParams.GetFOV()) * 0.5f) * m_cameraDistance;
		const float halfWidth = halfHeight * screenSize.x / screenSize.y;
		m_projMat = maOrthoMatrixR(-halfWidth, halfWidth, -halfHeight, halfHeight, -s_orthoDepth, s_orthoDepth);
	}
	else
		m_projMat = maPerspectiveMatrixY(maDeg2Rad(s_cameraParams.GetFOV()), screenSize.x, screenSize.y, 0.25f, 2500.0f);

	m_viewMat = maRotateZXY4(maDeg2Rad(-s_cameraParams.GetAngles().x), maDeg2Rad(-s_cameraParams.GetAngles().y), maDeg2Rad(-s_cameraParams.GetAngles().z));
	m_viewMat.translate(-s_cameraParams.GetOrigin());

	g_matSystem->SetMatrix(MATRIXMODE_PROJECTION, m_projMat);
	g_matSystem->SetMatrix(MATRIXMODE_VIEW, m_viewMat);
	g_matSystem->SetMatrix(MATRIXMODE_WORLD, identity4);
	debugoverlay->SetMatrices(m_projMat, m_viewMat);

	if (g_viewerModel.IsPhysicsEnabled() && m_dragObj)
	{
		const maVec3 worldDragPoint = maTransformPoint(m_dragObjLocalPoint, m_dragObj->GetTransform());

		// spring with damping towards the target point
		const maVec3 targetVelocity = (m_dragTargetPoint - worldDragPoint) * s_dragSpring;
		const maVec3 velocityDelta = targetVelocity - m_dragObj->GetVelocityAtWorldPoint(worldDragPoint);

		DbgSphere().Position(worldDragPoint).Fill(true).Radius(0.05f);
		DbgLine().Start(worldDragPoint).End(m_dragTargetPoint);

		// the end of a long body is much lighter than the whole body, as it also turns
		m_dragObj->Wake();
		const float invDragMass = m_dragObj->ComputeImpulseDenominator(m_dragObj->GetPosition() - worldDragPoint, maNormalize(velocityDelta));
		if (invDragMass > 0.0f)
			m_dragObj->ApplyWorldImpulse(worldDragPoint, velocityDelta * s_dragDamping / invDragMass);
	}

	g_viewerModel.Update(fDt, PhysicsGetSimulatedTime(fDt * m_simTimescale));
	PhysicsSimulate(fDt * m_simTimescale);

	for (int slot = 0; slot < MAX_SEQUENCE_TIMERS; ++slot)
	{
		MotionTimer& motionTimer = m_motionTimers[slot];
		if (motionTimer.selection == -1)
			continue;

		const AnimSequence* seq = g_viewerModel.m_sequencesList[motionTimer.selection];
		if (!seq->timecontroller && !g_viewerModel.IsSequencePlaying(slot))
			continue;

		const float setFrameRate = atoi(motionTimer.framerate);
		if (setFrameRate > 0)
			g_viewerModel.SetPlaybackSpeedScale(setFrameRate / seq->desc->framerate, slot);

		motionTimer.frame = g_viewerModel.GetCurrentAnimationFrame(slot);
	}

	if (m_shapeEditor.PopEdited())
		ShapeEdited();

	// the edited shape is drawn instead of the compiled ones
	int renderFlags = 0;
	if (egfman_drawPhysics.GetBool() && !m_shapeEditor.IsOpen())
		renderFlags |= RFLAG_PHYSICS;
	if (egfman_drawBones.GetBool())
		renderFlags |= RFLAG_BONES;
	if (egfman_drawAttachments.GetBool())
		renderFlags |= RFLAG_ATTACHMENTS;

	// host resets wireframe mode from r_wireframe every frame
	if (egfman_wireframe.GetBool())
		g_matSystem->GetConfiguration().wireframeMode = true;

	IGPURenderPassRecorderPtr modelDrawRenderPass = g_renderAPI->BeginRenderPass(
		Builder<RenderPassDesc>()
		.ColorTarget(m_viewport.GetColorTarget(), true, ColorRGBA(0.5f, 0.5f, 0.5f, 1.0f))
		.DepthStencilTarget(m_viewport.GetDepthTarget())
		.DepthClear()
		.End()
	);

	g_viewerModel.Render(renderFlags, m_cameraDistance, m_lod, m_lodOverride, fDt, modelDrawRenderPass);
	if (egfman_drawImpostorSlices.GetBool())
		RenderImpostorSlices(modelDrawRenderPass);
	RenderOverlays(modelDrawRenderPass);

	if (m_shapeEditor.IsOpen())
	{
		Array<maVec3> modelTriangles(PP_SL);
		GetModelTriangles(modelTriangles);
		g_matSystem->SetMatrix(MATRIXMODE_WORLD, g_viewerModel.GetWorldMatrix());
		m_shapeEditor.Render(modelDrawRenderPass, modelTriangles, GetShapeView());
	}

	g_matSystem->SetMatrix(MATRIXMODE_WORLD, identity4);

	// floor 1x1 meters
	if (egfman_drawFloor.GetBool())
		RenderFloor(modelDrawRenderPass);

	if (egfman_drawGrid.GetBool())
	{
		DrawGrid(1.0f, 8, vec3_zero, ColorRGBA(1.0f, 1.0f, 1.0f, 0.25f), true, modelDrawRenderPass);
		DbgLine().Start(vec3_zero).End(vec3_right).Color(maColor(1.0f, 0.0f, 0.0f));
		DbgLine().Start(vec3_zero).End(vec3_up).Color(maColor(0.0f, 1.0f, 0.0f));
		DbgLine().Start(vec3_zero).End(vec3_forward).Color(maColor(0.0f, 0.0f, 1.0f));
	}

	// over everything, the gizmo has no depth test
	if (m_shapeEditor.IsOpen())
	{
		if (!g_viewerModel.IsPhysicsEnabled())
			m_shapeEditor.DrawGizmo(modelDrawRenderPass, GetShapeView(), GetGizmoDistance(m_shapeEditor.GetGizmoPosition()));
	}
	else if (UpdateTransformGizmo())
		m_transformGizmo.Draw(GetGizmoDistance(m_transformGizmo.m_transform.t), modelDrawRenderPass);

	g_matSystem->QueueCommandBuffer(modelDrawRenderPass->End());

	return true;
}

//-------------------------------------------------------------------------------------------------

void CState_EGFViewer::GetMouseCursorProperties(bool& visible, bool& centered)
{
	visible = true;
	centered = false;
}

void CState_EGFViewer::HandleKeyPress(int key, bool down)
{
	if (!down)
		return;

	const bool ctrlDown = (SDL_GetModState() & KMOD_CTRL) != 0;
	const bool shiftDown = (SDL_GetModState() & KMOD_SHIFT) != 0;
	if (m_shapeEditor.IsOpen() && !g_viewerModel.IsPhysicsEnabled() && m_shapeEditor.HandleKey(key, ctrlDown, shiftDown))
		return;

	if (key == KEY_ESCAPE)
	{
		m_transformGizmo.Cancel();
		return;
	}

	if (ctrlDown)
	{
		if (key == KEY_O)
			OpenModelDialog();
		else if (key == KEY_S)
			SaveScript();
		return;
	}

	if (key == KEY_F5)
		PreviewScript();
	else if (key == KEY_R)
		ResetView();
	else if (key == KEY_P)
		viewerToggleConVar(egfman_drawPhysics);
	else if (key == KEY_B)
		viewerToggleConVar(egfman_drawBones);
	else if (key == KEY_W)
		viewerToggleConVar(egfman_wireframe);
}

void CState_EGFViewer::HandleMouseClick(int x, int y, int buttons, bool down)
{
	const int buttonBit = viewerMouseButtonBit(buttons);
	if (down)
		m_mouseButtons |= buttonBit;
	else
		m_mouseButtons &= ~buttonBit;

	const EGizmoMouseEvent gizmoEvent = buttonBit != MOUSE_BIT_LEFT ? GIZMO_MOUSE_MOVE : (down ? GIZMO_MOUSE_DOWN : GIZMO_MOUSE_UP);
	ProcessMouse(x, y, vec2_zero, gizmoEvent);
}

void CState_EGFViewer::HandleMouseMove(int x, int y, float deltaX, float deltaY)
{
	// warping cursor produces motion event with a jump to the opposite edge
	if (m_cursorWrapPending && x == m_cursorWrapPos.x && y == m_cursorWrapPos.y)
	{
		m_cursorWrapPending = false;
		return;
	}

	// host gives deltas as -0.05 * (dx, -dy) * m_sensitivity, convert them back to pixels
	ProcessMouse(x, y, maVec2(deltaX, -deltaY) * -20.0f, GIZMO_MOUSE_MOVE);
}

void CState_EGFViewer::HandleMouseWheel(int x, int y, int scroll)
{
	m_cameraDistance = maMax(m_cameraDistance * powf(0.9f, scroll), s_minCameraDistance);
}

void CState_EGFViewer::WrapCursor(int x, int y)
{
	// remaining motion events before the warp one still have old positions
	if (m_cursorWrapPending)
		return;

	const maIntVec2 screenSize = m_viewport.GetSize();
	maIntVec2 wrapPos(x, y);

	if (x <= 0)
		wrapPos.x = screenSize.x - 2;
	else if (x >= screenSize.x - 1)
		wrapPos.x = 1;

	if (y <= 0)
		wrapPos.y = screenSize.y - 2;
	else if (y >= screenSize.y - 1)
		wrapPos.y = 1;

	if (wrapPos.x == x && wrapPos.y == y)
		return;

	m_cursorWrapPos = wrapPos;
	m_cursorWrapPending = true;
	g_pHost->SetCursorPosition(wrapPos.x, wrapPos.y);
}

void CState_EGFViewer::GetMouseRay(int x, int y, maVec3& rayStart, maVec3& rayDir) const
{
	const maVec2 screenSize(m_viewport.GetSize());
	const maVec3 origin = s_cameraParams.GetOrigin();
	if (!m_cameraOrtho)
	{
		maScreenToDirection(maVec2(screenSize.x - x, y), screenSize, origin, m_projMat, m_viewMat, false, rayStart, rayDir);
		return;
	}

	// the screen is a parallel projection, linear along the camera axes
	maVec3 forward, right, up;
	maAngleVectors(m_cameraRotation, forward, right, up);

	const maMat4 viewProj = m_projMat * m_viewMat;
	maVec2 screenTarget, screenRight, screenUp;
	maPointToScreen(m_cameraTarget, screenTarget, viewProj, screenSize);
	maPointToScreen(m_cameraTarget + right, screenRight, viewProj, screenSize);
	maPointToScreen(m_cameraTarget + up, screenUp, viewProj, screenSize);

	// the gizmo drags in the plane across the line to the ray start, it is across the view from far away
	const maVec2 offset = maVec2(x, y) - screenTarget;
	rayStart = m_cameraTarget + right * (offset.x / (screenRight.x - screenTarget.x)) + up * (offset.y / (screenUp.y - screenTarget.y)) - forward * s_orthoRayDistance;
	rayDir = forward;
}

float CState_EGFViewer::GetGizmoDistance(const maVec3& position) const
{
	return m_cameraOrtho ? m_cameraDistance : maDistance(position, s_cameraParams.GetOrigin());
}

EGFManShapeView CState_EGFViewer::GetShapeView() const
{
	EGFManShapeView view;
	view.viewProj = m_projMat * m_viewMat;
	view.size = maVec2(m_viewport.GetSize());
	view.ortho = m_cameraOrtho;
	view.origin = s_cameraParams.GetOrigin();
	maAngleVectors(m_cameraRotation, view.forward);
	return view;
}

void CState_EGFViewer::SetCameraView(ECameraView view)
{
	static const maVec3 s_viewAngles[] = { maVec3(25.0f, 225.0f, 0.0f), maVec3(0.0f, 180.0f, 0.0f), maVec3(0.0f, 90.0f, 0.0f), maVec3(90.0f, 0.0f, 0.0f) };
	m_cameraRotation = s_viewAngles[view];
	m_cameraOrtho = view != CAMERA_VIEW_PERSPECTIVE;
}

void CState_EGFViewer::ProcessMouse(int x, int y, const maVec2& moveDelta, EGizmoMouseEvent gizmoEvent)
{
	// button release can be consumed by ImGui, so drop the buttons that are no longer held
	const uint32 sdlButtons = SDL_GetMouseState(nullptr, nullptr);
	if (!(sdlButtons & SDL_BUTTON_LMASK))
		m_mouseButtons &= ~MOUSE_BIT_LEFT;
	if (!(sdlButtons & SDL_BUTTON_RMASK))
		m_mouseButtons &= ~MOUSE_BIT_RIGHT;
	if (!(sdlButtons & SDL_BUTTON_MMASK))
		m_mouseButtons &= ~MOUSE_BIT_MIDDLE;

	if (!m_mouseButtons)
		m_cursorWrapPending = false;

	const maIntVec2 screenSize = m_viewport.GetSize();
	const int h = screenSize.y;

	maVec3 camAngles = m_cameraRotation;
	maVec3 camPos = m_cameraTarget;

	const float fov = s_cameraParams.GetFOV();

	// height is used because width has aspect
	const float cameraMoveFactor = -(fov / h) * 2;

	maVec3 forward, right, up;
	maAngleVectors(camAngles, forward, right, up);

	// the release may be consumed by ImGui or come with Shift held
	const bool editShape = m_shapeEditor.IsOpen() && !g_viewerModel.IsPhysicsEnabled();
	const bool dragging = editShape ? m_shapeEditor.IsDragging() : m_transformGizmo.IsDragging();
	if (dragging && !(m_mouseButtons & MOUSE_BIT_LEFT))
		gizmoEvent = GIZMO_MOUSE_UP;

	const bool shiftDown = (SDL_GetModState() & KMOD_SHIFT) != 0;
	if (!dragging && (shiftDown || (m_mouseButtons & (MOUSE_BIT_RIGHT | MOUSE_BIT_MIDDLE))))
	{
		if (m_mouseButtons & (shiftDown ? MOUSE_BIT_LEFT : MOUSE_BIT_RIGHT))
		{
			camAngles.x += moveDelta.y * 0.1f;
			camAngles.y -= moveDelta.x * 0.1f;
		}

		if (shiftDown && (m_mouseButtons & MOUSE_BIT_RIGHT))
			m_cameraDistance = maMax(m_cameraDistance + moveDelta.y * 0.05f, s_minCameraDistance);

		if (m_mouseButtons & MOUSE_BIT_MIDDLE)
		{
			camPos += right * moveDelta.x * cameraMoveFactor * m_cameraDistance * 0.01f;
			camPos -= up * moveDelta.y * cameraMoveFactor * m_cameraDistance * 0.01f;
		}

		if (m_mouseButtons)
			WrapCursor(x, y);
	}
	else if (editShape)
	{
		maVec3 rayStart, rayDir;
		GetMouseRay(x, y, rayStart, rayDir);
		const bool ctrlDown = (SDL_GetModState() & KMOD_CTRL) != 0;
		m_shapeEditor.HandleMouse(gizmoEvent, maVec2(x, y), ctrlDown, rayStart, rayDir, GetGizmoDistance(m_shapeEditor.GetGizmoPosition()), GetShapeView());
	}
	else if (UpdateTransformGizmo())
	{
		maVec3 rayStart, rayDir;
		GetMouseRay(x, y, rayStart, rayDir);
		m_transformGizmo.HandleMouse(gizmoEvent, rayStart, rayDir, GetGizmoDistance(m_transformGizmo.m_transform.t));
	}
	else if (m_mouseButtons & MOUSE_BIT_LEFT)
	{
		maVec3 rayStart, rayDir;
		GetMouseRay(x, y, rayStart, rayDir);

		if (g_viewerModel.IsPhysicsEnabled() && m_dragObj == nullptr)
		{
			eqCollisionInfo coll;
			const maFixVec3 rayEnd = rayStart + rayDir * 1000.0f;
			if (PhysicsGetWorld().TestLineCollision(rayStart, rayEnd, coll, COLLISION_GROUP_OBJECTS | COLLISION_GROUP_DEBRIS) && coll.hitobject->IsDynamic())
			{
				m_dragObj = static_cast<CEqRigidBody*>(coll.hitobject);
				m_dragTargetPoint = m_dragStartPoint = coll.position;
				m_dragObjLocalPoint = maTransformPointInverse(maVec3(coll.position), m_dragObj->GetTransform());
			}
		}

		if (m_dragObj)
		{
			const maVec3 dragForward = maNormalize(m_dragStartPoint - s_cameraParams.GetOrigin());

			// drag plane faces the camera
			const maPlane pl(dragForward.x, dragForward.y, dragForward.z, -maDot(dragForward, m_dragStartPoint));

			maVec3 intersection;
			if (pl.GetIntersectionWithRay(rayStart, maNormalize(rayDir), intersection))
				m_dragTargetPoint = intersection;
		}
	}
	else
	{
		m_dragObj = nullptr;
	}

	m_cameraRotation = camAngles;
	m_cameraTarget = maClamp(camPos, maVec3(-F_INFINITY), maVec3(F_INFINITY));
}

//-------------------------------------------------------------------------------------------------

void CState_EGFViewer::DrawUI(bool& visible)
{
	DrawMenuBar();
	DrawStatusBar();

	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float panelsHeight = viewport->WorkSize.y;
	const bool showBrowser = egfman_showBrowser.GetBool();

	// panel widths leave room for the scene viewport
	const float workWidth = viewport->WorkSize.x;
	const float panelMinWidth = ImGuiScaled(s_panelMinWidth);
	const float sceneMinWidth = ImGuiScaled(s_sceneMinWidth);
	const float inspectorWidth = maClamp(ImGuiScaled(egfman_inspectorWidth.GetFloat()), panelMinWidth, maMax(workWidth - sceneMinWidth - (showBrowser ? panelMinWidth : 0.0f), panelMinWidth));
	const float browserWidth = showBrowser ? maClamp(ImGuiScaled(egfman_browserWidth.GetFloat()), panelMinWidth, maMax(workWidth - sceneMinWidth - inspectorWidth, panelMinWidth)) : 0.0f;

	if (showBrowser)
		DrawModelBrowser(viewport->WorkPos.y, panelsHeight, browserWidth);

	DrawSceneViewport(ImVec2(viewport->WorkPos.x + browserWidth, viewport->WorkPos.y), ImVec2(workWidth - browserWidth - inspectorWidth, panelsHeight), browserWidth, inspectorWidth);
	DrawInspector(ImVec2(viewport->WorkPos.x + workWidth - inspectorWidth, viewport->WorkPos.y), ImVec2(inspectorWidth, panelsHeight));
	DrawSwitchScriptPopup();
	DrawNewScriptPopup();

	if (egfman_showImpostorBaker.GetBool())
	{
		bool open = true;
		g_impostorBaker.DrawWindow(open, g_viewerModel.m_model ? g_viewerModel.m_model->GetName() : nullptr);
		if (!open)
			egfman_showImpostorBaker.SetBool(false);
	}
}

void CState_EGFViewer::DrawSceneViewport(const ImVec2& pos, const ImVec2& size, float browserWidth, float inspectorWidth)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
	if (ImGui::Begin("##egfman2Scene", nullptr, s_panelFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
	{
		// splitters are the scene window edges, the panels next to them are resized
		float viewportWidth = size.x - ImGuiScaled(s_splitterThickness);
		if (browserWidth > 0.0f)
		{
			viewerPanelSplitter("##browserSplitter", size.y, egfman_browserWidth, browserWidth, 1.0f);
			ImGui::SameLine();
			viewportWidth -= ImGuiScaled(s_splitterThickness);
		}

		m_viewport.DrawImGui(maVec2(maMax(viewportWidth, 1.0f), size.y));
		if (m_shapeEditor.IsOpen() && !g_viewerModel.IsPhysicsEnabled())
			m_shapeEditor.DrawPoints(ImGui::GetWindowDrawList(), ImGui::GetItemRectMin(), GetShapeView());
		ImGui::SameLine();
		viewerPanelSplitter("##inspectorSplitter", size.y, egfman_inspectorWidth, inspectorWidth, -1.0f);
	}
	ImGui::End();
	ImGui::PopStyleVar(3);
}

void CState_EGFViewer::DrawModelBrowser(float panelTop, float panelHeight, float panelWidth)
{
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x, panelTop));
	ImGui::SetNextWindowSize(ImVec2(panelWidth, panelHeight));

	if (ImGui::Begin("##egfman2Browser", nullptr, s_panelFlags))
	{
		const ImGuiStyle& style = ImGui::GetStyle();
		const float refreshWidth = ImGui::CalcTextSize("Refresh").x + style.FramePadding.x * 2.0f;

		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - refreshWidth - style.ItemSpacing.x);
		ImGui::InputTextWithHint("##browserFilter", "Filter", m_browserFilter, sizeof(m_browserFilter));
		ImGui::SameLine();
		if (ImGui::Button("Refresh"))
			m_browserDirs.clear();

		ImGui::Separator();

		// the second column marks the models with impostors, the third one shows the impostor group
		const float footerHeight = m_browserSelection.numElem() ? ImGui::GetFrameHeightWithSpacing() : 0.0f;
		constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV;
		if (ImGui::BeginTable("##browserTree", 3, tableFlags, ImVec2(0.0f, -footerHeight)))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("Model", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Imp", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("Imp").x);
			ImGui::TableSetupColumn("Group", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("Group_name").x);
			ImGui::TableHeadersRow();

			// filter needs all directories, they are scanned once and cached
			if (m_browserFilter[0])
				DrawBrowserFiltered(s_browserRootDir);
			else
				DrawBrowserDir(s_browserRootDir);

			ImGui::EndTable();
		}

		if (m_browserSelection.numElem())
		{
			ImGui::Text("%d selected", m_browserSelection.numElem());
			ImGui::SameLine();
			if (ImGui::SmallButton("Bake impostors"))
			{
				g_impostorBaker.QueuePaths(m_browserSelection);
				egfman_showImpostorBaker.SetBool(true);
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("Impostor group ->"))
				ImGui::OpenPopup("##browserGroups");
			ImGui::SameLine();
			if (ImGui::SmallButton("Clear"))
				m_browserSelection.clear();

			if (ImGui::BeginPopup("##browserGroups"))
			{
				DrawBrowserGroupItems();
				ImGui::EndPopup();
			}
		}

		DrawBrowserContextMenu();
	}
	ImGui::End();
}

void CState_EGFViewer::DrawBrowserDir(const EqString& dirPath)
{
	// directory map items are not moved by inserts made in nested directories
	const BrowserDir& dir = GetBrowserDir(dirPath);

	for (const EqString& name : dir.dirs)
	{
		const EqString subDirPath = EqString::Format("%s/%s", dirPath.ToCString(), name.ToCString());

		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);

		// a click on the label selects the directory, the arrow or a double click opens it
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
		if (IsBrowserSelected(subDirPath))
			flags |= ImGuiTreeNodeFlags_Selected;

		const bool open = ImGui::TreeNodeEx(name.ToCString(), flags);
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
			SelectBrowserItem(subDirPath);
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
			OpenBrowserContextMenu(subDirPath);

		DrawBrowserGroupCell(subDirPath);

		if (!open)
			continue;

		DrawBrowserDir(subDirPath);
		ImGui::TreePop();
	}

	for (const BrowserFile& file : dir.files)
		DrawBrowserFile(dirPath, file, file.name);
}

void CState_EGFViewer::DrawBrowserFiltered(const EqString& dirPath)
{
	const BrowserDir& dir = GetBrowserDir(dirPath);

	for (const EqString& name : dir.dirs)
	{
		const EqString subDirPath = EqString::Format("%s/%s", dirPath.ToCString(), name.ToCString());
		DrawBrowserFiltered(subDirPath);
	}

	// label is the path relative to the browser root
	const int rootLength = CString::Length(s_browserRootDir);
	const char* relativeDir = dirPath.ToCString() + maMin(rootLength + 1, dirPath.Length());

	for (const BrowserFile& file : dir.files)
	{
		if (file.name.Find(m_browserFilter) == -1)
			continue;

		EqString label(file.name);
		if (*relativeDir)
			label = EqString::Format("%s/%s", relativeDir, file.name.ToCString());

		DrawBrowserFile(dirPath, file, label);
	}
}

void CState_EGFViewer::DrawBrowserFile(const EqString& dirPath, const BrowserFile& file, const EqString& label)
{
	const EqString filePath = EqString::Format("%s/%s", dirPath.ToCString(), file.name.ToCString());

	bool current = false;
	if (g_viewerModel.m_model)
	{
		EqString currentModel = g_viewerModel.m_model->GetName();
		EqString cmpFilePath = filePath;
		fnmPathFixSeparators(currentModel);
		fnmPathFixSeparators(cmpFilePath);
		current = !cmpFilePath.CompareCaseIns(currentModel);
	}

	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex(0);

	const bool clicked = ImGui::Selectable(label.ToCString(), current || IsBrowserSelected(filePath), ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);
	if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
		OpenBrowserContextMenu(filePath);

	DrawBrowserGroupCell(filePath);

	if (file.impostor)
	{
		ImGui::TableSetColumnIndex(1);
		ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.0f), "imp");
	}

	if (!clicked)
		return;

	const bool ctrlDown = ImGui::GetIO().KeyCtrl;
	SelectBrowserItem(filePath);
	if (ctrlDown || current)
		return;

	LoadModel(filePath);
	SetOptimalCameraDistance();
	RefreshGUI();
}

void CState_EGFViewer::DrawBrowserGroupCell(const EqString& path)
{
	bool inherited = false;
	const int groupIdx = g_impostorBaker.GetPathGroup(path, &inherited);
	if (groupIdx == -1)
		return;

	// models of a listed directory are baked with its group
	ImGui::TableSetColumnIndex(2);
	if (inherited)
		ImGui::TextDisabled("%s", g_impostorBaker.GetGroupName(groupIdx));
	else
		ImGui::TextUnformatted(g_impostorBaker.GetGroupName(groupIdx));

	if (ImGui::IsItemHovered())
		ImGui::SetTooltip(inherited ? "Parent directory is in impostor group '%s'" : "In impostor group '%s'", g_impostorBaker.GetGroupName(groupIdx));
}

void CState_EGFViewer::DrawBrowserGroupItems()
{
	// checked group is the group of all selected paths
	int selectionGroup = -2;
	for (const EqString& path : m_browserSelection)
	{
		bool inherited = false;
		int groupIdx = g_impostorBaker.GetPathGroup(path, &inherited);
		if (inherited)
			groupIdx = -1;

		if (selectionGroup == -2)
			selectionGroup = groupIdx;
		else if (selectionGroup != groupIdx)
			selectionGroup = -3;
	}

	const int numGroups = g_impostorBaker.GetGroupCount();
	for (int i = 0; i < numGroups; ++i)
	{
		ImGui::PushID(i);
		if (ImGui::MenuItem(g_impostorBaker.GetGroupName(i), nullptr, selectionGroup == i))
			g_impostorBaker.SetPathsGroup(m_browserSelection, i);
		ImGui::PopID();
	}

	if (!numGroups)
	{
		ImGui::TextDisabled("No groups");
		if (ImGui::MenuItem("Open Impostor baker"))
			egfman_showImpostorBaker.SetBool(true);
	}

	ImGui::Separator();
	if (ImGui::MenuItem("(none)", nullptr, selectionGroup == -1))
		g_impostorBaker.SetPathsGroup(m_browserSelection, -1);
}

bool CState_EGFViewer::IsBrowserSelected(const EqString& path) const
{
	return arrayFindIndexF(m_browserSelection, [&](const EqString& selPath) {
		return !selPath.CompareCaseIns(path);
	}) != -1;
}

void CState_EGFViewer::SelectBrowserItem(const EqString& path)
{
	if (!ImGui::GetIO().KeyCtrl)
	{
		m_browserSelection.clear();
		m_browserSelection.append(path);
		return;
	}

	const int foundIdx = arrayFindIndexF(m_browserSelection, [&](const EqString& selPath) {
		return !selPath.CompareCaseIns(path);
	});

	if (foundIdx == -1)
		m_browserSelection.append(path);
	else
		m_browserSelection.removeIndex(foundIdx);
}

void CState_EGFViewer::OpenBrowserContextMenu(const EqString& path)
{
	// right click on an item out of the selection selects only it
	if (!IsBrowserSelected(path))
	{
		m_browserSelection.clear();
		m_browserSelection.append(path);
	}

	// opened from the browser window, tree nodes and the table push their own ids
	m_browserContextPending = true;
}

void CState_EGFViewer::DrawBrowserContextMenu()
{
	if (m_browserContextPending)
	{
		ImGui::OpenPopup("##browserContext");
		m_browserContextPending = false;
	}

	if (!ImGui::BeginPopup("##browserContext"))
		return;

	ImGui::TextDisabled("%d selected", m_browserSelection.numElem());
	ImGui::Separator();

	if (ImGui::MenuItem("Bake impostors"))
	{
		g_impostorBaker.QueuePaths(m_browserSelection);
		egfman_showImpostorBaker.SetBool(true);
	}

	if (ImGui::BeginMenu("Impostor group"))
	{
		DrawBrowserGroupItems();
		ImGui::EndMenu();
	}

	ImGui::EndPopup();
}

const CState_EGFViewer::BrowserDir& CState_EGFViewer::GetBrowserDir(const EqString& dirPath)
{
	const uint dirId = StringId(dirPath, true);
	const auto it = m_browserDirs.find(dirId);
	if (!it.atEnd())
		return *it;

	BrowserDir& dir = m_browserDirs[dirId];
	Array<EqString> impostorNames(PP_SL);

	// same entries may come from several search paths
	CFileSystemFind fsFind(EqString::Format("%s/*", dirPath.ToCString()), SP_MOD);
	while (fsFind.Next())
	{
		const EqStringRef name = fsFind.GetPath();
		if (name[0] == '.')
			continue;

		if (fsFind.IsDirectory())
		{
			const int foundIdx = arrayFindIndexF(dir.dirs, [&](const EqString& entry) {
				return !entry.CompareCaseIns(name);
			});
			if (foundIdx == -1)
				dir.dirs.append(name);
			continue;
		}

		const EqStringRef ext = fnmPathExtractExt(name);
		if (ext == s_egfImpostorExt)
		{
			impostorNames.append(fnmPathStripExt(name));
			continue;
		}

		if (ext != "egf")
			continue;

		const int foundIdx = arrayFindIndexF(dir.files, [&](const BrowserFile& entry) {
			return !entry.name.CompareCaseIns(name);
		});
		if (foundIdx == -1)
			dir.files.append().name = name;
	}

	for (BrowserFile& file : dir.files)
	{
		const EqString stem(fnmPathStripExt(file.name));
		file.impostor = arrayFindIndexF(impostorNames, [&](const EqString& impName) {
			return !impName.CompareCaseIns(stem);
		}) != -1;
	}

	arraySort(dir.dirs, [](const EqString& a, const EqString& b) {
		return a.CompareCaseIns(b);
	});
	arraySort(dir.files, [](const BrowserFile& a, const BrowserFile& b) {
		return a.name.CompareCaseIns(b.name);
	});

	return dir;
}

void CState_EGFViewer::DrawMenuBar()
{
	if (!ImGui::BeginMainMenuBar())
		return;

	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("Open model...", "Ctrl+O"))
			OpenModelDialog();

		if (ImGui::MenuItem("Reload model"))
			ReloadModel();

		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Script"))
	{
		if (ImGui::MenuItem("New..."))
			NewScriptDialog();

		if (ImGui::MenuItem("Open..."))
			OpenScriptDialog();

		if (ImGui::MenuItem("Save", "Ctrl+S", false, m_script.IsOpen()))
			SaveScript();

		if (ImGui::MenuItem("Reload", nullptr, false, m_script.IsOpen()))
			SwitchScript(m_script.fileName);

		if (ImGui::MenuItem("Close", nullptr, false, m_script.IsOpen()))
			SwitchScript(nullptr);

		ImGui::Separator();

		if (ImGui::MenuItem("Preview", "F5", false, m_script.IsOpen()))
			PreviewScript();

		if (ImGui::MenuItem("Compile to disk", nullptr, false, m_script.IsOpen() && !m_script.HasUnsavedChanges()))
			CompileScriptToDisk();

		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Tools"))
	{
		if (ImGui::MenuItem("Compile scripts..."))
			CompileScriptsDialog();

		viewerMenuItemConVar("Impostor baker...", nullptr, egfman_showImpostorBaker);

		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("View"))
	{
		if (ImGui::MenuItem("Reset View", "R"))
			ResetView();

		if (ImGui::MenuItem("Front view"))
			SetCameraView(CAMERA_VIEW_FRONT);
		if (ImGui::MenuItem("Side view"))
			SetCameraView(CAMERA_VIEW_SIDE);
		if (ImGui::MenuItem("Top view"))
			SetCameraView(CAMERA_VIEW_TOP);
		ImGui::MenuItem("Orthographic", nullptr, &m_cameraOrtho);
		ImGui::Separator();

		viewerMenuItemConVar("Model browser", nullptr, egfman_showBrowser);
		ImGui::Separator();
		viewerMenuItemConVar("Show physics objects", "P", egfman_drawPhysics);
		viewerMenuItemConVar("Show bones", "B", egfman_drawBones);
		viewerMenuItemConVar("Show attachments", nullptr, egfman_drawAttachments);
		viewerMenuItemConVar("Show ground", nullptr, egfman_drawFloor);
		viewerMenuItemConVar("Show grid", nullptr, egfman_drawGrid);
		viewerMenuItemConVar("Wireframe", "W", egfman_wireframe);
		viewerMenuItemConVar("Show impostor slices", nullptr, egfman_drawImpostorSlices);
		ImGui::Separator();

		static const char* s_vertexDisplayNames[] = { "No vertex data", "Normals", "Tangents", "Vertex colors", "Weights of the selected bone" };
		for (int i = 0; i < elementsOf(s_vertexDisplayNames); ++i)
		{
			if (ImGui::MenuItem(s_vertexDisplayNames[i], nullptr, m_vertexDisplay == i))
				m_vertexDisplay = i;
		}

		ImGui::EndMenu();
	}

	m_blink.DrawMenu();

	ImGui::EndMainMenuBar();
}

void CState_EGFViewer::DrawStatusBar()
{
	constexpr ImGuiWindowFlags statusBarFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
	if (ImGui::BeginViewportSideBar("##egfman2StatusBar", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), statusBarFlags))
	{
		if (ImGui::BeginMenuBar())
		{
			m_blink.DrawStatus();
			ImGui::EndMenuBar();
		}
	}
	ImGui::End();
}
