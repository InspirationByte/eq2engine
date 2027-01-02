//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Recursive Key-Values system for configuration and other files
//				Implements JSON-like, but lightweight notation
//////////////////////////////////////////////////////////////////////////////////

// Core interface helper
#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "ds/MemoryStream.h"
#include "KeyValues.h"

constexpr EqStringRef s_szkKVValueTypes[] =
{
	"string",
	"int",
	"float",
	"bool",
	"section",		// sections
};
static_assert(KVPAIR_TYPES == elementsOf(s_szkKVValueTypes), "s_szkKVValueTypes does not match KVPAIR_TYPES");

EKVPairType KeyValues::ResolvePairType(const char* name)
{
	// check types
	for(int i = 0; i < KVPAIR_TYPES; i++)
	{
		if(s_szkKVValueTypes[i] == name)
			return (EKVPairType)i;
	}

	MsgError("invalid kvpair type '%s'\n", name);
	return KVPAIR_STRING;
}

// converts escape symbols to the characters
// returns new string length
int KeyValues::ReadProcessString( const char* pszStr, char* dest, int maxLength )
{
	// convert some symbols to special ones
	const char* ptr = pszStr;
	char* ptrTemp = dest;
	do
	{
		if(*ptr == '\\')
		{
			if(*(ptr+1) == '"')
			{
				*ptrTemp++ = '"';
				ptr++;
			}
			else if(*(ptr+1) == 'n')
			{
				*ptrTemp++ = '\n';
				ptr++;
			}
			else if(*(ptr+1) == 'r')
			{
				*ptrTemp++ = '\r';
				ptr++;
			}
			else if(*(ptr+1) == 't')
			{
				*ptrTemp++ = '\t';
				ptr++;
			}
			else
				*ptrTemp++ = *ptr;
		}
		else
			*ptrTemp++ = *ptr;

	}while(*ptr++ && (ptr - pszStr) < maxLength);

	// add nullptr
	*ptrTemp++ = 0;

	// copy string
	return ptrTemp - dest;
}

// section beginning / ending
#define KV_SECTION_BEGIN			'{'
#define KV_SECTION_END				'}'

#define KV_ARRAY_BEGIN				'['
#define KV_ARRAY_END				']'
#define KV_ARRAY_SEPARATOR			','

// string symbols
#define KV_STRING_BEGIN_END			'\"'
#define KV_STRING_NEWLINE			'\n'
#define KV_STRING_CARRIAGERETURN	'\r'

// commnent symbols
#define KV_COMMENT_SYMBOL			'/'
#define KV_RANGECOMMENT_BEGIN_END	'*'

#define KV_TYPE_VALUESYMBOL			':'
#define KV_BREAK					';'

#define KV_ESCAPE_SYMBOL			'\\'

#define KV_MULTILINE_PREFIX			'%'

#define KV_IDENT_BINARY				MAKECHAR4('B','K','V','S')

#define IsKVBufferEOF()				((pData - pszBuffer) > bufferSize-1)
#define IsKVArrayEndOrSeparator(c)	((c) == KV_ARRAY_SEPARATOR || (c) == KV_ARRAY_END)
#define IsKVWhitespace(c)			(CType::IsSpace(c) || (c) == KV_STRING_NEWLINE || (c) == KV_STRING_CARRIAGERETURN)

constexpr int KV_MAX_SECTION_DEPTH = 10;

//-----------------------------------------------------------------------------------------

KVPairValue::KVPairValue(KVSection& ownerSec)
	: ownerSec(ownerSec)
{

}

KVPairValue::~KVPairValue()
{
	if (sectionValue)
	{
		sectionValue->~KVSection();
		ownerSec.poolRef.sectionPool.deallocate(sectionValue);
	}
	sectionValue = nullptr;
}

void KVPairValue::SetFrom(const KVPairValue& from)
{
	type = from.type;

	SetStringValue( from.value );

	if (type == KVPAIR_INT)
		nValue = from.nValue;
	else if (type == KVPAIR_FLOAT)
		fValue = from.fValue;
	else if (type == KVPAIR_BOOL)
		bValue = from.bValue;
	else if (type == KVPAIR_SECTION)
	{
		ASSERT(from.sectionValue);

		if (sectionValue)
			sectionValue->Clear();
		else
			sectionValue = new(ownerSec.poolRef.sectionPool.allocate()) KVSection(ownerSec.poolRef);

		from.sectionValue->CopyTo(*sectionValue);
	}
}

// sets string value
void KVPairValue::SetStringValue(const char* pszValue, int len /* = -1*/)
{
	value.Assign(pszValue, len);
}

void KVPairValue::SetFromString( const char* pszValue )
{
	ASSERT(pszValue);

	if (sectionValue)
	{
		sectionValue->~KVSection();
		ownerSec.poolRef.sectionPool.deallocate(sectionValue);
	}
	sectionValue = nullptr;

	SetStringValue( pszValue );

	if(type == KVPAIR_INT)
		nValue = atoi( pszValue );
	else if(type == KVPAIR_FLOAT)
		fValue = (float)atof( pszValue );
	else if(type == KVPAIR_BOOL)
		bValue = atoi( pszValue ) > 0;
}

void KVPairValue::SetString(const char* value)
{
	SetStringValue(value);

	if(type == KVPAIR_INT)
		nValue = 0;
	else if(type == KVPAIR_FLOAT)
		fValue = 0;
	else if(type == KVPAIR_BOOL)
		bValue = 0;
}

void KVPairValue::SetInt(int value)
{
	char tempbuf[64];
	CString::PrintF(tempbuf, sizeof(tempbuf), "%d", value);

	SetStringValue(tempbuf);

	if (type == KVPAIR_INT)
		nValue = (int)value;
	else if (type == KVPAIR_FLOAT)
		fValue = value;
	else if (type == KVPAIR_BOOL)
		bValue = value > 0;
}

void KVPairValue::SetFloat(float value)
{
	char tempbuf[64];
	CString::PrintF(tempbuf, sizeof(tempbuf), "%g", value);

	SetStringValue(tempbuf);

	if (type == KVPAIR_INT)
		nValue = (int)value;
	else if (type == KVPAIR_FLOAT)
		fValue = value;
	else if (type == KVPAIR_BOOL)
		bValue = value > 0;
}

void KVPairValue::SetBool(bool value)
{
	char tempbuf[64];
	CString::PrintF(tempbuf, sizeof(tempbuf), "%d", value ? 1 : 0);

	SetStringValue(tempbuf);

	if (type == KVPAIR_INT)
		nValue = value ? 1 : 0;
	else if (type == KVPAIR_FLOAT)
		fValue = value ? 1.0f : 0.0f;
	else if (type == KVPAIR_BOOL)
		bValue = value;
}

const char* KVPairValue::GetString() const
{
	return value;
}

int KVPairValue::GetInt() const
{
	if (type == KVPAIR_INT)
		return nValue;
	else if (type == KVPAIR_FLOAT)
		return fValue;
	else if (type == KVPAIR_BOOL)
		return bValue ? 1 : 0;

	return atoi(value);
}

float KVPairValue::GetFloat() const
{
	if (type == KVPAIR_FLOAT)
		return fValue;
	else if (type == KVPAIR_INT)
		return nValue;
	else if (type == KVPAIR_BOOL)
		return bValue ? 1 : 0;

	return atof(value);
}

bool KVPairValue::GetBool() const
{
	if (type == KVPAIR_BOOL)
		return bValue;
	else if (type == KVPAIR_FLOAT)
		return fValue > 0.0f;

	return atoi(value) > 0;
}

//----------------------------------------------------------------------------------------------
// KEY (PAIR) BASE
//----------------------------------------------------------------------------------------------


KVSection::SectionPool::SectionPool(PPSourceLine sl)
	: sectionPool(sl)
	, valuePool(sl)
{
}

KVSection::KVSection()
	: pool(PP_SL)
	, poolRef(pool)
{
}

KVSection::KVSection(SectionPool& poolRef)
	: poolRef(poolRef)
{
}

KVSection::~KVSection()
{
	Clear();
}

void KVSection::Clear()
{
	ClearValues();

	for(KVSection* key : keys)
	{
		key->~KVSection();
		poolRef.sectionPool.deallocate(key);
	}
	keys.clear();
}

void KVSection::ClearValues()
{
	for (KVPairValue* val : values)
	{
		val->~KVPairValue();
		poolRef.valuePool.deallocate(val);
	}
	values.clear();
}

// sets section name
void KVSection::SetName(const char* pszName)
{
	name = pszName;
	nameHash = StringId24(name, true);
}

const char*	KVSection::GetName() const
{
	return name;
}

//-----------------------------------------------------------------------------------------

KVPairValue& KVSection::CreateValue()
{
	KVPairValue* val = new(poolRef.valuePool.allocate()) KVPairValue(*this);
	values.append(val);
	val->type = type;

	return *val;
}

KVSection& KVSection::CreateSectionValue()
{
	KVPairValue* val = new(poolRef.valuePool.allocate()) KVPairValue(*this);
	values.append(val);

	val->type = type;
	val->sectionValue = new(poolRef.sectionPool.allocate()) KVSection(poolRef);
	return *val->sectionValue;
}

KVSection* KVSection::Clone() const
{
	KVSection* newKey = PPNew KVSection();
	CopyTo(*newKey);

	return newKey;
}

void KVSection::CopyTo(KVSection& dest) const
{
	CopyValuesTo(dest);
	for(const KVSection* srcKey : keys)
	{
		KVSection& copyKey = dest.CreateSection(srcKey->name);
		srcKey->CopyTo(copyKey);
	}
}

void KVSection::CopyValuesTo(KVSection& dest) const
{
	dest.ClearValues();
	for(const KVPairValue* val : values)
		dest.AddValue(*val);
}

void KVSection::AddValue(const char* value)
{
	KVPairValue& val = CreateValue();
	val.SetString(value);
}

void KVSection::AddValue(int nValue)
{
	KVPairValue& val = CreateValue();
	val.SetInt(nValue);
}

void KVSection::AddValue(float fValue)
{
	KVPairValue& val = CreateValue();
	val.SetFloat(fValue);
}

void KVSection::AddValue(bool bValue)
{
	KVPairValue& val = CreateValue();
	val.SetBool(bValue);
}

void KVSection::AddValue(const maVec2& vecValue)
{
	AddValue(vecValue.x);
	AddValue(vecValue.y);
}

void KVSection::AddValue(const maVec3& vecValue)
{
	AddValue(vecValue.x);
	AddValue(vecValue.y);
	AddValue(vecValue.z);
}

void KVSection::AddValue(const maVec4& vecValue)
{
	AddValue(vecValue.x);
	AddValue(vecValue.y);
	AddValue(vecValue.z);
	AddValue(vecValue.w);
}

void KVSection::AddValue(const KVSection& section)
{
	const int numVal = values.numElem();

	KVPairValue& val = CreateValue();
	val.sectionValue = new(poolRef.sectionPool.allocate()) KVSection(poolRef);
	section.CopyTo(*val.sectionValue);
	val.sectionValue->SetName(EqString::Format("%d", numVal));
}

void KVSection::AddValue(const KVPairValue& value)
{
	KVPairValue& val = CreateValue();
	val.SetFrom(value);
}

//-----------------------------------------------------------------------------
// sets value
void KVSection::SetValue(const char* value, int idxAt)
{
	if(values.isEmpty())
		CreateValue();

	if(!values.inRange(idxAt))
		return;

	values[idxAt]->SetString(value);
}

void KVSection::SetValue(int nValue, int idxAt)
{
	if(values.isEmpty())
		CreateValue();

	if(!values.inRange(idxAt))
		return;

	values[idxAt]->SetInt(nValue);
}

void KVSection::SetValue(float fValue, int idxAt)
{
	if(values.isEmpty())
		CreateValue();

	if(!values.inRange(idxAt))
		return;

	values[idxAt]->SetFloat(fValue);
}

void KVSection::SetValue(bool bValue, int idxAt)
{
	if(values.isEmpty())
		CreateValue();

	if(!values.inRange(idxAt))
		return;

	values[idxAt]->SetBool(bValue);
}

void KVSection::SetValue(const maVec2& value, int idxAt)
{
	SetValue(value.x, idxAt++);
	SetValue(value.y, idxAt++);
}

void KVSection::SetValue(const maVec3& value, int idxAt)
{
	SetValue(value.x, idxAt++);
	SetValue(value.y, idxAt++);
	SetValue(value.z, idxAt++);
}

void KVSection::SetValue(const maVec4& value, int idxAt)
{
	SetValue(value.x, idxAt++);
	SetValue(value.y, idxAt++);
	SetValue(value.z, idxAt++);
	SetValue(value.w, idxAt++);
}

void KVSection::SetValue(const KVPairValue& value, int idxAt)
{
	if(values.isEmpty())
		CreateValue();

	if(!values.inRange(idxAt))
		return;

	values[idxAt]->SetFrom(value);
}

KVSection& KVSection::SetKey(const char* name, const char* value)
{
	KVSection* pPair = FindSection( name );
	if(!pPair)
		return AddKey(name, value);

	pPair->ClearValues();
	pPair->type = KVPAIR_STRING;
	pPair->AddValue(value);

	return *this;
}

KVSection& KVSection::SetKey(const char* name, int nValue)
{
	KVSection* pPair = FindSection( name );
	if(!pPair)
		return AddKey(name, nValue);

	// value setup
	pPair->ClearValues();
	pPair->type = KVPAIR_INT;
	pPair->AddValue(nValue);

	return *this;
}

KVSection& KVSection::SetKey(const char* name, float fValue)
{
	KVSection* pPair = FindSection( name );
	if(!pPair)
		return AddKey(name, fValue);

	// value setup
	pPair->ClearValues();
	pPair->type = KVPAIR_FLOAT;
	pPair->AddValue(fValue);

	return *this;
}

KVSection& KVSection::SetKey(const char* name, bool bValue)
{
	KVSection* pPair = FindSection( name );
	if(!pPair)
		return AddKey(name, bValue);

	// value setup
	pPair->ClearValues();
	pPair->type = KVPAIR_BOOL;
	pPair->AddValue(bValue);

	return *this;
}

KVSection& KVSection::SetKey(const char* name, const maVec2& value)
{
	KVSection* pPair = FindSection(name);
	if (!pPair)
		return AddKey(name, value);

	// value setup
	pPair->ClearValues();
	pPair->type = KVPAIR_FLOAT;
	pPair->AddValue(value);

	return *this;
}

KVSection& KVSection::SetKey(const char* name, const maVec3& value)
{
	KVSection* pPair = FindSection(name);
	if (!pPair)
		return AddKey(name, value);

	// value setup
	pPair->ClearValues();
	pPair->type = KVPAIR_FLOAT;
	pPair->AddValue(value);

	return *this;
}

KVSection& KVSection::SetKey(const char* name, const maVec4& value)
{
	KVSection* pPair = FindSection(name);
	if (!pPair)
		return AddKey(name, value);

	// value setup
	pPair->ClearValues();
	pPair->type = KVPAIR_FLOAT;
	pPair->AddValue(value);

	return *this;
}

KVSection& KVSection::AddKey(const char* name, const char* value)
{
	KVSection& pPair = CreateSection(name, nullptr, KVPAIR_STRING);
	pPair.AddValue(value);

	return *this;
}

KVSection& KVSection::AddKey(const char* name, int nValue)
{
	KVSection& pPair = CreateSection(name, nullptr, KVPAIR_INT);
	pPair.AddValue(nValue);

	return *this;
};

KVSection& KVSection::AddKey(const char* name, float fValue)
{
	KVSection& pPair = CreateSection(name, nullptr, KVPAIR_FLOAT);
	pPair.AddValue(fValue);

	return *this;
}

KVSection& KVSection::AddKey(const char* name, bool bValue)
{
	KVSection& pPair = CreateSection(name, nullptr, KVPAIR_BOOL);
	pPair.AddValue(bValue);

	return *this;
}

KVSection& KVSection::AddKey(const char* name, const maVec2& vecValue)
{
	KVSection& pPair = CreateSection(name, nullptr, KVPAIR_FLOAT);
	pPair.AddValue(vecValue);

	return *this;
}

KVSection& KVSection::AddKey(const char* name, const maVec3& vecValue)
{
	KVSection& pPair = CreateSection(name, nullptr, KVPAIR_FLOAT);
	pPair.AddValue(vecValue);

	return *this;
}

KVSection& KVSection::AddKey(const char* name, const maVec4& vecValue)
{
	KVSection& pPair = CreateSection(name, nullptr, KVPAIR_FLOAT);
	pPair.AddValue(vecValue);

	return *this;
}

//-------------------------------------------------------------------------------

// searches for section and returns default empty if none found
const KVSection& KVSection::Get(const char* pszName, int nFlags) const
{
	static KVSection emptySec{};
	return GetOrDefault(pszName, emptySec, nFlags);
}

const KVSection& KVSection::GetOrDefault(const char* pszName, const KVSection& defaultSec, int nFlags) const
{
	KVSection* section = FindSection(pszName, nFlags);
	if (!section)
		return defaultSec;
	return *section;
}

// searches for section
KVSection* KVSection::FindSection(const char* pszName, int nFlags) const
{
	const int hash = StringId24(pszName, true);

	for(KVSection* section : keys)
	{
		if((nFlags & KV_FLAG_SECTION) && section->keys.isEmpty())
			continue;

		if((nFlags & KV_FLAG_NOVALUE) && section->values.numElem() > 0)
			continue;

		if((nFlags & KV_FLAG_ARRAY) && section->values.numElem() <= 1)
			continue;

		if(section->nameHash == hash)
			return section;
	}

	return nullptr;
}

// adds new section
KVSection& KVSection::CreateSection( const char* pszName, const char* pszValue, EKVPairType pairType)
{
	KVSection* newSection = new(poolRef.sectionPool.allocate()) KVSection(poolRef);
	newSection->SetName(pszName);
	newSection->type = pairType;
	keys.append( newSection );

	if(pszValue != nullptr)
		newSection->AddValue(pszValue);

	return *newSection;
}

// adds a clone of the existing section. You should set it's name manually.
void KVSection::AddSection(const KVSection& section)
{
	KVSection& cloneSec = CreateSection(section.name);
	section.CopyTo(cloneSec);
}

// removes key base by name
void KVSection::RemoveSectionByName( const char* name, bool removeAll )
{
	const int strHash = StringId24(name, true);
	for (int i = 0; i < keys.numElem(); i++)
	{
		KVSection* key = keys[i];
		if (key->nameHash != strHash)
			continue;

		key->~KVSection();
		poolRef.sectionPool.deallocate(key);

		keys.removeIndex(i--);

		if (!removeAll)
			return;
	}
}

void KVSection::RemoveSection(const KVSection* sec)
{
	const int idx = arrayFindIndex(keys, sec);
	if (idx == -1)
		return;

	KVSection* key = keys[idx];

	key->~KVSection();
	poolRef.sectionPool.deallocate(key);

	keys.removeIndex(idx);
}

void KVSection::MergeFrom(const KVSection& base, bool recursive)
{
	for(const KVSection* src : base.keys)
	{
		KVSection& dst = CreateSection(src->name);
		src->CopyValuesTo(dst);

		// go to next in hierarchy
		if(recursive)
			dst.MergeFrom(*src, recursive);
	}
}

bool KVSection::Equals(const KVSection& other) const
{
	if (nameHash != other.nameHash || values.numElem() != other.values.numElem() || keys.numElem() != other.keys.numElem())
		return false;

	for (int i = 0; i < values.numElem(); ++i)
	{
		const KVPairValue& value = *values[i];
		const KVPairValue& otherValue = *other.values[i];
		if (value.sectionValue || otherValue.sectionValue)
		{
			if (!value.sectionValue || !otherValue.sectionValue || !value.sectionValue->Equals(*otherValue.sectionValue))
				return false;
		}
		else if (CString::Compare(value.GetString(), otherValue.GetString()))
		{
			return false;
		}
	}

	for (int i = 0; i < keys.numElem(); ++i)
	{
		if (!keys[i]->Equals(*other.keys[i]))
			return false;
	}
	return true;
}

// checkers
bool KVSection::IsSection() const
{
	return keys.numElem() > 0;
}

bool KVSection::IsArray() const
{
	return values.numElem() > 1;
}

bool KVSection::IsDefinition() const
{
	return values.isEmpty();
}

// counters and accessors
int	KVSection::KeyCount() const
{
	return keys.numElem();
}

const KVSection& KVSection::KeyAt(int idx) const
{
	return *keys[idx];
}

KVSection& KVSection::KeyAt(int idx)
{
	return *keys[idx];
}

int	KVSection::ValueCount() const
{
	return values.numElem();
}

const KVPairValue& KVSection::ValueAt(int idx) const
{
	return *values[idx];
}

KVPairValue& KVSection::ValueAt(int idx)
{
	return *values[idx];
}

void KVSection::SetType(int newType)
{
	type = (EKVPairType)newType;
}

int	KVSection::GetType() const
{
	return type;
}

//---------------------------------------------------------------------------------------------------------
// Iterators

KVKeyIterator::KVKeyIterator(const KVSection& section)
	: section(&section)
{
	// no need to rewind
}

KVKeyIterator::KVKeyIterator(const KVSection& section, const char* nameFilter, int searchFlags, int index)
	: section(&section)
	, nameHashFilter(nameFilter ? StringId24(nameFilter, true) : 0)
	, searchFlags(searchFlags)
	, index(index)
{
	Rewind();
}

KVKeyIterator::operator int() const
{
	return index;
}

KVKeyIterator::operator	const char* () const
{
	return section->keys[index]->GetName();
}

KVKeyIterator::operator KVSection& () const
{
	return *section->keys[index];
}

KVSection& KVKeyIterator::operator*() const
{
	return *section->keys[index];
}

void KVKeyIterator::operator++()
{
	do
	{
		++index;
	} while (!atEnd() && !IsValidItem());
}

bool KVKeyIterator::atEnd() const
{
	return section ? index >= section->keys.numElem() : true;
}

void KVKeyIterator::Rewind()
{
	index = 0;
	while (!atEnd() && !IsValidItem())
		++index;
}

bool KVKeyIterator::IsValidItem()
{
	if (!section)
		return false;

	const KVSection* current = section->keys[index];
	if ((searchFlags & KV_FLAG_SECTION) && current->keys.isEmpty())
		return false;

	if ((searchFlags & KV_FLAG_NOVALUE) && current->values.numElem() > 0)
		return false;

	if ((searchFlags & KV_FLAG_ARRAY) && current->values.numElem() <= 1)
		return false;

	if (nameHashFilter != 0 && nameHashFilter != current->nameHash)
		return false;

	return true;
}

KVKeyIterator KVKeyIterator::Init::end() const
{
	KVKeyIterator endIt;
	endIt.section = _initial.section;
	endIt.nameHashFilter = _initial.nameHashFilter;
	endIt.searchFlags = _initial.searchFlags;
	endIt.index = _initial.section ? _initial.section->KeyCount() : 0;
	return endIt;
}

//---------------------------------------------------------------------------------------------------------
// KEYVALUES API Functions
//---------------------------------------------------------------------------------------------------------

bool KeyValues::ParseText(const char* pszBuffer, VSSize bufferSize, KVSection& outSection, const char* pszFileName, int nStartLine)
{
	if (bufferSize < 0)
		bufferSize = CString::Length(pszBuffer);

	if (bufferSize == 0)
		return true;
	
	int version = 2;
	if(pszBuffer[0] == '$')
	{
		pszBuffer++;
		const char* lineStart = pszBuffer;
		while(!IsKVWhitespace(*pszBuffer))
		{
			pszBuffer++;
		}

		if(!strncmp("schema_kv3", lineStart, pszBuffer - lineStart))
			version = 3;
	}

	bool result = false;
	if(version == 3)
		result = ParseTextV3(pszBuffer, bufferSize, outSection, pszFileName, nStartLine);
	else
		result = ParseTextV2(pszBuffer, bufferSize, outSection, pszFileName, nStartLine);

	return result;
}

bool KeyValues::IsTextValid(const char* pszBuffer, VSSize bufferSize)
{
	int depth = 0;
	bool hasName = false;
	const bool result = Tokenizer(pszBuffer, bufferSize, nullptr, 0, [&](int line, const char* dataPtr, const char* sig, va_list& args) {
		switch (*sig)
		{
		case 't':
			hasName = true;
			break;
		case 'b':
			hasName = false;
			break;
		case 's':
			if (sig[1] == '+')
			{
				if (!hasName)
					return KV_PARSE_ERROR;
				++depth;
			}
			else if (dataPtr - pszBuffer < bufferSize)	// not the end of the text, where the tokenizer closes a section
				--depth;
			hasName = false;
			break;
		}
		return KV_PARSE_RESUME;
	});
	return result && depth == 0;
}

bool KeyValues::Tokenizer(const char* buffer, VSSize bufferSize, const char* fileName, int startLine, const KVTokenFunc tokenFunc)
{
	enum EParserMode
	{
		MODE_DEFAULT = 0,
		MODE_SKIP_COMMENT_SINGLELINE,
		MODE_SKIP_COMMENT_MULTILINE,

		MODE_OPEN_STRING,
		MODE_QUOTED_STRING,

		MODE_PARSE_ERROR_BREAK
	};

	EParserMode mode = MODE_DEFAULT;
	int curLine = startLine + 1;
	int lastModeStartLine = 0;

	char* firstLetter = nullptr;

	int sectionDepth = 0;

	char* dataPtr = (char*)buffer;
	auto tokenFuncWrap = [&](const char* sig, ...) -> EKVTokenState {
		va_list args;
		va_start(args, sig);
		const EKVTokenState result = tokenFunc(curLine, dataPtr, sig, args);
		va_end(args);
		return result;
	};

	for (; (dataPtr - buffer) < bufferSize; ++dataPtr)
	{
		const char c = *dataPtr;

		if(c == KV_STRING_NEWLINE)
			++curLine;

		if (c == 0)
			break;

		// check for beginning of the string
		switch (mode)
		{
			case MODE_DEFAULT:
			{
				EKVTokenState state = tokenFuncWrap("c");

				if (IsKVWhitespace(c))
					break;

				if (state == KV_PARSE_ERROR)
				{
					MsgError("'%s' (%d): unexpected '%c' while parsing\n", (fileName ? fileName : "buffer"), curLine, c);
					lastModeStartLine = curLine;
					mode = MODE_PARSE_ERROR_BREAK;
					break;
				}

				// while in skip mode we don't parse anything and let parser on top of it work
				if (state == KV_PARSE_SKIP)
					continue;

				if (c == KV_COMMENT_SYMBOL)
				{
					// we got comment symbol again
					if (*(dataPtr + 1) == KV_COMMENT_SYMBOL && mode != MODE_SKIP_COMMENT_MULTILINE)
					{
						mode = MODE_SKIP_COMMENT_SINGLELINE;
						lastModeStartLine = curLine;
						continue;
					}
					else if (*(dataPtr + 1) == KV_RANGECOMMENT_BEGIN_END && mode != MODE_SKIP_COMMENT_SINGLELINE)
					{
						mode = MODE_SKIP_COMMENT_MULTILINE;
						lastModeStartLine = curLine;
						++dataPtr; // also skip next char
						continue;
					}
					break;
				}
				else if (c == KV_SECTION_BEGIN)
				{
					++sectionDepth;
					state = tokenFuncWrap("s+", sectionDepth);

					if (state == KV_PARSE_ERROR)
					{
						MsgError("'%s' (%d): unexpected '%c' while parsing\n", (fileName ? fileName : "buffer"), curLine, c);
						lastModeStartLine = curLine;
						mode = MODE_PARSE_ERROR_BREAK;
						break;
					}
				}
				else if (c == KV_SECTION_END)
				{
					if (sectionDepth <= 0)
					{
						MsgError("'%s' (%d): unexpected '%c' while parsing\n", (fileName ? fileName : "buffer"), curLine, c);
						lastModeStartLine = curLine;
						mode = MODE_PARSE_ERROR_BREAK;
						break;
					}
					--sectionDepth;

					tokenFuncWrap("s-", sectionDepth);
				}
				else if (c == KV_STRING_BEGIN_END)
				{
					mode = MODE_QUOTED_STRING;
					lastModeStartLine = curLine;
					firstLetter = dataPtr + 1; // exclude quote
				}
				else if (c == KV_BREAK || c == 0)
				{
					tokenFuncWrap("b");
				}
				else if(!IsKVWhitespace(c))
				{
					mode = MODE_OPEN_STRING; // by default we always start from string
					lastModeStartLine = curLine;
					firstLetter = dataPtr;
				}
				break;
			}
			case MODE_SKIP_COMMENT_SINGLELINE:
			{
				if (c == KV_STRING_NEWLINE)
					mode = MODE_DEFAULT;
				break;
			}
			case MODE_SKIP_COMMENT_MULTILINE:
			{
				if (c == KV_RANGECOMMENT_BEGIN_END && *(dataPtr + 1) == KV_COMMENT_SYMBOL)
				{
					mode = MODE_DEFAULT;
					++dataPtr; // also skip next char
				}
				break;
			}
			case MODE_OPEN_STRING:
			{
				// trigger close on any symbol
				if (tokenFuncWrap("u") == KV_PARSE_BREAK_TOKEN || IsKVWhitespace(c) || c == KV_BREAK || c == KV_COMMENT_SYMBOL || c == KV_SECTION_BEGIN)
				{
					ASSERT(firstLetter);
					mode = MODE_DEFAULT;
				}

				if (mode != MODE_OPEN_STRING)
				{
					char tmp = *dataPtr;
					*dataPtr = 0;

					tokenFuncWrap("t", firstLetter);
					
					*dataPtr = tmp;
					--dataPtr; // open string - get back and parse character again
				}

				break;
			}
			case MODE_QUOTED_STRING:
			{
				// only trigger when on end
				if (c == KV_STRING_BEGIN_END && *(dataPtr - 1) != KV_ESCAPE_SYMBOL)
				{
					ASSERT(firstLetter);
					mode = MODE_DEFAULT;
				}

				if (mode != MODE_QUOTED_STRING)
				{
					const int stringLength = (int)(dataPtr - firstLetter);

					char* processedStringBuf = (char*)stackalloc(stringLength + 1);
					if (stringLength > 0)
						ReadProcessString(firstLetter, processedStringBuf, stringLength);
					else
						*processedStringBuf = 0;

					tokenFuncWrap("t", processedStringBuf);
				}
				break;
			}
		}

		if (mode == MODE_PARSE_ERROR_BREAK)
			break;
	}

	if (sectionDepth > 0)
	{
		MsgError("'%s' (%d): EOF unexpected (missing '%c')\n", (fileName ? fileName : "buffer"), lastModeStartLine, KV_SECTION_END);
		tokenFuncWrap("s-", --sectionDepth);
	}

	switch (mode)
	{
		case MODE_SKIP_COMMENT_MULTILINE:
			MsgError("'%s' (%d): EOF unexpected (missing '*/')\n", (fileName ? fileName : "buffer"), lastModeStartLine);
			break;
		case MODE_QUOTED_STRING:
			MsgError("'%s' (%d): EOF unexpected (missing '\"')\n", (fileName ? fileName : "buffer"), lastModeStartLine);
	}

	return (mode == MODE_DEFAULT);
}

//
// Parses the KeyValues section string buffer to the 'pParseTo'
//
bool KeyValues::ParseTextV2(const char* pszBuffer, VSSize bufferSize, KVSection& outSection, const char* pszFileName, int startLine)
{
	if (bufferSize == 0)
		return true;

	FixedArray<KVSection*, KV_MAX_SECTION_DEPTH> sectionStack;

	// add root section to the stack
	sectionStack.append(&outSection);

	KVSection* currentSection = nullptr;

	enum KV2BParserMode
	{
		MODE_DEFAULT = 0,

		MODE_MULTILINE_STRING_QUERY,
		MODE_MULTILINE_STRING,
	};

	KV2BParserMode mode = MODE_DEFAULT;
	const char* multiLineStringStart = nullptr;
	int multiLineSectionDepth = 0;

	Tokenizer(pszBuffer, bufferSize, pszFileName, startLine, [&](int line, const char* dataPtr, const char* sig, va_list args) {
		switch (*sig)
		{
			case 'c':
			{
				// character filtering
				const char c = *dataPtr;

				// not supporting arrays on KV2
				if (mode == MODE_DEFAULT)
				{
					// start parsing multi-line string
					if (!currentSection && c == KV_MULTILINE_PREFIX)
					{
						// we use query first because we have to read key name
						mode = MODE_MULTILINE_STRING_QUERY;
						multiLineSectionDepth = 0;
						return KV_PARSE_SKIP;
					}

					if (c == KV_ARRAY_SEPARATOR || c == KV_ARRAY_BEGIN || c == KV_ARRAY_END)
						return KV_PARSE_ERROR;
				}
				else if (mode == MODE_MULTILINE_STRING_QUERY)
				{
					if (c == KV_SECTION_BEGIN)
					{
						mode = MODE_MULTILINE_STRING;
						multiLineStringStart = dataPtr;
						++multiLineSectionDepth;
						return KV_PARSE_SKIP;
					}
				}
				else if (mode == MODE_MULTILINE_STRING)
				{
					if (c == KV_SECTION_BEGIN)
					{
						++multiLineSectionDepth;
					}
					if (c == KV_SECTION_END)
					{
						--multiLineSectionDepth;
						if (multiLineSectionDepth == 0)
						{
							const int stringLength = dataPtr - multiLineStringStart;

							// copy the value
							KVPairValue& newValue = currentSection->CreateValue();
							newValue.SetStringValue(multiLineStringStart + 1, stringLength - 1);

							multiLineStringStart = nullptr;
							mode = MODE_DEFAULT;
						}
					}
					return KV_PARSE_SKIP;
				}

				break;
			}
			case 's':
			{
				// increase/decrease section depth
				if (*(sig + 1) == '+')
				{
					if (currentSection == nullptr)
						return KV_PARSE_ERROR;

					sectionStack.append(currentSection);
					currentSection = nullptr;
				}
				else if (*(sig + 1) == '-')
				{
					sectionStack.popBack();
					currentSection = nullptr;
				}
				break;
			}
			case 't':
			{
				// text token
				const char* text = va_arg(args, const char*);

				if (!currentSection)
				{
					currentSection = &sectionStack.back()->CreateSection(text);
					currentSection->line = line;
				}
				else
				{
					currentSection->AddValue(text);
				}

				break;
			}
			case 'b':
			{
				// break
				currentSection = nullptr;
				break;
			}
		}
		return KV_PARSE_RESUME;
	});

	ASSERT(sectionStack.numElem() == 1);
	return true;
}

//
// Parses the V3 format of KeyValues into pParseTo
//
bool KeyValues::ParseTextV3(const char* pszBuffer, VSSize bufferSize, KVSection& outSection, const char* pszFileName, int startLine)
{
	if (bufferSize == 0)
		return true;

	FixedArray<KVSection*, KV_MAX_SECTION_DEPTH> sectionStack;

	// add root section to the stack
	sectionStack.append(&outSection);

	KVSection* currentSection = nullptr;

	EqString prevToken;
	enum KV3ParserMode
	{
		MODE_DEFAULT = 0,

		MODE_MULTILINE_STRING_QUERY,
		MODE_MULTILINE_STRING,

		MODE_VALUE_TYPE,
	};

	int arrayDepth = 0;

	KV3ParserMode mode = MODE_DEFAULT;
	const char* multiLineStringStart = nullptr;
	int multiLineSectionDepth = 0;

	Tokenizer(pszBuffer, bufferSize, pszFileName, startLine, [&](int line, const char* dataPtr, const char* sig, va_list args) {
		switch (*sig)
		{
			case 'c':
			{
				// character filtering
				const char c = *dataPtr;

				// not supporting arrays on KV2
				if (mode == MODE_DEFAULT)
				{
					// start parsing multi-line string
					if (!currentSection && c == KV_MULTILINE_PREFIX)
					{
						// we use query first because we have to read key name
						mode = MODE_MULTILINE_STRING_QUERY;
						return KV_PARSE_SKIP;
					}

					if (c == KV_TYPE_VALUESYMBOL)
						return KV_PARSE_SKIP;

					if (c == KV_ARRAY_BEGIN)
					{
						++arrayDepth;
						return KV_PARSE_SKIP;
					}

					if(arrayDepth == 0 && (c == KV_ARRAY_SEPARATOR || c == KV_ARRAY_END))
						return KV_PARSE_ERROR;
				}
				else if (mode == MODE_MULTILINE_STRING_QUERY)
				{
					if (c == KV_SECTION_BEGIN)
					{
						mode = MODE_MULTILINE_STRING;
						multiLineStringStart = dataPtr;
						++multiLineSectionDepth;
						return KV_PARSE_SKIP;
					}
				}
				else if (mode == MODE_MULTILINE_STRING)
				{
					if (c == KV_SECTION_BEGIN)
					{
						++multiLineSectionDepth;
					}
					if (c == KV_SECTION_END)
					{
						--multiLineSectionDepth;
						if (multiLineSectionDepth == 0)
						{
							const int stringLength = dataPtr - multiLineStringStart;

							// copy the value
							KVPairValue& newValue = currentSection->CreateValue();
							newValue.SetStringValue(multiLineStringStart + 1, stringLength - 1);

							multiLineStringStart = nullptr;
							mode = MODE_DEFAULT;
						}
					}

					return KV_PARSE_SKIP;
				}

				if (arrayDepth > 0)
				{
					if (c == KV_ARRAY_SEPARATOR)
					{
						// next item
						return KV_PARSE_SKIP;
					}

					if (c == KV_ARRAY_END)
					{
						--arrayDepth;
						return KV_PARSE_SKIP;
					}
				}

				break;
			}
			case 'u':
			{
				const char c = *dataPtr;

				if (mode == MODE_DEFAULT)
				{
					if (c == KV_TYPE_VALUESYMBOL)
					{
						mode = MODE_VALUE_TYPE;
						return KV_PARSE_BREAK_TOKEN;
					}
				}

				if (arrayDepth > 0)
				{
					if (c == KV_ARRAY_BEGIN)
						return KV_PARSE_ERROR;

					if (c == KV_SECTION_END || c == KV_ARRAY_SEPARATOR || c == KV_ARRAY_END)
						return KV_PARSE_BREAK_TOKEN;
				}

				break;
			}
			case 's':
			{
				// increase/decrease section depth
				if (*(sig + 1) == '+')
				{
					ASSERT(currentSection);

					if (arrayDepth > 0 && currentSection)
					{
						currentSection->type = KVPAIR_SECTION;
						sectionStack.append(&currentSection->CreateSectionValue());
					}
					else
						sectionStack.append(currentSection);

					currentSection = nullptr;

					//ASSERT(arrayDepth == 0);
				}
				else if (*(sig + 1) == '-')
				{
					if (arrayDepth == 0)
					{
						sectionStack.popBack();
						currentSection = nullptr;
					}
					else
						currentSection = sectionStack.popBack();
				}

				break;
			}
			case 't':
			{
				// text token
				const char* text = va_arg(args, const char*);

				if (arrayDepth == 0 && currentSection && currentSection->ValueCount() > 0)
					currentSection = nullptr;

				if (!currentSection)
				{
					currentSection = &sectionStack.back()->CreateSection(text);
					currentSection->line = line;
				}
				else
				{
					if (mode == MODE_VALUE_TYPE)
					{
						currentSection->type = ResolvePairType(text);
						mode = MODE_DEFAULT;
						return KV_PARSE_SKIP;
					}
					else
					{
						KVPairValue& value = currentSection->CreateValue();
						value.SetFromString(text);
					}
				}

				break;
			}
			case 'b':
			{
				// break
				currentSection = nullptr;
				break;
			}
		}
		return KV_PARSE_RESUME;
	});

	ASSERT(sectionStack.numElem() == 1);
	return sectionStack.front();
}

//
// Loads file and parses it as KeyValues into the 'pParseTo'
//
bool KeyValues::Parse(IFileStream* stream, KVSection& outSection)
{
	if (!stream)
		return false;

	CMemoryStream memBuffer(PPSourceLine::Make(stream->GetName(), 0));
	if (stream->GetType() == FS_TYPE_MEMORY)
	{
		CMemoryStream* memOpenStream = static_cast<CMemoryStream*>(stream);
		memBuffer.Open(FS_OPEN_READ, memOpenStream->GetBasePointer(), memOpenStream->GetSize());
	}
	else
	{
		memBuffer.Open(FS_OPEN_WRITE | FS_OPEN_READ, nullptr, stream->GetSize());
		memBuffer.AppendStream(stream);
		memBuffer.Seek(0, FS_SEEK_SET);
	}

	VSSize fileSize = memBuffer.GetSize();
	const char* _bufferStart = (const char*)memBuffer.GetBasePointer();
	ushort byteordermark = *((ushort*)_bufferStart);

	bool isBinary = false;
	if (byteordermark == 0xbbef)
	{
		// skip this three byte bom
		_bufferStart += 3;
		fileSize -= 3;
		outSection.unicode = true;
	}
	else if (byteordermark == 0xfeff)
	{
		ASSERT(!"Only UTF-8 keyvalues supported!!!");
		return false;
	}
	else
	{
		uint ident = *((uint*)_bufferStart);

		// it's assuming UTF8 when using binary format
		if (ident == KV_IDENT_BINARY)
		{
			isBinary = true;
			outSection.unicode = true;
		}
	}

	// file is empty or read BOM and
	if (fileSize <= 0)
		return true;

	// load as stream
	bool result = false;
	if (isBinary)
		result = ParseBinary(&memBuffer, outSection);
	else
		result = ParseText(_bufferStart, fileSize, outSection, stream->GetName(), 0);

	return result;
}

// DEPRECATED
bool KV_LoadFromFile( const char* pszFileName, int nSearchFlags, KVSection& outSection )
{
	CMemoryStream buffer(PPSourceLine::Make(pszFileName, 0));
	{
		IFileStreamPtr file = g_fileSystem->Open(pszFileName, FS_OPEN_READ, nSearchFlags);
		if (!file)
		{
			DevMsg(1, "Can't open key-values file '%s'\n", pszFileName);
			return false;
		}
		buffer.Open(FS_OPEN_WRITE | FS_OPEN_READ, nullptr, file->GetSize());
		buffer.AppendStream(file);
		buffer.Seek(0, FS_SEEK_SET);
	}

	const bool result = KeyValues::Parse(&buffer, outSection);
	if (result)
		outSection.SetName(fnmPathStripPath(pszFileName));

	return result;
}


//-----------------------------------------------------------------------------------------------------
// BINARY

struct kvbin_value_s
{
	int type;	// EKVPairType

	union
	{
		int		nValue;		// treat as string length if KVPAIR_STRING
		bool	bValue;
		float	fValue;
	};

	// string is written next after the value struct
};

ALIGNED_TYPE(kvbin_value_s,4) kvbin_value_t;

struct kvbin_hdr
{
	int		ident;	// it must be identified by KV_IDENT_BINARY

	int		type;	// EKVPairType
	int		keyCount;

	ushort	valueCount;
	ushort	nameLen;

	// next after section header:
	// - name
	// - values
	// - nested key bases
};

// binary data may come from another process (network messages), so every size is checked
// against the rest of the stream before it is read
static constexpr int KV_BINARY_MAX_DEPTH = 64;
static constexpr int KV_BINARY_STACK_STRING = 1024;

static bool kvBinaryCanRead(IFileStream* stream, VSSize size)
{
	return size >= 0 && stream->GetSize() - stream->Tell() >= size;
}

bool KeyValues::ReadBinaryValue(IFileStream* stream, KVSection& outSection, int depth)
{
	kvbin_value_t binValue;
	if (!kvBinaryCanRead(stream, sizeof(binValue)))
		return false;
	stream->Read(&binValue, 1, sizeof(binValue));

	if(binValue.type == KVPAIR_STRING)
	{
		// int value as string length
		if (!kvBinaryCanRead(stream, binValue.nValue))
			return false;

		const bool onHeap = binValue.nValue >= KV_BINARY_STACK_STRING;
		char* strVal = onHeap ? static_cast<char*>(PPAlloc(binValue.nValue + 1)) : static_cast<char*>(stackalloc(binValue.nValue + 1));
		defer{
			if (onHeap)
				PPFree(strVal);
		};

		stream->Read(strVal, 1, binValue.nValue);
		strVal[binValue.nValue] = '\0';

		outSection.AddValue(strVal);
	}
	else if(binValue.type == KVPAIR_INT)
	{
		outSection.AddValue(binValue.nValue);
	}
	else if(binValue.type == KVPAIR_FLOAT)
	{
		outSection.AddValue(binValue.fValue);
	}
	else if(binValue.type == KVPAIR_BOOL)
	{
		outSection.AddValue(binValue.bValue);
	}
	else if(binValue.type == KVPAIR_SECTION)
	{
		KVSection& parseSec = outSection.CreateSectionValue();
		return KeyValues::ParseBinarySection(stream, parseSec, depth + 1);
	}
	else
	{
		return false;
	}

	return true;
}

// reads binary section
bool KeyValues::ParseBinary(IFileStream* stream, KVSection& outSection)
{
	if (ParseBinarySection(stream, outSection, 0))
		return true;

	MsgError("KeyValues::ParseBinary - invalid or truncated data\n");
	return false;
}

bool KeyValues::ParseBinarySection(IFileStream* stream, KVSection& outSection, int depth)
{
	if (depth > KV_BINARY_MAX_DEPTH)
		return false;

	kvbin_hdr binBase;
	if (!kvBinaryCanRead(stream, sizeof(binBase)))
		return false;
	stream->Read(&binBase, 1, sizeof(binBase));

	if(binBase.ident != KV_IDENT_BINARY || binBase.keyCount < 0)
		return false;

	if (binBase.type < KVPAIR_STRING || binBase.type >= KVPAIR_TYPES)
		return false;

	if (!kvBinaryCanRead(stream, binBase.nameLen))
		return false;

	// read name after section header
	char* nameTemp = (char*)stackalloc(binBase.nameLen+1);
	stream->Read(nameTemp, 1, binBase.nameLen);
	nameTemp[binBase.nameLen] = '\0';

	outSection.SetName(nameTemp);
	outSection.type = (EKVPairType)binBase.type;

	outSection.unicode = true; // binary is always as unicode UTF8
	
	// read values if we have any
	for(int i = 0; i < binBase.valueCount; i++)
	{
		if (!ReadBinaryValue(stream, outSection, depth))
			return false;
	}

	// read nested sections as well
	for(int i = 0; i < binBase.keyCount; i++)
	{
		KVSection& parseSec = outSection.CreateSection(nullptr);
		if (!KeyValues::ParseBinarySection(stream, parseSec, depth + 1))
			return false;
	}

	return true;
}

// writes KV value to the binary stream
void KeyValues::WriteValueBinary(IFileStream* outStream, const KVPairValue& value)
{
	kvbin_value_t binValue;
	memset(&binValue, 0, sizeof(binValue));
	binValue.type = value.type;

	if(binValue.type == KVPAIR_STRING)
		binValue.nValue = value.value.Length(); // store string length
	else if(binValue.type == KVPAIR_INT)
		binValue.nValue = value.nValue;
	else if(binValue.type == KVPAIR_FLOAT)
		binValue.fValue = value.fValue;
	else if(binValue.type == KVPAIR_BOOL)
		binValue.bValue = value.bValue;

	// store header
	outStream->Write(&binValue, 1, sizeof(binValue));
	
	if(binValue.type == KVPAIR_STRING)
	{
		// store the string
		outStream->Write(value.value, 1, binValue.nValue);
	}
	else if(binValue.type == KVPAIR_SECTION)
	{
		// store section after the binary
		WriteBinary(outStream, *value.sectionValue);
	}
}

// writes section to the binary stream
void KeyValues::WriteBinary(IFileStream* outStream, const KVSection& base)
{
	kvbin_hdr binBase;
	memset(&binBase, 0, sizeof(binBase));

	binBase.ident = KV_IDENT_BINARY;
	binBase.keyCount = base.keys.numElem();
	binBase.valueCount = base.values.numElem();
	binBase.type = base.type;
	binBase.nameLen = base.name.Length();

	// write header to the stream
	outStream->Write(&binBase, 1, sizeof(binBase));

	// write base name
	outStream->Write(base.name, 1, binBase.nameLen);

	// write each value of key base
	for(int i = 0; i < binBase.valueCount; i++)
		WriteValueBinary(outStream, *base.values[i]);
	
	// then write each subkey of this key recursively... pretty simple, huh?
	for(int i = 0; i < binBase.keyCount; i++)
		WriteBinary(outStream, *base.keys[i]);
}

//----------------------------------------------------------------------------------------------

//
// Detects the need for string quoting (very necessary for keys)
//
bool UTIL_StringNeedsQuotes( const char* pszString )
{
	char const* pLetter = pszString;

	int length = 0;

	// Check the entire string
	while (*pLetter != 0)
	{
		if(IsKVWhitespace(*pLetter))
			return true;

		switch (*pLetter)
		{
			case KV_SECTION_BEGIN:
			case KV_SECTION_END:

			case KV_ARRAY_BEGIN:
			case KV_ARRAY_END:
			case KV_ARRAY_SEPARATOR:
			case KV_TYPE_VALUESYMBOL:

			case KV_COMMENT_SYMBOL:
			//case KV_ESCAPE_SYMBOL:
			case KV_BREAK:
				return true;
			default:
				break;
		}

		length++;

		// commentary also must be quoted
		if(*pLetter == KV_COMMENT_SYMBOL)
		{
			if(*(pLetter+1) == KV_RANGECOMMENT_BEGIN_END || *(pLetter+1) == KV_COMMENT_SYMBOL)
				return true;
		}
		else if(*pLetter == KV_RANGECOMMENT_BEGIN_END)
		{
			if(*(pLetter+1) == KV_COMMENT_SYMBOL)
				return true;
		}

		pLetter++;
	}

	// always indicate empty strings
	if(length == 0)
		return true;

	return false;
}

//
// If string does need quotes it will be written with them
//
void KeyValues::WriteSelectQuotedString(IFileStream* out, const char* pszString)
{
	if( UTIL_StringNeedsQuotes( pszString ) )
		out->Print("\"%s\"", pszString);
	else
		out->Print("%s", pszString);
}

//
// counts the special characters
// used for KV_PreProcessStringValue to detect extra length of buffer
//
int KeyValues::CountSpecialSymbols(const char* pszStr)
{
	const char* ptr = pszStr;

	int specials_count = 0;

	do
	{
		if(*ptr == '"')
		{
			specials_count++;
		}
		else if(*ptr == '\n')
		{
			specials_count++;
		}
		else if(*ptr == '\t')
		{
			specials_count++;
		}
	}while(*ptr++);

	return specials_count + 1;
}

//
// converts some symbols to special ones
//
void KeyValues::PreProcessStringValue( char* out, const char* pszStr )
{
	const char* ptr = pszStr;
	char* temp = out;

	do
	{
		if(*ptr == '"')
		{
			*temp++ = '\\';
			*temp++ = *ptr;
		}
		else if(*ptr == '\n')
		{
			*temp++ = '\\';
			*temp++ = 'n';
		}
		else if(*ptr == '\t')
		{
			*temp++ = '\\';
			*temp++ = 't';
		}
		else
			*temp++ = *ptr;

	}while(*ptr++);

	// add null
	*temp++ = 0;
}

//-----------------------------------------------------------------------------------------------------

//
// Writes the pair value
//
void KeyValues::WriteValue(IFileStream* out, const KVPairValue& val, int depth)
{
	// write typed data
	if(val.type == KVPAIR_STRING)
	{
		const int numSpecial = CountSpecialSymbols(val.value);

		char* outValueString = (char*)PPAlloc(val.value.Length() + numSpecial + 1);
		PreProcessStringValue( outValueString, val.value );
		WriteSelectQuotedString( out, outValueString );
		//out->Print("\"%s\"", outValueString);

		PPFree( outValueString );
	}
	else if(val.type == KVPAIR_INT)
	{
		out->Print("%d", val.nValue);
	}
	else if(val.type == KVPAIR_FLOAT)
	{
		out->Print("%g", val.fValue);
	}
	else if(val.type == KVPAIR_BOOL)
	{
		out->Print("%d", val.bValue);
	}
	else if(val.type == KVPAIR_SECTION)
	{
		out->Print("%c", KV_SECTION_BEGIN);
		WriteToStreamV3(out, *val.sectionValue, depth+1, false);
		out->Print("%c", KV_SECTION_END);
	}
}

//
// Writes the pairbase recursively to the virtual stream
//
void KeyValues::WriteText(IFileStream* outStream, const KVSection& section, int nTabs, bool pretty)
{
	ASSERT(outStream != nullptr);

	char* tabs = (char*)stackalloc(nTabs);
	memset(tabs, 0, nTabs);

	int nTab = 0;

	if(pretty)
	{
		while(nTab < nTabs)
			tabs[nTab++] = '\t';
	}

	for(const KVSection* key : section.keys)
	{
		// add tabs
		if(pretty)
			outStream->Write(tabs, 1, nTabs);

		bool hasWroteValue = false;

		//
		// write key/value
		//
		{
			WriteSelectQuotedString(outStream, key->name);

			if(key->type != KVPAIR_SECTION)
			{
				for(int j = 0; j < key->ValueCount(); j++)
				{
					outStream->Print(" ");
					WriteValue(outStream, key->ValueAt(j), nTabs);
				}
				hasWroteValue = true;
			}
			else
				outStream->Print("; // section arrays not supported in V2\n");
		}

		//
		// write subsection
		//
		if( key->keys.numElem() )
		{
			if(pretty)
			{
				outStream->Print("\n");
				outStream->Write(tabs, 1, nTabs);
			}
			outStream->Print("%c\n", KV_SECTION_BEGIN);

			KeyValues::WriteText(outStream, *key, nTabs + 1, pretty);

			if(pretty)
				outStream->Write(tabs, 1, nTabs);

			outStream->Print("%c", KV_SECTION_END);
		}

		if(hasWroteValue)
			outStream->Print("%c\n", KV_BREAK);
	}
}

//
// Writes the pairbase values
//
void KeyValues::WriteValueV3( IFileStream* outStream, const KVSection& key, int nTabs)
{
	const int numValues = key.values.numElem();
	const bool isValueArray = numValues > 1;

	if(key.type != KVPAIR_STRING && key.type != KVPAIR_SECTION)
		outStream->Print(" %s%c ", s_szkKVValueTypes[key.type], KV_TYPE_VALUESYMBOL);
	else
		outStream->Print(" ");

	if(isValueArray)
		outStream->Print("%c ", KV_ARRAY_BEGIN);

	for(int j = 0; j < numValues; j++)
	{
		WriteValue(outStream, key.ValueAt(j), nTabs);

		// while array sepearator is not required, always add it
		if(j < numValues-1)
			outStream->Print("%c ", KV_ARRAY_SEPARATOR);
	}

	if(isValueArray)
		outStream->Print(" %c", KV_ARRAY_END);
}

//
// Writes the pairbase recursively to the virtual stream
//
void KeyValues::WriteToStreamV3(IFileStream* outStream, const KVSection& section, int nTabs, bool pretty)
{
	char* tabs = (char*)stackalloc(nTabs);
	memset(tabs, 0, nTabs);

	int nTab = 0;

	if(pretty)
	{
		while(nTab < nTabs)
			tabs[nTab++] = '\t';
	}

	const int numKeys = section.keys.numElem();
	int idx = 0;
	for(KVSection* key : section.keys)
	{
		// add tabs
		if(pretty)
			outStream->Write(tabs, 1, nTabs);

		//
		// write key/value
		//
		{
			WriteSelectQuotedString(outStream, key->name);
			WriteValueV3(outStream, *key, nTabs);
		}

		//
		// write subsection
		//
		if( key->IsSection() )
		{
			if(pretty)
			{
				outStream->Print("\n");
				outStream->Write(tabs, 1, nTabs);
			}

			outStream->Print("%c\n", KV_SECTION_BEGIN);

			KeyValues::WriteToStreamV3(outStream, *key, nTabs + 1, pretty);

			if(pretty)
				outStream->Write(tabs, 1, nTabs);

			outStream->Print("%c", KV_SECTION_END);
		}

		if(pretty)
			outStream->Print("\n");
		else if(idx < numKeys-1)
			outStream->Print(" ");

		++idx;
	}
}

//-----------------------------------------------------------------------------------------------------
// KeyValues value helpers
//-----------------------------------------------------------------------------------------------------

//
// Returns the string value of pairbase
//
const char* KV_GetValueString(const KVSection* pBase, int nIndex, const char* pszDefault )
{
	if(!pBase || pBase && !pBase->values.inRange(nIndex))
		return pszDefault;

	return pBase->ValueAt(nIndex).GetString();
}

//
// Returns integer value
// Converts the best precise value if type differs
//
int	KV_GetValueInt(const KVSection* pBase, int nIndex, int nDefault )
{
	if(!pBase || pBase && !pBase->values.inRange(nIndex))
		return nDefault;

	return pBase->ValueAt(nIndex).GetInt();
}

//
// Returns float value
// Converts the best precise value if type differs
//
float KV_GetValueFloat(const KVSection* pBase, int nIndex, float fDefault )
{
	if(!pBase || pBase && !pBase->values.inRange(nIndex))
		return fDefault;

	return pBase->ValueAt(nIndex).GetFloat();
}

//
// Returns boolean value
// Converts the best precise value if type differs
//
bool KV_GetValueBool(const KVSection* pBase, int nIndex, bool bDefault)
{
	if(!pBase || pBase && !pBase->values.inRange(nIndex))
		return bDefault;

	return pBase->ValueAt(nIndex).GetBool();
}

//
// Returns Vector2D value
//
maVec2 KV_GetVector2D(const KVSection* pBase, int nIndex, const maVec2& vDefault)
{
	maVec2 retVal = vDefault;
	retVal.x = KV_GetValueFloat(pBase, nIndex, vDefault.x);
	retVal.y = KV_GetValueFloat(pBase, nIndex+1, vDefault.y);

	return retVal;
}

//
// Returns IVector2D value
//
maIntVec2 KV_GetIVector2D(const KVSection* pBase, int nIndex, const maIntVec2& vDefault)
{
	maIntVec2 retVal = vDefault;
	retVal.x = KV_GetValueInt(pBase, nIndex, vDefault.x);
	retVal.y = KV_GetValueInt(pBase, nIndex+1, vDefault.y);

	return retVal;
}

//
// Returns Vector3D value
//
maVec3 KV_GetVector3D(const KVSection* pBase, int nIndex, const maVec3& vDefault)
{
	maVec3 retVal = vDefault;
	retVal.x = KV_GetValueFloat(pBase, nIndex, vDefault.x);
	retVal.y = KV_GetValueFloat(pBase, nIndex+1, vDefault.y);
	retVal.z = KV_GetValueFloat(pBase, nIndex+2, vDefault.z);

	return retVal;
}

//
// Returns Vector4D value
//
maVec4 KV_GetVector4D(const KVSection* pBase, int nIndex, const maVec4& vDefault)
{
	maVec4 retVal = vDefault;
	retVal.x = KV_GetValueFloat(pBase, nIndex, vDefault.x);
	retVal.y = KV_GetValueFloat(pBase, nIndex+1, vDefault.y);
	retVal.z = KV_GetValueFloat(pBase, nIndex+2, vDefault.z);
	retVal.w = KV_GetValueFloat(pBase, nIndex+3, vDefault.w);

	return retVal;
}

//-----------------------------------------------------------------------------------------------------
// KeyValues desc

// both values written by writeFunc are the same
static bool kvIsWrittenEqual(const KVDescFieldInfo& info, const void* inPtr, const void* basePtr)
{
	KVSection section;
	KVSection baseSection;
	info.writeFunc(section, info.name, inPtr);
	info.writeFunc(baseSection, info.name, basePtr);
	return section.Equals(baseSection);
}

void KeyValues::ParseDescFields(ArrayCRef<KVDescFieldInfo> fields, void* descData, const KVSection& section)
{
	for (const KVDescFieldInfo& info : fields)
		info.parseFunc(section, info.name, reinterpret_cast<ubyte*>(descData) + info.offset);
}

void KeyValues::WriteDescFields(ArrayCRef<KVDescFieldInfo> fields, const void* descData, KVSection& section, const void* baseData)
{
	for (const KVDescFieldInfo& info : fields)
	{
		if (!info.writeFunc)
			continue;

		const ubyte* inPtr = reinterpret_cast<const ubyte*>(descData) + info.offset;
		const ubyte* basePtr = baseData ? reinterpret_cast<const ubyte*>(baseData) + info.offset : nullptr;
		if (baseData && info.writeDiffFunc)
			info.writeDiffFunc(section, info.name, inPtr, basePtr);
		else if (!baseData || !kvIsWrittenEqual(info, inPtr, basePtr))
			info.writeFunc(section, info.name, inPtr);
	}
}

void kvdetail::WriteDescDiffSection(KVSection& section, const char* name, ArrayCRef<KVDescFieldInfo> fields, const void* data, const void* base)
{
	KVSection written;
	KVSection baseWritten;
	KeyValues::WriteDescFields(fields, data, written);
	KeyValues::WriteDescFields(fields, base, baseWritten);
	if (written.Equals(baseWritten))
		return;

	KeyValues::WriteDescFields(fields, data, section.CreateSection(name), base);
}
