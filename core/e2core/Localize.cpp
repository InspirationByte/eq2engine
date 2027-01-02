//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Equilibrium localization
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IDkCore.h"
#include "core/ICommandLine.h"
#include "core/IConsoleCommands.h"
#include "core/IFileSystem.h"
#include "core/ConVar.h"
#include "utils/KeyValues.h"
#include "Localize.h"

EXPORTED_INTERFACE(ILocalize, CLocalize);

static void languageChangeCb(ConVar* pVar, char const* pszOldValue)
{
	if (!CString::CompareCaseIns(pVar->GetString(), pszOldValue))
		return;

	if (!g_localizer->IsInitialized())
		return;

	g_localizer->SetLanguageName(pVar->GetString());
	g_localizer->ReloadLanguageFiles();
}
DECLARE_CVAR_CHANGE(language, "", languageChangeCb, "The language of the game", CV_UNREGISTERED | CV_ARCHIVE);

// language of the regional settings in the core config
static EqString localizeGetDefaultLanguage()
{
	EqString defaultLanguage = "English";

	const KVSection* regionalCfg = g_eqCore->GetConfig().FindSection("RegionalSettings", KV_FLAG_SECTION);
	if (regionalCfg)
		regionalCfg->Get("DefaultLanguage").GetValues(defaultLanguage);
	else
		Msg("Core config missing RegionalSettings section... force english!\n");

	return defaultLanguage;
}

static void localizeConvertSymbols(char* str, bool doNewline)
{
	char c = *str;
	char nextchar = *(str+1);

	while(nextchar != '\0')
	{
		c = *str;
		nextchar = *(str + 1);

		if(c == '\\')
		{
			switch(nextchar)
			{
				case 'n':
				{
					if(doNewline)
					{
						str[0] = ' ';
						str[1] = '\n';
						str++;
					}
					break;
				}
				case 't':
				{
					str[0] = ' ';
					str[1] = '\t';
					str++;
					break;
				}
			}
		}

		str++;
	}
}

//-------------------------------------------------------------------------------------------------

static void localizeReplaceStrFmt(EqWString& str)
{
	int found = 0;
	do {
		found = str.ReplaceSubstr(L"%s", L"%ls", false, found);
	} while (found != -1);
}

CLocToken::CLocToken(int fileIdx, const char* tok, const wchar_t* text)
	: m_token(tok)
	, m_text(text)
	, m_fileIdx(fileIdx)
{
	localizeReplaceStrFmt(m_text);
}

CLocToken::CLocToken(int fileIdx, const char* tok, const char* text)
	: m_token(tok)
	, m_fileIdx(fileIdx)
{
	AnsiUnicodeConverter(m_text, text);
	localizeReplaceStrFmt(m_text);
}

//-------------------------------------------------------------------------------------------------

CLocalize::CLocalize()
{
	g_eqCore->RegisterInterface(this);
}

CLocalize::~CLocalize()
{
	g_eqCore->UnregisterInterface<CLocalize>();
}

void CLocalize::Init()
{
	ConCommandBase::Register(&language);
	SetLanguageName(language.GetString());

	// no language in the user config: store the default one, so the menu shows it.
	// The change callback also loads the files added before Init, they had no language to load from
	if (*language.GetString() == '\0')
		language.SetValue(localizeGetDefaultLanguage());

	// add the copyright
	AddToken("INSCOPYRIGHT", L"\xa9 Inspiration Byte 2009-2025");
	AddTokensFile("core");
}

void CLocalize::Shutdown()
{
	ConCommandBase::Unregister(&language);
	m_tokens.clear(true);
	m_languageFilePrefixes.clear(true);
	m_freeSlots.clear(true);
}

void CLocalize::ReloadLanguageFiles()
{
	// only delete tokens which has been added by the files
	for (auto it = m_tokens.begin(); !it.atEnd(); ++it)
	{
		CLocToken& token = *it;
		if (token.m_fileIdx == -1)
			continue;

		// de-localize token
		token.m_text.Empty();
		AnsiUnicodeConverter(token.m_text, token.m_token);
	}

	for (int i = 0; i < m_languageFilePrefixes.numElem(); ++i)
		ParseLanguageFile(i, true);
	
	Msg("Language files reloaded: %d\n", m_languageFilePrefixes.numElem());
}

void CLocalize::SetLanguageName(const char* name)
{
	// first need to change localize path
	g_fileSystem->RemoveSearchPath("$LOCALIZE$");

	m_language = name;

	if (m_language.Length() == 0)
		m_language = localizeGetDefaultLanguage();

	// add localized path
	EqString localizedPath(g_fileSystem->GetCurrentGameDirectory() + _Es("_") + m_language);
	g_fileSystem->AddSearchPath("$LOCALIZE$", localizedPath);

	m_language = m_language.LowerCase();

	Msg("* Localize language '%s' set\n", m_language.ToCString());
}

const char* CLocalize::GetLanguageName() const
{
	return m_language.GetData();
}

void CLocalize::AddTokensFile(const char* pszFilePrefix)
{
	if (arrayFindIndex(m_languageFilePrefixes, EqStringRef(pszFilePrefix)) != -1)
	{
		ASSERT_FAIL("Localize: %s is already loaded", pszFilePrefix);
		return;
	}

	int langFileIdx = -1;
	if (m_freeSlots.numElem())
	{
		langFileIdx = m_freeSlots.popBack();
		m_languageFilePrefixes[langFileIdx] = pszFilePrefix;
	}
	else
		langFileIdx = m_languageFilePrefixes.append(pszFilePrefix);

	ParseLanguageFile(langFileIdx);
}


void CLocalize::RemoveTokensFile(const char* pszFilePrefix)
{
	const int fileIdx = arrayFindIndex(m_languageFilePrefixes, EqStringRef(pszFilePrefix));
	if (fileIdx == -1)
		return;

	// remove tokens assigned to the file
	for (auto it = m_tokens.begin(); !it.atEnd(); ++it)
	{
		if(it.value().m_fileIdx == fileIdx)
			m_tokens.remove(it);
	}

	m_languageFilePrefixes[fileIdx].Empty();
	m_freeSlots.append(fileIdx);
}

void CLocalize::ParseLanguageFile(int langFileIdx, bool reload)
{
	if (arrayFindIndex(m_freeSlots, langFileIdx) != -1)
		return;

	const EqString textFilePath = EqString::Format("resources/text_%s/%s.txt", GetLanguageName(), m_languageFilePrefixes[langFileIdx]);

	VSSize fileSize = 0;
	char* fileData = reinterpret_cast<char*>(g_fileSystem->GetFileBuffer(textFilePath, &fileSize));
	if (!fileData)
		return;

	char* fileStart = fileData;
	defer{
		PPFree(fileData);
	};

	// check for BOM and skip if needed
	{
		const ushort byteordermark = *((ushort*)fileStart);
		if (byteordermark == 0xbbef)
		{
			// skip this three byte bom
			fileStart += 3;
			fileSize -= 3;
		}
		else if (byteordermark == 0xfeff)
		{
			MsgError("%s: Only UTF-8 language files supported\n", textFilePath.ToCString());
			return;
		}
	}

	FixedArray<EqString, 2> currentTokens;

	KeyValues::Tokenizer(fileStart, fileSize, textFilePath, 1, [&](int line, const char* dataPtr, const char* sig, va_list args) {
		switch (*sig)
		{
		case 't':   // text token
		{
			if (currentTokens.isFull())
			{
				MsgError("%s:%d: token %s has extra text after it\n", textFilePath.ToCString(), line, currentTokens[0].ToCString());
				break;
			}
			const char* text = va_arg(args, char*);
			currentTokens.append(text);

			break;
		}
		case 'b': // break
		{
			if (currentTokens.numElem() == 2)
			{
				// Cannot add same one
				if (!reload && _FindToken(currentTokens[0]))
				{
					MsgWarning("Localization warning (%s): Token '%s' already registered\n", m_languageFilePrefixes[langFileIdx].ToCString(), currentTokens[0].ToCString());
					currentTokens.clear();
					break;
				}

				localizeConvertSymbols(currentTokens[1].GetData(), true);

				const int hash = StringId24(currentTokens[0], true);
				m_tokens.insert(hash, CLocToken(langFileIdx, currentTokens[0], currentTokens[1]));
			}

			currentTokens.clear();
			break;
		}
		}

		return KeyValues::KV_PARSE_RESUME;
	});
}

const ILocToken* CLocalize::AddToken(const char* token, const wchar_t* pszTokenString)
{
	if(token == nullptr || pszTokenString == nullptr)
		return nullptr;

	localizeConvertSymbols( (char*)pszTokenString, true );

	const int hash = StringId24(token, true);
	auto newIt = m_tokens.insert(hash, CLocToken(-1, token, pszTokenString));
	return &newIt.value();
}

const ILocToken* CLocalize::AddToken(const char* token, const char* pszUTF8TokenString)
{
	if(token == nullptr || pszUTF8TokenString == nullptr)
		return nullptr;

	localizeConvertSymbols( (char*)pszUTF8TokenString, true );

	const int hash = StringId24(token, true);
	auto newIt = m_tokens.insert(hash, CLocToken(-1, token, pszUTF8TokenString));
	return &newIt.value();
}

const wchar_t* CLocalize::GetTokenString(const char* pszToken, const wchar_t* pszDefaultToken) const
{
	const ILocToken* foundTok = GetToken(pszToken);

	if(!foundTok)
	{
		DevMsg(DEVMSG_LOCALE, "Localization warning - no text for token '%s'\n", pszToken);
	}

	return foundTok ? foundTok->GetText() : pszDefaultToken;
}

const ILocToken* CLocalize::GetToken( const char* pszToken ) const
{
	const ILocToken* foundTok = _FindToken(pszToken);

	if(!foundTok)
	{
		DevMsg(DEVMSG_LOCALE, "Localization warning - token '%s' not found\n", pszToken);
	}

	return foundTok;
}

const ILocToken* CLocalize::_FindToken( const char* pszToken ) const
{
	const int tokHash = StringId24(pszToken, true);
	auto it = m_tokens.find(tokHash);

	if (!it.atEnd())
		return &it.value();

	return nullptr;
}