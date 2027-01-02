//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Provides base console interface
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#undef far
#undef near
#endif

#include "core/IDkCore.h"
#include "core/IConsoleCommands.h"
#include "core/ConVar.h"
#include "core/ConCommand.h"
#include "utils/KeyValues.h"

#include <SDL_clipboard.h>
#include <SDL_keyboard.h>

#include "render/IDebugOverlay.h"
#include "input/in_keys_ident.h"

#include "font/FontLayoutBuilders.h"
#include "font/FontCache.h"

#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/MeshBuilder.h"

#include "sys_version.h"
#include "sys_in_console.h"

#if !defined(_RETAIL)
#define EXTENDED_DEVELOPER_CONSOLE
#endif
#include "imgui_backend/imgui_host.h"

using namespace Threading;
static CEqMutex s_conInputMutex;

#ifdef _DEBUG
#define CONSOLE_ENGINEVERSION_STR EqString::Format(ENGINE_NAME " DEBUG build %d (" COMPILE_DATE ")", BUILD_NUMBER_ENGINE)
#else
#define CONSOLE_ENGINEVERSION_STR EqString::Format(ENGINE_NAME " build %d (" COMPILE_DATE ")", BUILD_NUMBER_ENGINE)
#endif // _DEBUG

#define CONSOLE_INPUT_STARTSTR ("> ")
#define CURSOR_BLINK_TIME (0.2f)
const float CMDLIST_SYMBOL_SIZE = 15.0f;
const int LOG_WHEEL_LINES = 3;

DECLARE_CONCOMMAND_FN(con_toggle)
{
	g_consoleInput->SetVisible(!g_consoleInput->IsVisible());

#if defined(PLAT_SDL) && defined(PLAT_ANDROID)
	if (g_consoleInput->IsVisible())
		SDL_StartTextInput();
	else
		SDL_StopTextInput();
#endif
}
DECLARE_CMD_FN_RENAME(con_toggle_p, "+con_toggle", CONCOMMAND_FN(con_toggle), nullptr, CV_INVISIBLE);
DECLARE_CMD_RENAME(con_toggle_m, "-con_toggle", nullptr, CV_INVISIBLE) {}
DECLARE_CVAR(con_suggest, "1", nullptr, CV_ARCHIVE);
DECLARE_CVAR(con_minicon, "0", nullptr, CV_ARCHIVE);
DECLARE_CVAR(con_minicon_time, "5.0", nullptr, CV_ARCHIVE);
DECLARE_CVAR(con_size, "0.5", nullptr, CV_ARCHIVE);
DECLARE_CVAR(con_forceLatinChars, "1", "Type characters of the US keyboard layout in the console, the system layout is not used", CV_ARCHIVE);

// shows console
DECLARE_CMD(con_show, "Show console", 0)
{
	g_consoleInput->SetVisible(true);
	g_consoleInput->SetLogVisible(false);

#if defined(PLAT_SDL) && defined(PLAT_ANDROID)
	SDL_StartTextInput();
#endif
}

// shows console with log
DECLARE_CMD(con_show_full, "Show console", 0)
{
	g_consoleInput->SetVisible(true);
	g_consoleInput->SetLogVisible(true);
}

// hides console
DECLARE_CMD(con_hide, "Hides console", 0)
{
	g_consoleInput->SetVisible(false);
	g_consoleInput->SetLogVisible(false);

#if defined(PLAT_SDL) && defined(PLAT_ANDROID)
	SDL_StopTextInput();
#endif
}

// spew function for console
DECLARE_CMD(clear, nullptr,0)
{
	CEqConsoleInput::SpewClear();
	g_consoleInput->SetLastLine();
}

static int CON_SUGGESTIONS_MAX	= 40;

CStaticAutoPtr<CEqConsoleInput> g_consoleInput;

static ColorRGBA s_conBackColor = ColorRGBA(0.15f, 0.15f, 0.15f, 0.85f);
static ColorRGBA s_conInputBackColor = s_conBackColor;
static ColorRGBA s_conBorderColor = ColorRGBA(0.05f, 0.05f, 0.1f, 1.0f);
static ColorRGBA s_conListItemSelectedBackground = ColorRGBA(1.0f, 1.0f, 1.0f, 0.8f);

static ColorRGBA s_conBackFastFind = ColorRGBA(s_conBackColor.xyz(), 0.8f);

static ColorRGBA s_conTextColor = ColorRGBA(0.9f,0.9f,0.8f,1);
static ColorRGBA s_conSelectedTextColor = ColorRGBA(0.2f,0.2f,0.2f,1);
static ColorRGBA s_conInputTextColor = ColorRGBA(0.9f,0.9f,0.6f,1);
static ColorRGBA s_conHelpTextColor = ColorRGBA(0.9f,0.9f,0.8f,1);

static ColorRGBA s_conListItemColor = ColorRGBA(0.9f, 0.9f, 0, 1);
static ColorRGBA s_conListItem2Color = ColorRGBA(0.9f, 0.9f, 1.0f, 1);
static ColorRGBA s_conListItemSelectedColor = maVec4(0.1f, 0.1f, 0, 1);

static ColorRGBA s_spewColors[] =
{
	maVec4(1,1,1,1),					// SPEW_NORM
	maVec4(0.8f,0.8f,0.8f,1.0f),		// SPEW_INFO
	maVec4(1.0f,0.8f,0.1f,1.0f),		// SPEW_WARNING
	maVec4(1.0f,0.05f,0.05f,1.0f),		// SPEW_ERROR
	maVec4(0.4f,1.0f,0.3f,1.0f)		// SPEW_SUCCESS
};

DECLARE_CMD(con_addAutoCompletion,"Adds autocompletion variants", CV_INVISIBLE)
{
	if(CMD_ARGC == 0)
	{
		Msg("Usage: con_addAutoCompletion <console command/variable> [argument1,argument2,...]\n");
		return;
	}
	g_consoleInput->AddAutoCompletion(CMD_ARGV(0), CMD_ARGV(1));
}

DECLARE_CMD(help,"Display the help", 0)
{
	MsgInfo("Type \"cvarlist\" to show available console variables\nType \"cmdlist\" to show aviable console commands\nAlso you can press 'Tab' key to find commands by your typing\n");
	Msg("Hold Shift and use arrows for selection\n");
	Msg("Ctrl + C - Copy selection to clipboard\n");
	Msg("Ctrl + X - Cut selection to clipboard\n");
	Msg("Ctrl + V - Paste\n");
	Msg("Ctrl + A - Select All\n");
	Msg(" \nUse mouse wheel, 'PageUp', 'PageDown', 'Home' and 'End' keys to navigate in console\n");
}

bool IsInRectangle(int posX, int posY,int rectX,int rectY,int rectW,int rectH)
{
	return ((posX >= rectX) && (posX <= rectX + rectW) && (posY >= rectY) && (posY <= rectY + rectH));
}

// character of the key on the US keyboard layout, 0 if the key does not type anything
static char conGetKeyChar(int key, bool shift, bool capsLock)
{
	if (key >= SDL_SCANCODE_A && key <= SDL_SCANCODE_Z)
		return (shift != capsLock ? 'A' : 'a') + (key - SDL_SCANCODE_A);

	if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_0)
		return (shift ? "!@#$%^&*()" : "1234567890")[key - SDL_SCANCODE_1];

	// 0 is the console key
	static const char s_symbols[] = "-=[]\\\\;'\0,./";
	static const char s_shiftSymbols[] = "_+{}||:\"\0<>?";
	if (key >= SDL_SCANCODE_MINUS && key <= SDL_SCANCODE_SLASH)
		return (shift ? s_shiftSymbols : s_symbols)[key - SDL_SCANCODE_MINUS];

	if (key == SDL_SCANCODE_NONUSBACKSLASH)
		return shift ? '|' : '\\';

	return key == SDL_SCANCODE_SPACE ? ' ' : 0;
}

struct ConMessage
{
	ESpewType	type;
	EqString	text;
};
static Array<ConMessage*> s_spewMessages(PP_SL);
using ConMessagePool = MemoryPool<ConMessage>;
static ConMessagePool s_spewMessagesPool(PP_SL);

void CEqConsoleInput::SpewFunc(ESpewType type, const char* pMsg)
{
	// print out to std console
	printf("%s", pMsg );

#ifdef _WIN32
	// debug print only for Windows
	OutputDebugStringA(pMsg);
#endif // _WIN32

	char* pc = (char*)pMsg;
	char* lineStart = pc;

	ConMessage* currentSpewLine = nullptr;

	for(;;pc++)
	{
		if(!(*pc == '\n' || *pc == '\0'))
			continue;

		const int length = pc-lineStart;
		if(length > 0 || *pc == '\n')	// print non empty text and newlines
		{
			CScopedMutex m(s_conInputMutex);
			currentSpewLine = new(s_spewMessagesPool.allocate()) ConMessage;
			currentSpewLine->type = type;
			currentSpewLine->text.Assign(lineStart, length);
			s_spewMessages.append(currentSpewLine);

			// output to debugoverlay if enabled
			if(con_minicon.GetBool() && debugoverlay != nullptr)
				debugoverlay->TextFadeOut(0, s_spewColors[type], con_minicon_time.GetFloat(), currentSpewLine->text);
		}

		// if not a zero, there is line start
		if(*pc != '\0')
			lineStart = pc+1;
		else
			break;
	}
}

void CEqConsoleInput::SpewClear()
{
	CScopedMutex m(s_conInputMutex);

	for(ConMessage* message: s_spewMessages)
	{
		message->~ConMessage();
		s_spewMessagesPool.deallocate(message);
	}

	s_spewMessages.clear();
}

void CEqConsoleInput::SpewInit()
{
	SetSpewFunction(CEqConsoleInput::SpewFunc);
}

void CEqConsoleInput::SpewUninstall()
{
	SpewClear();
	SetSpewFunction(nullptr);
}

//-------------------------------------------------------------------------

void CEqConsoleInput::Init()
{
	const KVSection& consoleSettings = g_eqCore->GetConfig().Get("Console");

	EqStringRef consoleFontName = "console";
	consoleSettings.Get("Font").GetValues(consoleFontName);

	m_font = g_fontCache->GetFont(consoleFontName, 16);
	consoleSettings.Get("Enable").GetValues(m_enabled);
	consoleSettings.Get("FontScale").GetValues(m_fontScale);
}

void CEqConsoleInput::Shutdown()
{
}

void CEqConsoleInput::BeginFrame()
{
}

void CEqConsoleInput::EndFrame(int width, int height, float frameTime, IGPURenderPassRecorder* rendPassRecorder)
{
	if (!m_visible)
		return;

	if (m_showConsole)
	{
		int conHeight = con_size.GetFloat() * height;
		if (conHeight < 400)
			conHeight = maMin(height, 400);

		maIntRect consoleViewport(64, 26, width - 64, conHeight - 26);
		DrawSelf(consoleViewport, frameTime, rendPassRecorder);
	}

	FontStyleParam versionTextStl;
	versionTextStl.styleFlag = TEXT_STYLE_SHADOW | TEXT_STYLE_FROM_CAP;
	versionTextStl.align = TEXT_ALIGN_HCENTER;
	versionTextStl.textColor = ColorRGBA(1, 1, 1, 0.5f);
	versionTextStl.scale = m_fontScale;

	m_font->SetupRenderText(CONSOLE_ENGINEVERSION_STR, maVec2(width / 2, height - m_fontScale - 25.0f), versionTextStl, rendPassRecorder);
}

void CEqConsoleInput::AddAutoCompletion(EqStringRef name, EqStringRef commaSeparatedArgs)
{
	const int foundIdx = arrayFindIndexF(m_customAutocompletion, [name](const ConAutoCompletion& comp) {
		return comp.name.CompareCaseIns(name) == 0;
	});

	// append
	if (foundIdx != -1)
	{
		Array<EqString> newList(PP_SL);
		StringSplit(commaSeparatedArgs, ",", newList);

		Array<EqString>& args = m_customAutocompletion[foundIdx].args;
		args.reserve(args.numElem() + newList.numElem());
		for(EqString& newStr : newList)
			args.append(std::move(newStr));
		return;
	}

	ConAutoCompletion& newItem = m_customAutocompletion.append();
	newItem.name = name;
	StringSplit(commaSeparatedArgs, ",", newItem.args);
}

void CEqConsoleInput::DelText(int start, int len)
{
	if(uint(start+len) > m_inputText.Length())
		return;

	m_inputText.Remove(start,len);
	ASSERT(m_inputText.IsValid());
	OnTextUpdate();
}

void CEqConsoleInput::InsText(const char* text,int pos)
{
	m_inputText.Insert(text, pos);
	ASSERT(m_inputText.IsValid());
	OnTextUpdate();
}

void CEqConsoleInput::SetText(const char* text, bool quiet /*= false*/)
{
	m_inputText = text;
	m_cursorPos = m_startCursorPos = m_inputText.Length();

	if (!quiet)
		OnTextUpdate();
}

bool CEqConsoleInput::DelSelection()
{
	if (m_startCursorPos == m_cursorPos)
		return false;

	const int selStart = maMin(m_startCursorPos, m_cursorPos);
	const int selEnd = maMax(m_startCursorPos, m_cursorPos);

	m_cursorPos = m_startCursorPos = selStart;
	DelText(selStart, selEnd - selStart);
	return true;
}

void CEqConsoleInput::TypeChar(char ch)
{
	DelSelection();

	const char chr[2]{ ch, 0 };
	InsText(chr, m_cursorPos++);
	m_startCursorPos = m_cursorPos;
}

void DrawAlphaFilledRectangle(const maRect &rect, const ColorRGBA &color1, const ColorRGBA &color2, IGPURenderPassRecorder* rendPassRecorder)
{
	const maVec2 r0[] = { MAKE_QUAD(rect.leftTop.x, rect.leftTop.y,rect.leftTop.x, rect.rightBottom.y, -1) };
	const maVec2 r1[] = { MAKE_QUAD(rect.rightBottom.x, rect.leftTop.y,rect.rightBottom.x, rect.rightBottom.y, -1) };
	const maVec2 r2[] = { MAKE_QUAD(rect.leftTop.x, rect.rightBottom.y,rect.rightBottom.x, rect.rightBottom.y, -1) };
	const maVec2 r3[] = { MAKE_QUAD(rect.leftTop.x, rect.leftTop.y,rect.rightBottom.x, rect.leftTop.y, -1) };

	// draw all rectangles with just single draw call
	CMeshBuilder meshBuilder(g_matSystem->GetDynamicMesh());

	MatSysDefaultRenderPass defaultRenderPass;
	defaultRenderPass.blendMode = SHADER_BLEND_TRANSLUCENT;

	RenderDrawCmd drawCmd;
	drawCmd.SetMaterial(g_matSystem->GetDefaultMaterial());

	meshBuilder.Begin(PRIM_TRIANGLE_STRIP);
		// put main rectangle
		meshBuilder.Color4fv(color1);
		meshBuilder.Quad2(rect.GetLeftBottom(), rect.GetRightBottom(), rect.GetLeftTop(), rect.GetRightTop());

		// put borders
		meshBuilder.Color4fv(color2);
		meshBuilder.Quad2(r0[0], r0[1], r0[2], r0[3]);
		meshBuilder.Quad2(r1[0], r1[1], r1[2], r1[3]);
		meshBuilder.Quad2(r2[0], r2[1], r2[2], r2[3]);
		meshBuilder.Quad2(r3[0], r3[1], r3[2], r3[3]);
	if(meshBuilder.End(drawCmd))
		g_matSystem->SetupDrawCommand(drawCmd, RenderPassContext(rendPassRecorder, &defaultRenderPass));
}

// offset from the line top to the text position of TEXT_STYLE_FROM_CAP, centers the text from the cap line
// to the bottom of the descenders in the line
static float conLineTextOffset(IEqFont* font, const FontStyleParam& style)
{
	const float lineHeight = font->GetLineHeight(style);
	const float descent = lineHeight - font->GetBaselineOffs(style);
	return maFloor((lineHeight - font->GetCapHeight(style) - descent) * 0.5f);
}

#ifdef EXTENDED_DEVELOPER_CONSOLE
// appends the text to the output with line breaks that keep it in maxWidth, returns the number of lines.
// lineWidth is the width of the text that is already on the first line
static int conWrapText(IEqFont* font, const FontStyleParam& style, const EqStringRef text, float maxWidth, float lineWidth, EqString& output)
{
	int numLines = 1;
	int lineStart = 0;
	int lastSpace = -1;

	auto breakLine = [&](int lineEnd, int nextStart) {
		output.Append(text.Mid(lineStart, lineEnd - lineStart));
		output.Append('\n');
		lineStart = nextStart;
		lastSpace = -1;
		lineWidth = 0.0f;
		++numLines;
	};

	for (int i = 0; i < text.Length(); ++i)
	{
		const char ch = text[i];
		if (ch == '\n')
		{
			breakLine(i, i + 1);
			continue;
		}

		if (ch == ' ')
			lastSpace = i;

		lineWidth += font->GetStringWidth(text.ToCString() + i, style, 1);
		if (lineWidth <= maxWidth || i == lineStart && ch != ' ')
			continue;

		// words that are longer than the line are broken at any character
		if (lastSpace != -1)
		{
			i = lastSpace;
			breakLine(i, i + 1);
		}
		else
		{
			breakLine(i, i);
			--i;
		}
	}
	output.Append(text.Mid(lineStart, text.Length() - lineStart));

	return numLines;
}
#endif // EXTENDED_DEVELOPER_CONSOLE

void CEqConsoleInput::DrawListBox(const maIntVec2& pos, int width, ArrayCRef<EqString> items, const char* tooltipText, int maxItems, int startItem, int& selection, IGPURenderPassRecorder* rendPassRecorder)
{
	FontStyleParam tooltipStyle;
	tooltipStyle.textColor = s_conHelpTextColor;
	tooltipStyle.styleFlag = TEXT_STYLE_FROM_CAP;
	tooltipStyle.scale = m_fontScale;

	FontStyleParam itemStyle(tooltipStyle);
	itemStyle.textColor = s_conListItemColor;

	FontStyleParam selectedItemStyle(itemStyle);
	selectedItemStyle.textColor = s_conListItemSelectedColor;

	const int linesToDraw = maMin(items.numElem() - startItem, maxItems);	// +1 because tooltip

	if (width == 0)
	{
		width = tooltipText ? m_font->GetStringWidth(tooltipText, tooltipStyle) : 35;

		for (int cnt = 0; cnt < linesToDraw; cnt++)
		{
			int itemIdx = cnt + startItem;
			width = maMax(width, (int)m_font->GetStringWidth(items[itemIdx], itemStyle));
		}

		width += m_font->GetStringWidth(" ", itemStyle);
	}

	const int tooltipLines = tooltipText ? 1 : 0;

	const int topDotsLines = startItem > 0;
	const int bottomDotsLines = (maxItems+startItem) < items.numElem();

	const int boxLines = linesToDraw + tooltipLines + topDotsLines + bottomDotsLines;

	const float tooltipLineHeight = m_font->GetLineHeight(tooltipStyle);
	const float itemLineHeight = m_font->GetLineHeight(itemStyle);
	const float textOffset = conLineTextOffset(m_font, itemStyle);

	maRect rect((float)pos.x, (float)pos.y, (float)(pos.x+width), (float)pos.y + boxLines * tooltipLineHeight + 2);
	DrawAlphaFilledRectangle(rect, s_conBackColor, s_conBorderColor, rendPassRecorder);

	const float linesTop = rect.GetLeftTop().y + 1;

	m_font->SetupRenderText(tooltipText, maVec2(rect.leftTop.x + 5, linesTop + textOffset), tooltipStyle, rendPassRecorder);

	if (topDotsLines)
		m_font->SetupRenderText("...", maVec2(rect.leftTop.x + 5, linesTop + textOffset + tooltipLineHeight * tooltipLines), tooltipStyle, rendPassRecorder);

	if (bottomDotsLines)
		m_font->SetupRenderText("...", maVec2(rect.leftTop.x + 5, linesTop + textOffset + tooltipLineHeight * (linesToDraw + topDotsLines + tooltipLines)), tooltipStyle, rendPassRecorder);


	// draw lines
	for (int cnt = 0; cnt < linesToDraw; cnt++)
	{
		const int itemIdx = cnt + startItem;
		const EqStringRef item = items[itemIdx];

		const float lineTop = linesTop + itemLineHeight * (cnt + tooltipLines + topDotsLines);

		if (IsInRectangle(m_mousePosition.x, m_mousePosition.y, pos.x, lineTop, rect.GetSize().x, itemLineHeight))
			selection = itemIdx;

		if (selection == itemIdx)
		{
			const Vertex2D selrect[] = { MAKE_QUAD_UVS((float)pos.x, lineTop, (float)(pos.x + width), lineTop + itemLineHeight, 0) };

			MatSysDefaultRenderPass defaultRender;
			defaultRender.blendMode = SHADER_BLEND_TRANSLUCENT;
			g_matSystem->SetupDrawDefaultUP(PRIM_TRIANGLE_STRIP, selrect, RenderPassContext(rendPassRecorder, &defaultRender));
		}

		m_font->SetupRenderText(item, maVec2(rect.leftTop.x + 5, lineTop + textOffset), (selection == itemIdx) ? selectedItemStyle : itemStyle, rendPassRecorder);
	}
}

void CEqConsoleInput::DrawFastFind(float x, float y, float w, IGPURenderPassRecorder* rendPassRecorder)
{
	FontStyleParam helpTextParams;
	helpTextParams.textColor = s_conHelpTextColor;
	helpTextParams.styleFlag = TEXT_STYLE_FROM_CAP | TEXT_STYLE_USE_TAGS;
	helpTextParams.scale = m_fontScale;

	FontStyleParam defaultValueTextParams;
	defaultValueTextParams.textColor = s_conInputTextColor;
	defaultValueTextParams.styleFlag = TEXT_STYLE_FROM_CAP;
	defaultValueTextParams.scale = m_fontScale;

	// draw history box
	if(m_histIndex != -1 && m_commandHistory.numElem())
	{
		int displayStart = 0;

		while (m_histIndex - displayStart > CON_SUGGESTIONS_MAX - 1)
			displayStart += CON_SUGGESTIONS_MAX;

		DrawListBox(maIntVec2(x,y), 0, m_commandHistory, "Last executed command: (cycle: Up/Down, press Enter to repeat)", CON_SUGGESTIONS_MAX, displayStart, m_histIndex, rendPassRecorder);
		return;
	}

#ifdef EXTENDED_DEVELOPER_CONSOLE
	if (!con_suggest.GetBool())
		return;

	// show command info
	if(m_fastfind_cmdbase)
	{
		const int cmdFlags = m_fastfind_cmdbase->GetFlags();

		EqString displayText;
		if (cmdFlags & CV_ARCHIVE) displayText.Append(" &#FFFE20;[ARCHIVE]&;");
		if (cmdFlags & CV_PROTECTED) displayText.Append(" &#FFFE20;[PROTECTED]&;");
		if (cmdFlags & CV_CHEAT) displayText.Append(" &#FFFE20;[CHEAT]&;");
		if (cmdFlags & CV_CLIENTCONTROLS) displayText.Append(" &#FFFE20;[CONTROLS]&;");
		displayText.Append(' ');

		const float maxTextWidth = w - x - 10;
		const int numDescLines = conWrapText(m_font, defaultValueTextParams, m_fastfind_cmdbase->GetDesc(), maxTextWidth, m_font->GetStringWidth(displayText, helpTextParams), displayText);
		int numLines = numDescLines;

		EqString valueText;
		if(m_fastfind_cmdbase->IsConVar())
		{
			const ConVar* conVar = static_cast<const ConVar*>(m_fastfind_cmdbase);

			EqString values = EqString::Format(" Current: %s\n Default: %s", conVar->GetString(), conVar->GetDefaultValue());
			if(conVar->HasClamp())
				values.Append(EqString::Format("\n Value in range [%g..%g]", conVar->GetMinClamp(), conVar->GetMaxClamp()));

			numLines += conWrapText(m_font, defaultValueTextParams, values, maxTextWidth, 0.0f, valueText);
		}

		const float lineHeight = m_font->GetLineHeight(helpTextParams);
		const float textY = y + 1 + conLineTextOffset(m_font, helpTextParams);

		// draw as autocompletion
		maRect rect(x,y,w,y + numLines * lineHeight + 2);
		DrawAlphaFilledRectangle(rect, s_conBackFastFind, s_conBorderColor, rendPassRecorder);

		m_font->SetupRenderText(displayText, maVec2(x + 5, textY), helpTextParams, rendPassRecorder);
		m_font->SetupRenderText(valueText, maVec2(x + 5, textY + lineHeight * numDescLines), defaultValueTextParams, rendPassRecorder);

		// draw autocompletion if available
		DrawAutoCompletion(x, rect.rightBottom.y, w, rendPassRecorder);
	}

	if(m_foundCmdList.numElem() >= CON_SUGGESTIONS_MAX)
	{
		maRect rect(x,y,w,y + m_font->GetLineHeight(helpTextParams) + 2 );
		DrawAlphaFilledRectangle(rect, s_conBackFastFind, s_conBorderColor, rendPassRecorder);

		// Set color
		m_font->SetupRenderText(EqString::Format("%d commands found (too many to show here)", m_foundCmdList.numElem()), maVec2(x + 5, y + 1 + conLineTextOffset(m_font, helpTextParams)), helpTextParams, rendPassRecorder);
	}
	else if(m_foundCmdList.numElem() > 0)
	{
		FontStyleParam variantsTextParams;
		variantsTextParams.styleFlag = TEXT_STYLE_FROM_CAP;
		variantsTextParams.scale = m_fontScale;

		const int numElemsToDraw = m_foundCmdList.numElem();

		Array<EqString> itemTexts(PP_SL);
		float listWidth = 35 * CMDLIST_SYMBOL_SIZE;
		for(const ConCommandBase* cmdBase : m_foundCmdList)
		{
			const bool hasAutoCompletion = cmdBase->HasVariants() || arrayFindIndexF(m_customAutocompletion, [cmdBase](const ConAutoCompletion& comp) {
				return comp.name.CompareCaseIns(cmdBase->GetName()) == 0;
			}) != -1;

			EqString& str = itemTexts.append();
			if(cmdBase->IsConVar())
				str = EqString::Format("%s [%s]", cmdBase->GetName(), static_cast<const ConVar*>(cmdBase)->GetString());
			else
				str = EqString::Format("%s ()", cmdBase->GetName());

			if(hasAutoCompletion)
				str.Append(" ->");

			listWidth = maMax(listWidth, m_font->GetStringWidth(str, variantsTextParams) + 10.0f);
		}

		// the command is searched only by the current statement
		EqString queryStr;
		GetCurrentInputText(queryStr);

		const float lineHeight = m_font->GetLineHeight(variantsTextParams);
		const float textOffset = conLineTextOffset(m_font, variantsTextParams);

		maRect rect(x,y,x+listWidth,y+numElemsToDraw*lineHeight+2);
		DrawAlphaFilledRectangle(rect, s_conBackFastFind, s_conBorderColor, rendPassRecorder);

		for(int i = 0; i < numElemsToDraw;i++)
		{
			const ConCommandBase* cmdBase = m_foundCmdList[i];

			bool bSelected = false;

			const float lineTop = y + 1 + i * lineHeight;
			const float textYPos = lineTop + textOffset;
			if(IsInRectangle(m_mousePosition.x,m_mousePosition.y,x,lineTop, rect.rightBottom.x-rect.leftTop.x,lineHeight) || m_cmdSelection == i)
			{
				const Vertex2D selrect[] = { MAKE_QUAD_UVS(x, lineTop, x+listWidth, lineTop + lineHeight, 0) };

				MatSysDefaultRenderPass defaultRender;
				defaultRender.blendMode = SHADER_BLEND_TRANSLUCENT;
				defaultRender.drawColor = maColor(1.0f, 1.0f, 1.0f, 0.8f);
				g_matSystem->SetupDrawDefaultUP(PRIM_TRIANGLE_STRIP, selrect, RenderPassContext(rendPassRecorder, &defaultRender));

				m_cmdSelection = i;

				bSelected = true;
			}

			ColorRGBA textColor = s_conListItemColor;
			if(cmdBase->IsConCommand())
				textColor = s_conListItem2Color;

			variantsTextParams.textColor = bSelected ? maVec4(0.1f, 0.1f, 0, 1) : textColor;;

			m_font->SetupRenderText(itemTexts[i], maVec2(x+5, textYPos), variantsTextParams, rendPassRecorder);

			const char* cstr = CString::SubStringCaseIns(cmdBase->GetName(), queryStr.ToCString());
			if (!cstr)
				continue;

			// Draw matching rectangle
			const int ofs = cstr - cmdBase->GetName();
			const int len = queryStr.Length();

			const float lookupStrStart = m_font->GetStringWidth(cmdBase->GetName(), variantsTextParams, ofs);
			const float lookupStrEnd = lookupStrStart + m_font->GetStringWidth(cmdBase->GetName()+ofs, variantsTextParams, len);

			const Vertex2D rectVerts[] = { MAKE_QUAD_UVS(x+5 + lookupStrStart, lineTop, x+5 + lookupStrEnd, lineTop + lineHeight, 0) };

			MatSysDefaultRenderPass defaultRender;
			defaultRender.blendMode = SHADER_BLEND_TRANSLUCENT;
			defaultRender.drawColor = maColor(1.0f, 1.0f, 1.0f, 0.3f);
			g_matSystem->SetupDrawDefaultUP(PRIM_TRIANGLE_STRIP, rectVerts, RenderPassContext(rendPassRecorder, &defaultRender));
		} // for i
	}
#endif // EXTENDED_DEVELOPER_CONSOLE
}

void CEqConsoleInput::ResetLogScroll()
{
	m_logScrollAccumTime = 0.0f;
	m_logScrollTime = 0.0f;
	m_logScrollDir = 0;
}

void CEqConsoleInput::OnTextUpdate()
{
	m_histIndex = -1;
	
	EqString inputText;
	GetCurrentInputText(inputText);

	// update command variants
	UpdateCommandAutocompletionList( inputText );

	// detect space and push variants
	const int spaceIdx = inputText.Find(" ");
	if(spaceIdx != -1)
	{
		EqString firstArguemnt( inputText.Left(spaceIdx) );
		m_fastfind_cmdbase = g_consoleCommands->FindBase( firstArguemnt );

		if(m_fastfind_cmdbase)
		{
			EqString nextArguemnt(inputText.Mid(spaceIdx + 1, inputText.Length() - (spaceIdx + 1)));
			UpdateVariantsList( nextArguemnt );
		}
		else
		{
			m_variantSelection = -1;
			m_variantList.clear(false);
		}
	}
	else
	{
		m_fastfind_cmdbase = nullptr;
	}
}

int CEqConsoleInput::GetCurrentInputText(EqString& str)
{
	int currentStatementStart = 0;

	while(true)
	{
		int nextStatementIdx = m_inputText.Find(";", false, currentStatementStart);

		if(nextStatementIdx == -1)
			break;

		currentStatementStart = nextStatementIdx+1;
	};

	while(currentStatementStart < m_inputText.Length() && m_inputText[currentStatementStart] == ' ')
		++currentStatementStart;

	str = m_inputText.Mid(currentStatementStart, m_inputText.Length() - currentStatementStart);

	return currentStatementStart;
}

bool CEqConsoleInput::AutoCompleteSelectVariant()
{
	EqString inputText;
	int currentStatementStart = GetCurrentInputText(inputText);

	if(m_fastfind_cmdbase && m_variantSelection != -1)
	{
		// remove from this position
		m_inputText.Remove(currentStatementStart, inputText.Length());
		m_inputText.Append(m_fastfind_cmdbase->GetName() + _Es(" \"") + m_variantList[m_variantSelection] + _Es("\""));

		m_cursorPos = m_startCursorPos = m_inputText.Length();
		OnTextUpdate();
		return true;
	}
	else if(m_foundCmdList.numElem() && m_cmdSelection != -1)
	{
		// remove from this position
		m_inputText.Remove(currentStatementStart, inputText.Length());
		m_inputText.Append(m_foundCmdList[m_cmdSelection]->GetName() + _Es(" "));

		m_cursorPos = m_startCursorPos = m_inputText.Length();
		OnTextUpdate();
		return true;
	}

	return false;
}

void CEqConsoleInput::AutoCompleteSuggestion()
{
	EqString inputText;
	const int currentStatementStart = GetCurrentInputText(inputText);

	int maxMatchingChars = -1;
	EqString matchingStr;

	if(m_fastfind_cmdbase)
	{
		if(m_variantList.numElem() == 1)
		{
			// remove from this position
			m_inputText.Remove(currentStatementStart, inputText.Length());
			m_inputText.Append(m_fastfind_cmdbase->GetName() + _Es(" ") + m_variantList[0]);

			m_cursorPos = m_startCursorPos = m_inputText.Length();
			OnTextUpdate();
			return;
		}

		EqString queryStr;

		const int spaceIdx = inputText.Find(" ");
		if(spaceIdx != -1)
			queryStr = inputText + spaceIdx + 1;

		for(int i = 0; i < m_variantList.numElem(); i++)
		{
			const int charIndex = m_variantList[i].Find(queryStr, true);
			if (charIndex == -1)
				continue;

			if(maxMatchingChars == -1)
			{
				matchingStr = m_variantList[i];
				maxMatchingChars = matchingStr.Length();
			}
			else
			{
				const int cmpLen = matchingStr.GetMathingChars( m_variantList[i] );
				if(cmpLen < maxMatchingChars)
				{
					matchingStr = matchingStr.Left(cmpLen);
					maxMatchingChars = cmpLen;
				}
			}
		}

		if (maxMatchingChars > queryStr.Length() && queryStr.CompareCaseIns(matchingStr))
		{
			m_inputText.Remove(currentStatementStart + spaceIdx+1, inputText.Length() - (spaceIdx+1));
			m_inputText.Append(matchingStr);
			m_cursorPos = m_startCursorPos = m_inputText.Length();

			OnTextUpdate();
			m_variantSelection = -1;
		}

		// multiple variants are trying to match string beginning
		bool anyFound = false;
		for (int i = m_variantSelection + 1; i < m_variantList.numElem(); i++)
		{
			const EqString& variant = m_variantList[i];
			const int charIndex = variant.Find(queryStr);
			if (charIndex == 0)
			{
				m_variantSelection = i;
				anyFound = true;
				break;
			}
		}

		if (!anyFound)
			m_variantSelection = -1;
	}
	else
	{
		// single variant just autocompletes
		if (m_foundCmdList.numElem() == 1)
		{
			// remove from this position
			m_inputText.Remove(currentStatementStart, inputText.Length());
			m_inputText.AppendFmt("%s ", m_foundCmdList[0]->GetName());

			m_cursorPos = m_startCursorPos = m_inputText.Length();
			OnTextUpdate();
			return;
		}

		// extending input string
		for (const ConCommandBase* cmdBase : m_foundCmdList)
		{
			const EqString conVarName(cmdBase->GetName());

			if (maxMatchingChars == -1)
			{
				matchingStr = conVarName;
				maxMatchingChars = matchingStr.Length();
			}
			else
			{
				const int cmpLen = matchingStr.GetMathingChars(conVarName);
				if (cmpLen < maxMatchingChars)
				{
					matchingStr = matchingStr.Left(cmpLen);
					maxMatchingChars = cmpLen;
				}
			}
		}

		// maximize text input
		if (maxMatchingChars > inputText.Length() && inputText.CompareCaseIns(matchingStr))
		{
			m_inputText.Remove(currentStatementStart, inputText.Length());
			m_inputText.Append(matchingStr);
			m_cursorPos = m_startCursorPos = m_inputText.Length();
			
			OnTextUpdate();
			m_cmdSelection = -1;
		}

		// multiple variants are trying to match string beginning
		bool anyFound = false;

		for (int i = m_cmdSelection + 1; i < m_foundCmdList.numElem(); i++)
		{
			const ConCommandBase* cmdBase = m_foundCmdList[i];
			const EqString conVarName(cmdBase->GetName());

			const int charIndex = conVarName.Find(inputText);
			if (charIndex == 0)
			{
				m_cmdSelection = i;
				anyFound = true;
				break;
			}
		}

		if (!anyFound)
			m_cmdSelection = -1;
	}
}

void CEqConsoleInput::ExecuteCurrentInput()
{
	MsgInfo("> %s\n", m_inputText.GetData());

	g_consoleCommands->ResetCounter();
	g_consoleCommands->SetCommandBuffer(m_inputText);

	Array<EqString> failedCmds(PP_SL);
	bool execStatus = g_consoleCommands->ExecuteCommandBuffer(nullptr, m_alternateHandler != nullptr, &failedCmds);
	bool hasFailed = failedCmds.numElem() > 0;

	if( (execStatus == false || hasFailed) && m_alternateHandler != nullptr)
	{
		hasFailed = !(*m_alternateHandler)(m_inputText);
		execStatus = true;
	}

	if(!execStatus)
		MsgError("Failed to execute '%s'\n",m_inputText.GetData());

	if(hasFailed)
	{
		for(int i = 0; i < failedCmds.numElem(); i++)
			MsgError( "Unknown command or variable: '%s'\n", failedCmds[i].ToCString() );
	}

	// Compare the last command with current and add history if needs
	if(m_commandHistory.numElem() > 0)
	{
		if(m_commandHistory.back().CompareCaseIns(m_inputText))
			m_commandHistory.append(m_inputText);
	}
	else
		m_commandHistory.append(m_inputText);
}

void CEqConsoleInput::UpdateCommandAutocompletionList(const EqStringRef queryStr)
{
	m_foundCmdList.clear();
	m_cmdSelection = -1;

	if (queryStr.Length() == 0)
		return;

	for(ConCommandBase* cmdBase : g_consoleCommands->GetAllCommands())
	{
		if (cmdBase->GetFlags() & CV_INVISIBLE)
			continue;

		if (_Es(cmdBase->GetName()).Find(queryStr) == -1)
			continue;

		m_foundCmdList.append(cmdBase);
	}
}

void CEqConsoleInput::UpdateVariantsList( const EqString& queryStr )
{
	if(!con_suggest.GetBool())
		return;

	m_variantSelection = -1;
	m_variantList.clear(false);

	Array<EqString> allAutoCompletion(PP_SL);
	for(const ConAutoCompletion& comp : m_customAutocompletion)
	{
		if(comp.name.CompareCaseIns(m_fastfind_cmdbase->GetName()))
			continue;

		allAutoCompletion.append(comp.args);
		break;
	}

	if( m_fastfind_cmdbase->HasVariants() )
		m_fastfind_cmdbase->GetVariants(allAutoCompletion, queryStr);

	// filter out the list
	for(EqString& arg : allAutoCompletion)
	{
		if(queryStr.Length() == 0 || arg.Find(queryStr) != -1)
			m_variantList.append(arg);
	}
}

void CEqConsoleInput::DrawAutoCompletion(float x, float y, float w, IGPURenderPassRecorder* rendPassRecorder)
{
	if(!(con_suggest.GetBool() && m_fastfind_cmdbase))
		return;

	if (m_variantList.isEmpty())
		return;

	int displayStart = 0;
	while (m_variantSelection - displayStart > CON_SUGGESTIONS_MAX - 1)
		displayStart += CON_SUGGESTIONS_MAX;

	DrawListBox(maIntVec2(x, y), 0, m_variantList, "Possible variants: ", CON_SUGGESTIONS_MAX, displayStart, m_variantSelection, rendPassRecorder);
}

void CEqConsoleInput::SetLastLine()
{
	CScopedMutex m(s_conInputMutex);
	m_logScrollPosition = maClamp(s_spewMessages.numElem() - m_maxLines, 0, s_spewMessages.numElem());
}

void CEqConsoleInput::AddToLinePos(int num)
{
	CScopedMutex m(s_conInputMutex);
	m_logScrollPosition = maClamp(m_logScrollPosition + num, 0, maMax(0, s_spewMessages.numElem() - 1));
}

void CEqConsoleInput::DrawSelf(const maIntRect& viewport, float frameTime, IGPURenderPassRecorder* rendPassRecorder)
{
	CScopedMutex m(s_conInputMutex);
	m_cursorTime -= frameTime;

	if(m_cursorTime < 0.0f)
	{
		m_cursorVisible = !m_cursorVisible;
		m_cursorTime = CURSOR_BLINK_TIME;
	}

	if (g_imGuiHost->IsImGuiItemsInFocus())
		m_cursorVisible = false;

	if (!m_logVisible)
		ResetLogScroll();

#ifdef EXTENDED_DEVELOPER_CONSOLE
	if(m_logScrollDir != 0)
	{
		const int maxScroll = maMax(0, s_spewMessages.numElem() - 1);
		m_logScrollAccumTime += frameTime;
		m_logScrollTime += frameTime;

		const float timeToReachMaxSpeed = 3.0f;
		const float scrollTimeStep = 0.005f;
		const float scrollTimeFactor = maMin(m_logScrollTime, timeToReachMaxSpeed) / timeToReachMaxSpeed;
		const float timeToScroll = (maPow(static_cast<double>(1.0f - scrollTimeFactor), 2.0) * 16.0f) * scrollTimeStep;

		if(m_logScrollAccumTime > timeToScroll)
		{
			const float deltaMultiplier = 1.0f + maPow(static_cast<double>(scrollTimeFactor), 8.0) * 8.0f;
			const int scrollDelta = m_logScrollDir * maFloor(static_cast<double>(deltaMultiplier));
			m_logScrollPosition = maClamp(m_logScrollPosition + scrollDelta, 0, maxScroll);
			m_logScrollAccumTime = 0.0f;
		}
	}
#endif // #ifdef EXTENDED_DEVELOPER_CONSOLE

	const maIntVec2 consolePos = viewport.leftTop;
	const maIntVec2 consoleSize = viewport.GetSize();

	const maRect inputTextEntryRect(consolePos.x, consolePos.y, consolePos.x + consoleSize.x, consolePos.y + 20);

	{
		const maVec2 inputTextPos(inputTextEntryRect.leftTop.x + 4, inputTextEntryRect.rightBottom.y - 6);

		FontStyleParam inputTextStyle;
		inputTextStyle.textColor = s_conInputTextColor;
		inputTextStyle.scale = m_fontScale;

		DrawAlphaFilledRectangle(inputTextEntryRect, s_conInputBackColor, s_conBorderColor, rendPassRecorder);
		m_font->SetupRenderText(CONSOLE_INPUT_STARTSTR + m_inputText, inputTextPos, inputTextStyle, rendPassRecorder);

		MatSysDefaultRenderPass defaultRender;
		defaultRender.blendMode = SHADER_BLEND_TRANSLUCENT;
		RenderPassContext defaultPassContext(rendPassRecorder, &defaultRender);

		const float inputGfxOfs = m_font->GetStringWidth(CONSOLE_INPUT_STARTSTR, inputTextStyle);
		const float cursorPosition = inputGfxOfs + m_font->GetStringWidth(m_inputText, inputTextStyle, m_cursorPos);

		// render selection
		if (m_startCursorPos != m_cursorPos)
		{
			const float selStartPosition = inputGfxOfs + m_font->GetStringWidth(m_inputText, inputTextStyle, m_startCursorPos);

			const Vertex2D rect[] = { MAKE_QUAD_UVS(inputTextPos.x + selStartPosition,
												inputTextPos.y - 10,
												inputTextPos.x + cursorPosition,
												inputTextPos.y + 4, 0) };

			defaultRender.drawColor = maColor(1.0f, 1.0f, 1.0f, 0.3f);
			g_matSystem->SetupDrawDefaultUP(PRIM_TRIANGLE_STRIP, rect, defaultPassContext);
		}

		// render cursor
		if (m_cursorVisible)
		{
			const Vertex2D rect[] = { MAKE_QUAD_UVS(inputTextPos.x + cursorPosition,
												inputTextPos.y - 10,
												inputTextPos.x + cursorPosition + 1,
												inputTextPos.y + 4, 0) };

			defaultRender.drawColor = color_white;
			g_matSystem->SetupDrawDefaultUP(PRIM_TRIANGLE_STRIP, rect, defaultPassContext);
		}
	}

#ifdef EXTENDED_DEVELOPER_CONSOLE
	if (m_logVisible)
	{
		maRect outputRectangle(
			(float)consolePos.x, 
			inputTextEntryRect.rightBottom.y + 26,
			(float)consolePos.x + consoleSize.x,
			(float)consolePos.y + consoleSize.y - inputTextEntryRect.leftTop.y);

		FontStyleParam outputTextStyle;
		outputTextStyle.scale = m_fontScale;

		DrawAlphaFilledRectangle(outputRectangle, s_conBackColor, s_conBorderColor, rendPassRecorder);

		const float outputLineHeight = m_font->GetLineHeight(outputTextStyle);

		m_maxLines = maFloor(static_cast<double>((float)consoleSize.y / outputLineHeight)) - 1;
		if (m_maxLines < -4)
			return;
		m_maxLines = (outputRectangle.GetSize().y / outputLineHeight) - 2;

		outputRectangle.leftTop.x += 5.0f;
		outputRectangle.leftTop.y += outputLineHeight;

		CRectangleTextLayoutBuilder rectLayout;
		rectLayout.SetRectangle(outputRectangle);
		outputTextStyle.layoutBuilder = &rectLayout;

		const int firstLine = m_logScrollPosition;
		const int maxLinesToRender = maMin(s_spewMessages.numElem(), firstLine + m_maxLines);
		for (int i = firstLine; i < maxLinesToRender; ++i)
		{
			const ConMessage& message = *s_spewMessages[i];

			// the font does not run the layout for an empty text, it is just an empty line
			int producedLines = 1;
			bool hasNotDrawnLines = false;
			if (message.text.Length() > 0)
			{
				outputTextStyle.textColor = s_spewColors[message.type];
				m_font->SetupRenderText(message.text, outputRectangle.leftTop, outputTextStyle, rendPassRecorder);

				producedLines = rectLayout.GetProducedLines();
				hasNotDrawnLines = rectLayout.HasNotDrawnLines();
			}

			outputRectangle.leftTop.y += outputLineHeight * producedLines;
			if (hasNotDrawnLines || i == maxLinesToRender-1 && i < s_spewMessages.numElem()-1)
			{
				FontStyleParam hasLinesStyle = outputTextStyle;
				hasLinesStyle.textColor = ColorRGBA(0.5f, 0.5f, 1.0f, 1.0f);
				hasLinesStyle.styleFlag = TEXT_STYLE_FROM_CAP;

				m_font->SetupRenderText(EqString::Format("-------- %d more messages below --------", s_spewMessages.numElem() - i - 1), 
					maVec2(outputRectangle.leftTop.x, outputRectangle.rightBottom.y - outputLineHeight + conLineTextOffset(m_font, hasLinesStyle)), hasLinesStyle, rendPassRecorder);
				break;
			}
		}
	}
#endif // EXTENDED_DEVELOPER_CONSOLE

	DrawFastFind(inputTextEntryRect.leftTop.x + 15, inputTextEntryRect.leftTop.y + 25, consoleSize.x - 128, rendPassRecorder);
}

void CEqConsoleInput::MousePos(const maVec2 &pos)
{
	m_mousePosition = pos;
}

bool CEqConsoleInput::KeyChar(const char* utfChar)
{
	if (!m_hostCursorActive)
		return false;

	if (!m_visible)
		return false;

	if (!m_showConsole)
		return true;

	if(!m_font)
		return false;

	// text of the key that is already typed by KeyPress. Other text comes from the numpad and screen keyboards
	if(m_keyTyped)
		return true;

	// only ASCII, bytes of other UTF-8 characters are not typed
	const int ch = (ubyte)utfChar[0];
	if(ch < 32 || ch > 126 || ch == '~' || ch == '`')
		return false;

	if(m_font->GetFontCharById(ch).advX == 0.0f)
		return false;

	TypeChar(ch);

	return true;
}

bool CEqConsoleInput::MouseEvent(const maVec2 &pos, int Button,bool pressed)
{
	if (!m_hostCursorActive)
		return false;

	if (!m_visible)
		return false;

	if (!m_showConsole)
		return true;

	if (pressed)
	{
		if (Button == MOU_B1)
		{
			AutoCompleteSelectVariant();
		}
	}

	return true;
}

bool CEqConsoleInput::MouseWheel(int hscroll, int vscroll)
{
	if (!m_hostCursorActive)
		return false;

	if (!m_visible)
		return false;

	if (m_logVisible)
		AddToLinePos(-vscroll * LOG_WHEEL_LINES);

	return true;
}

void CEqConsoleInput::SetLogVisible(bool bVisible)
{
	m_logVisible = bVisible;
	ResetLogScroll();
}

void CEqConsoleInput::SetVisible(bool bVisible)
{
	if(!m_enabled)
	{
		m_visible = false;
		return;
	}

	ResetLogScroll();

	m_visible = bVisible;

	if(!m_visible)
	{
		m_histIndex = -1;
	}
}

bool CEqConsoleInput::KeyPress(int key, bool pressed)
{
	// modifiers are tracked also while the console is hidden, a missed release would keep them pressed
	if (key == KEY_SHIFT)
		m_shiftModifier = pressed;
	else if (key == KEY_CTRL)
		m_ctrlModifier = pressed;

	if (!m_hostCursorActive)
		return false;

	if (!m_visible)
		return false;

	if (!m_showConsole)
		return true;

	if(pressed)
	{
		// the text can come after the key is released
		m_keyTyped = false;

		const int modState = SDL_GetModState();
		const char keyChar = conGetKeyChar(key, m_shiftModifier, (modState & KMOD_CAPS) != 0);
		if(con_forceLatinChars.GetBool() && keyChar && !m_ctrlModifier && !(modState & (KMOD_ALT | KMOD_GUI)))
		{
			TypeChar(keyChar);
			m_keyTyped = true;
			return true;
		}

		switch (key)
		{
			case KEY_BACKSPACE:
			case KEY_DELETE:
			{
				if(DelSelection())
					break;

				if(key == KEY_BACKSPACE)
				{
					if(m_cursorPos > 0)
					{
						m_cursorPos--;
						m_startCursorPos = m_cursorPos;

						DelText(m_cursorPos, 1);
						m_histIndex = -1;
					}
				}
				else
				{
					DelText(m_cursorPos, 1);
					m_histIndex = -1;
				}

				break;
			}
			case KEY_LEFTARROW:
			{
				m_cursorPos--;
				m_cursorPos = maMax(m_cursorPos, 0);

				if(!m_shiftModifier)	// drop secondary cursor position
					m_startCursorPos = m_cursorPos;

				break;
			}
			case KEY_RIGHTARROW:
			{
				m_cursorPos++;
				m_cursorPos = maMin(m_cursorPos, (int)m_inputText.Length());

				if(!m_shiftModifier)	// drop secondary cursor position
					m_startCursorPos = m_cursorPos;

				break;
			}
			case KEY_HOME:
				m_logScrollPosition = 0;
				break;
			case KEY_END:
				SetLastLine();
				break;
			case KEY_A:
				if(m_ctrlModifier)
				{
					m_cursorPos = m_inputText.Length();
					m_startCursorPos = 0;
				}
				break;
#ifdef PLAT_SDL
			case KEY_C:
				if(m_ctrlModifier)
				{
					if(m_startCursorPos != m_cursorPos)
					{
						const int selStart = maMin(m_startCursorPos, m_cursorPos);
						const int selEnd = maMax(m_startCursorPos, m_cursorPos);

						SDL_SetClipboardText( m_inputText.Mid(selStart, selEnd - selStart) );
					}
				}
				break;
			case KEY_X:
				if(m_ctrlModifier)
				{
					if(m_startCursorPos != m_cursorPos)
					{
						const int selStart = maMin(m_startCursorPos, m_cursorPos);
						const int selEnd = maMax(m_startCursorPos, m_cursorPos);

						SDL_SetClipboardText( m_inputText.Mid(selStart, selEnd - selStart) );
						DelSelection();
					}
				}
				break;
			case KEY_V:
				if(m_ctrlModifier)
				{
					char* clipBoardText = SDL_GetClipboardText();

					if (!clipBoardText)
						break;

					DelSelection();
					InsText(clipBoardText, m_cursorPos);
					m_cursorPos += CString::Length(clipBoardText);
					m_startCursorPos = m_cursorPos;

					SDL_free(clipBoardText);
				}
				break;
#endif // PLAT_SDL
			case KEY_ENTER:
				if (m_inputText.Length() > 0)
				{
					if(AutoCompleteSelectVariant())
						break;

					ExecuteCurrentInput();
				}
				else
				{
					if(m_histIndex != -1 && m_commandHistory.numElem())
					{
						SetText(m_commandHistory[m_histIndex]);
						m_histIndex = -1;
						break;
					}

					Msg("]\n");
				}

				SetText("");

				break;

			case KEY_TAB:
				{
					AutoCompleteSuggestion();
				}
				break;
#ifdef EXTENDED_DEVELOPER_CONSOLE
			case KEY_PGUP:
				m_logScrollDir = -1;
				break;
			case KEY_PGDN:
				m_logScrollDir = 1;
				break;
#endif // EXTENDED_DEVELOPER_CONSOLE
			case KEY_DOWNARROW: // FIXME: invalid indices
#ifdef EXTENDED_DEVELOPER_CONSOLE
				if(m_fastfind_cmdbase && m_variantList.numElem())
				{
					m_variantSelection++;
					m_variantSelection = maMin(m_variantSelection, m_variantList.numElem()-1);
					break;
				}
				else
				{
					if(m_foundCmdList.numElem())
					{
						m_cmdSelection++;
						m_cmdSelection = maMin(m_cmdSelection, m_foundCmdList.numElem()-1);
						break;
					}
				}
#endif // EXTENDED_DEVELOPER_CONSOLE
				if(!m_commandHistory.numElem())
					break;

				m_histIndex++;
				m_histIndex = maMin(m_histIndex, m_commandHistory.numElem()-1);

				if(m_commandHistory.numElem() > 0)
					SetText(m_commandHistory[m_histIndex], true);

				break;
			case KEY_UPARROW:
#ifdef EXTENDED_DEVELOPER_CONSOLE
				if(m_fastfind_cmdbase && m_variantList.numElem())
				{
					m_variantSelection--;
					m_variantSelection = maMax(m_variantSelection, 0);
					break;
				}
				else
				{
					if(m_foundCmdList.numElem())
					{
						m_cmdSelection--;
						m_cmdSelection = maMax(m_cmdSelection, 0);
						break;
					}
				}
#endif // EXTENDED_DEVELOPER_CONSOLE
				if(!m_commandHistory.numElem())
					break;

				if(m_histIndex == -1)
					m_histIndex = m_commandHistory.numElem();

				m_histIndex--;
				m_histIndex = maMax(m_histIndex, 0);

				if(m_commandHistory.numElem() > 0)
					SetText(m_commandHistory[m_histIndex], true);

				break;

			case KEY_ESCAPE:
				if(m_histIndex != -1)
					SetText("", true);

				m_histIndex = -1;
				m_startCursorPos = m_cursorPos;
				break;
		}
	}
	else
	{
		switch (key)
		{
			case KEY_PGUP:
			case KEY_PGDN:
				ResetLogScroll();
				break;
		}
	}

	return true;
}