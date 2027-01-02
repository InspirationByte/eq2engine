//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2025
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - model viewer application state
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "sys/sys_state.h"
#include "sys/sys_viewport.h"
#include "input/EditGizmo.h"
#include "animating/Animating.h"
#include "egfman2_script.h"
#include "egfman2_blink.h"
#include "egfman2_shape_editor.h"

class CEqRigidBody;
class CAnimatedModel;
class IGPURenderPassRecorder;
struct ImVec2;

enum EAppStateType
{
	APP_STATE_VIEWER = 1,
	APP_STATE_COUNT,
};

// the vertex data drawn over the model (View menu)
enum EVertexDisplay : int
{
	VERTEX_DISPLAY_NONE = 0,
	VERTEX_DISPLAY_NORMALS,
	VERTEX_DISPLAY_TANGENTS,		// tangents and binormals
	VERTEX_DISPLAY_COLORS,
	VERTEX_DISPLAY_WEIGHTS,			// of the selected bone
};

// the front of a model is +Z; all but the perspective one are orthographic
enum ECameraView : int
{
	CAMERA_VIEW_PERSPECTIVE = 0,
	CAMERA_VIEW_FRONT,
	CAMERA_VIEW_SIDE,
	CAMERA_VIEW_TOP,
};

class CState_EGFViewer : public CAppStateBase
{
public:
	int			GetType() const override { return APP_STATE_VIEWER; }

	void		OnEnter(CAppStateBase* from) override;
	void		OnLeave(CAppStateBase* to) override;

	bool		Update(float fDt) override;

	void		HandleKeyPress(int key, bool down) override;
	void		HandleMouseClick(int x, int y, int buttons, bool down) override;
	void		HandleMouseMove(int x, int y, float deltaX, float deltaY) override;
	void		HandleMouseWheel(int x, int y, int scroll) override;

	void		GetMouseCursorProperties(bool& visible, bool& centered) override;
	CHostViewport*	GetViewport() override { return &m_viewport; }

	void		DrawUI(bool& visible);

private:
	struct MotionItem
	{
		EqString	name;
		int			sequenceId{ -1 };
	};

	// a sequence timer of the model: slot 0 plays with the weight 1, the others are blended over it
	struct MotionTimer
	{
		int			selection{ -1 };		// m_motionItems
		char		framerate[32]{};
		int			frame{ 0 };
		int			frameMax{ 0 };
		float		weight{ 1.0f };
	};

	struct BrowserFile
	{
		EqString	name;
		bool		impostor{ false };	// <model>.imp exists
	};

	struct BrowserDir
	{
		Array<EqString>		dirs{ PP_SL };
		Array<BrowserFile>	files{ PP_SL };
	};

	// closes the shape editor, asks to save its shape when it is edited in the .pod
	void		LoadModel(const char* modelPath, bool keepShapeEditor = false);
	void		ReloadModel();
	void		OpenModelDialog();
	void		CompileScriptsDialog();

	// the open script: opening shows the compiled model (a preview when it is not compiled), the
	// preview compiles the description edited in memory (CPreviewPackageReader), compiling to disk
	// compiles the saved script and writes the files
	void		OpenScriptDialog();

	// the New script window: the type, the base script, the model; Create... asks for the file, the
	// new script is written and opened
	void		NewScriptDialog();
	void		DrawNewScriptPopup();
	bool		CreateNewScript();
	void		OpenScript(const char* scriptFileName);

	// opens the script (nullptr or empty: closes the open one), the unsaved edits of the open script
	// are saved or discarded after asking
	void		SwitchScript(const char* scriptFileName);
	void		DrawSwitchScriptPopup();
	// showErrors: a message box when the script fails to compile, the console otherwise
	void		PreviewScript(bool showErrors = true);
	void		CompileScriptToDisk();
	void		SaveScript();
	void		CloseScript();
	void		ShowScriptModel(bool preview);

	void		ResetView();
	void		SetOptimalCameraDistance();
	void		RefreshGUI();

	void		ProcessMouse(int x, int y, const maVec2& moveDelta, EGizmoMouseEvent gizmoEvent);

	// the gizmo of the selected transform, active while physics does not run
	void		InitTransformGizmo();
	bool		UpdateTransformGizmo();

	// a changed script description: modified, previewed after a delay with the auto preview
	void		ScriptEdited();

	// the shown model is the model of the open model script, from the game files or the preview
	bool		IsScriptModelShown() const;

	// the name of the selected transform of the shown model, empty if none
	EqString	GetSelectedTransformName() const;

	// puts the gizmo where the G / R buttons of the script editors put it
	void		SetScriptGizmo(const EGFManScriptGizmo& gizmo);
	void		WrapCursor(int x, int y);

	// the shape editor: a shape of the open model script is written into its source model, the shape
	// of a model without a script into the .pod
	bool		IsShapeInScript() const { return m_shapePhysIdx != -1; }

	// the physics section of the script that makes the object of the shown model, -1 if none or
	// the object has other shapes
	int			FindScriptPhysics(int physObjectIdx) const;
	const char*	GetShapeEditError(int physObjectIdx) const;
	void		OpenShapeEditor(int physObjectIdx);	// -1: a new shape
	void		CloseShapeEditor();
	void		ShapeEdited();
	bool		SavePhysShape();
	void		DrawShapeEditor();

	// the triangles of the shown body groups at LOD 0 in the bind pose
	void		GetModelTriangles(Array<maVec3>& triangles) const;

	// the cursor position in the viewport as a ray
	void		GetMouseRay(int x, int y, maVec3& rayStart, maVec3& rayDir) const;
	float		GetGizmoDistance(const maVec3& position) const;
	EGFManShapeView	GetShapeView() const;
	void		SetCameraView(ECameraView view);
	void		RenderFloor(IGPURenderPassRecorder* rendPassRecorder);
	void		ShowFPS(float frameTime);

	void		DrawMenuBar();
	void		DrawStatusBar();

	// a source file is received from Blender: the script is previewed with it
	void		SourceReceived(const char* fileName);
	void		DrawSceneViewport(const ImVec2& pos, const ImVec2& size, float browserWidth, float inspectorWidth);
	void		DrawInspector(const ImVec2& pos, const ImVec2& size);
	void		DrawModelBrowser(float panelTop, float panelHeight, float panelWidth);
	void		DrawBrowserDir(const EqString& dirPath);
	void		DrawBrowserFiltered(const EqString& dirPath);
	void		DrawBrowserFile(const EqString& dirPath, const BrowserFile& file, const EqString& label);
	void		DrawBrowserContextMenu();
	void		DrawBrowserGroupCell(const EqString& path);
	void		DrawBrowserGroupItems();
	const BrowserDir&	GetBrowserDir(const EqString& dirPath);

	// click on a model or directory: Ctrl adds or removes it, otherwise it is the only selected one
	bool		IsBrowserSelected(const EqString& path) const;
	void		SelectBrowserItem(const EqString& path);
	void		OpenBrowserContextMenu(const EqString& path);
	void		DrawScriptTab();
	void		DrawScriptErrors();
	void		DrawModelTab();
	void		DrawMeshGroups();
	void		DrawMaterials();
	void		DrawSkeletonTab();
	void		DrawBoneTree(int boneIdx);
	void		DrawMotionTab();
	void		DrawSequenceInfo();
	void		DrawPhysicsTab();
	void		DrawRagdollSettings();

	// selection highlights and the vertex display, over the drawn model
	void		RenderOverlays(IGPURenderPassRecorder* rendPassRecorder);

	// slice quads of the drawn impostor LOD (View menu)
	void		RenderImpostorSlices(IGPURenderPassRecorder* rendPassRecorder);

	// sets the selected sequence of the timer and plays it
	void		OnSequenceSelected(int slot);

	CHostViewport	m_viewport{ "egfman2_scene" };

	// camera
	maVec3	m_cameraRotation{ 25.0f, 225.0f, 0.0f };
	maVec3	m_cameraTarget{ 0.0f };
	float		m_cameraDistance{ 10.0f };
	bool		m_cameraOrtho{ false };
	maMat4	m_projMat{ identity4 };
	maMat4	m_viewMat{ identity4 };

	// mouse
	int			m_mouseButtons{ 0 };
	maIntVec2	m_cursorWrapPos{ 0 };
	bool		m_cursorWrapPending{ false };

	// physics object dragging
	CEqRigidBody*	m_dragObj{ nullptr };
	maVec3	m_dragObjLocalPoint{ 0.0f };
	maVec3	m_dragStartPoint{ 0.0f };
	maVec3	m_dragTargetPoint{ 0.0f };

	// moves or rotates the selected transform, model space
	CEditGizmo	m_transformGizmo;
	maMat4	m_gizmoDragStart{ identity4 };
	bool		m_gizmoGlobalOffset{ false };	// the gizmo moves global_offset of the open script
	maVec3	m_gizmoOffsetStart{ vec3_zero };

	// View menu toggles are archived egfman_* ConVars (cfg/egfman2.cfg)
	IMaterialPtr	m_impostorWireMaterial;	// the impostor material with Wireframe

	// model browser, directories are scanned when opened
	Map<uint, BrowserDir>	m_browserDirs{ PP_SL };
	Array<EqString>	m_browserSelection{ PP_SL };	// models and directories for the impostor baker
	bool		m_browserContextPending{ false };
	char		m_browserFilter[64]{};

	int			m_vertexDisplay{ VERTEX_DISPLAY_NONE };

	EGFManScript	m_script;
	CEGFManBlink	m_blink{ m_script };	// after m_script

	// Model tab
	int			m_lod{ 0 };
	bool		m_lodOverride{ false };
	int			m_selectedMeshGroup{ -1 };
	int			m_selectedMesh{ -1 };		// in the selected mesh group, -1 for all of them


	// Motion tab
	Array<MotionItem>	m_motionItems{ PP_SL };
	MotionTimer	m_motionTimers[MAX_SEQUENCE_TIMERS];
	int			m_motionSlot{ 0 };		// the timer the Motion tab edits
	int			m_animMode{ 0 };

	// Physics tab
	float		m_simTimescale{ 1.0f };
	CEGFManShapeEditor	m_shapeEditor;
	int			m_shapeObjectIdx{ -1 };		// the edited object of the .pod
	int			m_shapePhysIdx{ -1 };		// the physics section of the open script, -1: the .pod is edited
	bool		m_shapeModified{ false };	// not saved into the .pod

	bool		m_selectMotionTab{ true };
	bool		m_selectScriptTab{ false };
	bool		m_switchScriptAsk{ false };
	EqString	m_switchScriptTo;			// the script opened after the unsaved edits are saved or discarded
	struct NewScriptState
	{
		bool		ask{ false };
		bool		motion{ false };
		bool		addPackage{ true };		// a motion script: its package is added to the open model script
		EqString	base;					// the absolute path of the base script, empty: none
		EqString	model;					// the .egf the script writes or the motion script is made for
		EqString	package;				// the .mop, empty: the model path with .mop
		EqString	fileName;				// the created script
	};
	NewScriptState	m_newScript;
	float		m_autoPreviewTimer{ -1.0f };	// time left until the edits are previewed, negative: none
};

extern CStaticAutoPtr<CState_EGFViewer> g_stateViewer;
extern CAnimatedModel g_viewerModel;
