//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: EGFMan2 - BLINK: Blender sends the source files of the open script
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/ConVar.h"
#include <imgui.h>
#include "egfman2_blink.h"
#include "egfman2_script.h"

DECLARE_CVAR(egfman_blink, "1", "Starts the BLINK server of egfMan2: Blender sends the source files of the open script", CV_ARCHIVE);
DECLARE_CVAR(egfman_blinkPort, "27100", "TCP port of the egfMan2 BLINK server on 127.0.0.1 (the level editor default too: one of them listens)", CV_ARCHIVE);

enum EEGFManBlinkError : int
{
	EGFMAN_BLINK_ERROR_NO_SCRIPT = 1,	// no script is open
	EGFMAN_BLINK_ERROR_INVALID,			// the file name or the data can't be used
};

CEGFManBlink::CEGFManBlink(EGFManScript& script)
	: m_script(script)
{
	m_server.AddProtocol(m_egf);

	m_egf
		.Method("GetScript", [this](RPCCallContext& ctx, const KVSection& params, IFileStreamPtr payload) {
			KVSection result;
			WriteScriptInfo(result);
			ctx.Reply(result);
		})
		.Method("SetSource", [this](RPCCallContext& ctx, const KVSection& params, IFileStreamPtr payload) {
			if (!m_script.IsOpen())
			{
				ctx.ReplyError(EGFMAN_BLINK_ERROR_NO_SCRIPT, "no script is open in egfMan2");
				return;
			}

			const EqString fileName = KV_GetValueString(params.FindSection("file"), 0, "");
			if (!fileName.Length() || !payload)
			{
				ctx.ReplyError(EGFMAN_BLINK_ERROR_INVALID, "no file name or no file data");
				return;
			}

			CRefPtr<CMemoryStream> data = CRefPtr_new(CMemoryStream, PP_SL);
			payload->Seek(0, FS_SEEK_SET);
			data->Open(FS_OPEN_READ | FS_OPEN_WRITE, nullptr, payload->GetSize());
			data->AppendStream(payload);

			EqString error;
			if (!m_script.SetReceivedSource(fileName, data, error))
			{
				ctx.ReplyError(EGFMAN_BLINK_ERROR_INVALID, error);
				return;
			}

			MsgInfo("BLINK: received %s\n", fileName.ToCString());

			KVSection result;
			result.SetKey("path", EqString(fnmPathCombine(m_script.GetSourceDir(), fileName)));
			ctx.Reply(result);

			if (m_sourceCb)
				m_sourceCb(fileName);
		});
}

void CEGFManBlink::Start()
{
	const EBlinkServerState state = m_server.GetState();
	if (state == BLINK_SERVER_LISTENING || state == BLINK_SERVER_CONNECTED || !egfman_blink.GetBool())
		return;

	if (!m_server.Start(egfman_blinkPort.GetInt()))
		MsgWarning("BLINK: the port is set by egfman_blinkPort\n");
}

void CEGFManBlink::Stop()
{
	m_server.Stop();
}

void CEGFManBlink::Restart()
{
	Stop();
	Start();
}

void CEGFManBlink::Update()
{
	m_server.Update();
}

void CEGFManBlink::ScriptChanged()
{
	if (m_server.GetState() == BLINK_SERVER_CONNECTED)
		m_egf.RemoteNotify(m_server.GetClient(), "ScriptChanged", KVSection());
}

void CEGFManBlink::WriteScriptInfo(KVSection& out) const
{
	out.SetKey("open", m_script.IsOpen());
	if (!m_script.IsOpen())
		return;

	out.SetKey("file", m_script.fileName);
	out.SetKey("motion", m_script.IsMotion());
	out.SetKey("base", m_script.IsBase());
	out.SetKey("model", m_script.GetModelFileName());
	out.SetKey("sourceDir", m_script.GetSourceDir());

	// the files the script references
	Array<EqString> sourceFiles(PP_SL);
	m_script.GetSourceFiles(sourceFiles);

	const EqString sourceDir = m_script.GetSourceDir();
	for (const EqString& sourceFile : sourceFiles)
	{
		KVSection& sec = out.CreateSection("source", sourceFile);
		sec.SetKey("received", m_script.receivedSources->GetFile(fnmPathCombine(sourceDir, sourceFile)) != nullptr);
	}
}

//-------------------------------------------------------------------------------------------------

static const ImVec4 s_colorFailed(0.95f, 0.45f, 0.3f, 1.0f);
static const ImVec4 s_colorConnected(0.4f, 0.85f, 0.4f, 1.0f);

void CEGFManBlink::DrawControls()
{
	const int port = m_server.GetPort();
	switch (m_server.GetState())
	{
		case BLINK_SERVER_STOPPED:
			ImGui::TextDisabled("Server: not started");
			break;
		case BLINK_SERVER_FAILED:
			ImGui::TextColored(s_colorFailed, "Server: can't listen on port %d, it is used by another application or the level editor", port);
			break;
		case BLINK_SERVER_LISTENING:
			ImGui::TextDisabled("Server: listening on 127.0.0.1:%d, waiting for Blender to connect", port);
			break;
		case BLINK_SERVER_CONNECTED:
			ImGui::TextColored(s_colorConnected, "Server: listening on 127.0.0.1:%d, %s %s is connected", port, m_server.GetHostName(), m_server.GetHostVersion());
			break;
	}

	ImGui::Separator();

	bool enabled = egfman_blink.GetBool();
	if (ImGui::Checkbox("Start the BLINK server", &enabled))
	{
		egfman_blink.SetBool(enabled);
		if (enabled)
			Start();
		else
			Stop();
	}
	ImGui::SetItemTooltip("Blender sends the source files of the open script with the egfMan2 BLINK addon (egfman_blink)");

	if (m_portEdit == -1)
		m_portEdit = egfman_blinkPort.GetInt();

	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
	ImGui::InputInt("Listen port", &m_portEdit, 0, 0);
	m_portEdit = maClamp(m_portEdit, 1, 65535);
	ImGui::SetItemTooltip("The TCP port egfMan2 listens on, 127.0.0.1 only (egfman_blinkPort).\n"
		"Set the same number as the Server port of the BLINK menu in Blender");

	ImGui::BeginDisabled(m_portEdit == egfman_blinkPort.GetInt());
	ImGui::SameLine();
	if (ImGui::Button("Apply"))
	{
		egfman_blinkPort.SetInt(m_portEdit);
		Restart();
	}
	ImGui::EndDisabled();

	ImGui::BeginDisabled(!enabled);
	if (ImGui::Button("Restart"))
		Restart();
	ImGui::SetItemTooltip("Restarts the server: Blender is disconnected and connects again from the addon");
	ImGui::EndDisabled();
}

void CEGFManBlink::DrawMenu()
{
	if (!ImGui::BeginMenu("BLINK"))
		return;

	DrawControls();
	ImGui::EndMenu();
}

void CEGFManBlink::DrawStatus()
{
	const char* statusText = "BLINK: OFF";
	const char* tooltipText = "The BLINK server of egfMan2 is not started";
	ImVec4 statusColor = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
	switch (m_server.GetState())
	{
		case BLINK_SERVER_FAILED:
			statusText = "BLINK: PORT BUSY";
			tooltipText = "egfMan2 can't listen on its port: it is used by another application or the level editor";
			statusColor = s_colorFailed;
			break;
		case BLINK_SERVER_LISTENING:
			statusText = "BLINK: WAITING";
			tooltipText = "egfMan2 listens, waiting for Blender to connect";
			break;
		case BLINK_SERVER_CONNECTED:
			statusText = "BLINK: CONNECTED";
			tooltipText = "Blender is connected to egfMan2";
			statusColor = s_colorConnected;
			break;
		default:
			break;
	}

	static constexpr const char* popupName = "##blinkStatusPopup";

	ImGui::PushStyleColor(ImGuiCol_Text, statusColor);
	const bool clicked = ImGui::Selectable(statusText, false, ImGuiSelectableFlags_None, ImGui::CalcTextSize(statusText));
	ImGui::PopStyleColor();

	if (ImGui::IsItemHovered())
	{
		ImGui::BeginTooltip();
		ImGui::TextUnformatted(tooltipText);
		if (m_server.GetState() != BLINK_SERVER_STOPPED)
			ImGui::Text("Listen port: 127.0.0.1:%d (the Server port in the Blender addon)", m_server.GetPort());
		ImGui::TextUnformatted("Click to open the BLINK settings");
		ImGui::EndTooltip();
	}

	if (clicked)
		ImGui::OpenPopup(popupName);

	if (ImGui::BeginPopup(popupName))
	{
		DrawControls();
		ImGui::EndPopup();
	}
}
