//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Recursive Key-Values system for configuration and other files
//				Implements JSON-like, but lightweight notation
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "KeyValuesDesc.h"

class IFileStream;
struct KVSection;
struct KVPairValue;

template<typename T>
struct KVPairValuesGetter;

/*

Example of key-values file contents:

key;
key2 value;
key3 value1 value2;			// value array
key4 "string with spaces";	// string including special characters like \n \r \"

key_section
{
	nested value value2
	{
		key value;
		// ...
	};
};

*/

//
enum EKVPairType : int
{
	KVPAIR_STRING = 0,	// default
	KVPAIR_INT,
	KVPAIR_FLOAT,
	KVPAIR_BOOL,

	KVPAIR_SECTION,		// sections

	KVPAIR_TYPES,
};

enum EKVSearchFlags
{
	KV_FLAG_SECTION = (1 << 0),
	KV_FLAG_NOVALUE = (1 << 1),
	KV_FLAG_ARRAY	= (1 << 2)
};

// easy key iteration
struct KVKeyIterator
{
	struct Init;

	KVKeyIterator() = default;
	KVKeyIterator(const KVSection& section);
	KVKeyIterator(const KVSection& section, const char* nameFilter, int searchFlags = 0, int index = 0);

	operator	int() const;
	operator	const char* () const;

	operator	KVSection&() const;
	KVSection&	operator*() const;
	void		operator++();

	bool		operator==(KVKeyIterator& it) const { return it.index == index; }
	bool		operator!=(KVKeyIterator& it) const { return it.index != index; }

	bool		atEnd() const;
	void		Rewind();
private:
	bool		IsValidItem();

	const KVSection*	section{ nullptr };
	int					nameHashFilter{ 0 };
	int					searchFlags{ 0 };
	int					index{ 0 };
};

struct KVKeyIterator::Init
{
	KVKeyIterator	begin() const { return _initial; }
	KVKeyIterator	end() const;
	KVKeyIterator	_initial;
};

template<typename T = const char*>
struct KVValueIterator
{
	struct Init;

	KVValueIterator() = default;
	KVValueIterator(const KVSection& key)
		: key(key)
	{
	}

	KVValueIterator(const KVSection& key, int index);

	operator	KVPairValue&() const;
	T			operator*() const;
	void		operator++();

	bool		operator==(KVValueIterator& it) const { return it.index == index; }
	bool		operator!=(KVValueIterator& it) const { return it.index != index; }

	bool		atEnd() const;
	void		Rewind();
private:
	const KVSection&	key;
	int					index{ 0 };
};

template<typename T>
struct KVValueIterator<T>::Init
{
	KVValueIterator	begin() const { return _initial; }
	KVValueIterator	end() const;
	KVValueIterator	_initial;
};

template<typename ...Args>
struct KVValues
{
	using TupleRef = std::tuple<Args&...>;
	using TupleVal = std::tuple<Args...>;

	KVValues(Args&... outArgs) 
		: outArgs(std::tie(outArgs...))
		, newValues(outArgs...)
		, count(0)
	{
	}

	KVValues(KVValues&& other) noexcept
		: outArgs(other.outArgs)
		, newValues(std::move(other.newValues))
		, count(other.count)
		, cancel(other.cancel)
	{
		other.cancel = true;
	}

	~KVValues()
	{
		if (cancel)
			return;
		ApplyImpl(std::index_sequence_for<Args...>{});
	}

	KVValues& operator=(KVValues&& other) noexcept
	{
		if (this != &other)
		{
			outArgs = other.outArgs;
			newValues = std::move(other.newValues);
			count = other.count;
			cancel = other.cancel;
			other.cancel = true; // Prevent the moved-from object from applying its changes
		}
		return *this;
	}

	void		Cancel() { cancel = true; }
	operator	int() const { return count; }

	template<std::size_t... Is>
	void ApplyImpl(std::index_sequence<Is...>)
	{
		((std::get<Is>(outArgs) = std::get<Is>(newValues)), ...);
	}

	TupleVal	newValues;
	TupleRef	outArgs;
	int			count{ 0 };
	bool		cancel{ false };
};

template<typename ...Args>
int KV_GetValuesAt(const KVSection* key, int idx, Args&... outArgs);

template<typename ...Args>
int KV_GetValues(const KVSection* key, Args&... outArgs);

template<typename ...Args>
KVValues<Args...> KV_TryGetValuesAt(const KVSection* key, int idx, Args&... outArgs);

template<typename ...Args>
KVValues<Args...> KV_TryGetValues(const KVSection* key, Args&... outArgs);

//
// KeyValues typed value holder
//
struct KVPairValue
{
	~KVPairValue();
	KVPairValue(KVSection& ownerSec);

	KVPairValue(const KVPairValue& other) = delete;

	// TODO: Clone

	// sets string value
	void		SetStringValue(const char* pszValue, int len = -1);
	void		SetFromString(const char* pszValue);
	void		SetFrom(const KVPairValue& from);

	// get/set
	const char*	GetString() const;
	int			GetInt() const;
	float		GetFloat() const;
	bool		GetBool() const;

	void		SetString(const char* value);
	void		SetInt(int nValue);
	void		SetFloat(float fValue);
	void		SetBool(bool bValue);

// TODO: private:
	KVSection&	ownerSec;
	KVSection*	sectionValue{ nullptr };
	EqString	value;
	EKVPairType	type{ KVPAIR_STRING };

	union
	{
		int		nValue{ 0 };
		bool	bValue;
		float	fValue;
	};
};

//
// key values base
//
struct KVSection
{
	struct SectionPool
	{
		SectionPool(PPSourceLine sl);

		MemoryPool<KVSection>	sectionPool;
		MemoryPool<KVPairValue>	valuePool;
	};

	friend struct KVKeyIterator;
	friend class KeyValues;

	// Array values iterator
	template<typename T>
	inline typename KVValueIterator<T>::Init	Values(int startIdx) const { return { KVValueIterator<T>(*this, startIdx) }; }
	
	template<typename T>
	inline typename KVValueIterator<T>::Init	Values() const { return { KVValueIterator<T>(*this) }; }

	// Array keys iterator
	inline KVKeyIterator::Init	Keys(const char* nameFilter = nullptr, int searchFlags = 0) const { return { KVKeyIterator(*this, nameFilter, searchFlags) }; }

	// Key values getter
	template<typename ...Args>
	inline int					GetValues(Args&... outArgs) const { return KV_GetValues(*this, outArgs...); };

	// Key values getter at specific value idx
	template<typename ...Args>
	inline int					GetValuesAt(int idx, Args&... outArgs) const { return KV_GetValuesAt(*this, idx, outArgs...); };

	// Key values getter
	template<typename ...Args>
	inline KVValues<Args...>	TryGetValues(Args&... outArgs) const { return KV_TryGetValues(*this, outArgs...); };

	// Key values getter at specific value idx
	template<typename ...Args>
	inline KVValues<Args...>	TryGetValuesAt(int idx, Args&... outArgs) const { return KV_TryGetValuesAt(*this, idx, outArgs...); };

	//-----------------------------------------------------
	
	~KVSection();

	KVSection();
	KVSection(SectionPool& pool);
	KVSection(const KVSection& other) = delete;

	void				SetName(const char* pszName);
	void				SetType(int newType);

	// creates full clone of the section not attached to the pool
	KVSection*			Clone() const;
	void				CopyTo(KVSection& dest) const;
	void				MergeFrom(const KVSection& base, bool recursive);

	// same names (case-insensitive), value strings and nested keys in the same order
	bool				Equals(const KVSection& other) const;
	
	const char*			GetName() const;
	int					GetType() const;

	bool				IsSection() const;
	bool				IsArray() const;
	bool				IsDefinition() const;

	//-----------------------------------------------------
	// Keys

	void				Clear();

	int					KeyCount() const;
	const KVSection&	KeyAt(int idx) const;
	KVSection&			KeyAt(int idx);

	int					ValueCount() const;
	const KVPairValue&	ValueAt(int idx) const;
	KVPairValue&		ValueAt(int idx);

	// searches for section and returns default empty if none found
	const KVSection&	Get(const char* pszName, int nFlags = 0) const;
	const KVSection&	GetOrDefault(const char* pszName, const KVSection& defaultSec, int nFlags = 0) const;
	KVSection*			FindSection(const char* pszName, int nFlags = 0) const;

	// adds a clone of the existing section. You should set it's name manually.
	void				AddSection(const KVSection& section);
	KVSection&			CreateSection(const char* pszName, const char* pszValue = nullptr, EKVPairType pairType = KVPAIR_STRING);

	void				RemoveSectionByName( const char* name, bool removeAll = false );
	void				RemoveSection(const KVSection* sec);

	KVSection&			SetKey(const char* name, const char* value);
	KVSection&			SetKey(const char* name, int nValue);
	KVSection&			SetKey(const char* name, float fValue);
	KVSection&			SetKey(const char* name, bool bValue);
	KVSection&			SetKey(const char* name, const maVec2& value);
	KVSection&			SetKey(const char* name, const maVec3& value);
	KVSection&			SetKey(const char* name, const maVec4& value);

	KVSection&			AddKey(const char* name, const char* value);
	KVSection&			AddKey(const char* name, int nValue);
	KVSection&			AddKey(const char* name, float fValue);
	KVSection&			AddKey(const char* name, bool bValue);
	KVSection&			AddKey(const char* name, const maVec2& value);
	KVSection&			AddKey(const char* name, const maVec3& value);
	KVSection&			AddKey(const char* name, const maVec4& value);

	//-----------------------------------------------------
	// Values

	void				ClearValues();

	KVPairValue&		CreateValue();
	KVSection&			CreateSectionValue();

	void				CopyValuesTo(KVSection& dest) const;

	// adds value to key
	void				AddValue(const char* value);
	void				AddValue(int nValue);
	void				AddValue(float fValue);
	void				AddValue(bool bValue);
	void				AddValue(const maVec2& vecValue);
	void				AddValue(const maVec3& vecValue);
	void				AddValue(const maVec4& vecValue);
	void				AddValue(const KVSection& section);
	void				AddValue(const KVPairValue& value);

	// sets value
	void				SetValue(const char* value, int idxAt = 0);
	void				SetValue(int nValue, int idxAt = 0);
	void				SetValue(float fValue, int idxAt = 0);
	void				SetValue(bool bValue, int idxAt = 0);
	void				SetValue(const maVec2& value, int idxAt = 0);
	void				SetValue(const maVec3& value, int idxAt = 0);
	void				SetValue(const maVec4& value, int idxAt = 0);
	void				SetValue(const KVPairValue& value, int idxAt = 0);

	//----------------------------------------------

// TODO: private:
	SectionPool			pool{ PPSourceLine::Empty()};
	SectionPool&		poolRef;

	EqString			name;
	int					nameHash{ 0 };
	int					line{ 0 };				// the line that the key is on

	Array<KVSection*>	keys{ PP_SL };			// the nested keys
	Array<KVPairValue*>	values{ PP_SL };
	EKVPairType			type{ KVPAIR_STRING };
	bool				unicode{ false };
};

//---------------------------------------------------------------------------------------------------------
// KEYVALUES API Functions
//---------------------------------------------------------------------------------------------------------

class KeyValues
{
public:
	enum EKVTokenState
	{
		KV_PARSE_ERROR = -1,
		KV_PARSE_RESUME = 0,
		KV_PARSE_SKIP,

		KV_PARSE_BREAK_TOKEN,	// for unquoted strings
	};

	using KVTokenFunc = EqFunction<EKVTokenState(int line, const char* curPtr, const char* sig, va_list& arg)>;

	//	KV parse token function
	//	callback signature might be:
	//		c  <string>	- default mode character parsed
	//		s+ <int>	- section depth increase
	//		s- <int>	- section depth decrease
	//		b			- break
	//		t  <string>	- text token
	//		u			- unquoted text token character
	//
	static bool	Tokenizer(const char* buffer, VSSize bufferSize, const char* fileName, int startLine, const KVTokenFunc tokenFunc);

	// false when the text has an error: a missing bracket, quote or name of a section. The parse functions only print
	// such errors and read the rest of the text. Not for KV3 and multi-line strings
	static bool	IsTextValid(const char* pszBuffer, VSSize bufferSize);

	static bool	Parse(IFileStream* stream, KVSection& outSection);
	static bool	ParseText(const char* pszBuffer, VSSize bufferSize, KVSection& outSection, const char* pszFileName = nullptr, int startLine = 1);
	static bool	ParseBinary(IFileStream* stream, KVSection& outSection);

	template<typename T>
	static bool ParseDesc(T& descData, const KVSection& section);

	// writes descData fields as keys appended to section, the inverse of ParseDesc
	template<typename T>
	static void WriteDesc(const T& descData, KVSection& section);

	// writes only what differs from baseData, so ParseDesc of baseData then of the section gives descData back
	template<typename T>
	static void WriteDesc(const T& descData, KVSection& section, const T& baseData);

	// the same by the fields of a description, baseData is nullptr to write all of them
	static void ParseDescFields(ArrayCRef<KVDescFieldInfo> fields, void* descData, const KVSection& section);
	static void WriteDescFields(ArrayCRef<KVDescFieldInfo> fields, const void* descData, KVSection& section, const void* baseData = nullptr);

	static void	WriteText(IFileStream* outStream, const KVSection& section, int nTabs = 0, bool pretty = true);
	static void	WriteBinary(IFileStream* outStream, const KVSection& base);

protected:
	static bool ParseTextV2(const char* pszBuffer, VSSize bufferSize, KVSection& outSection, const char* pszFileName, int startLine);
	static bool ParseTextV3(const char* pszBuffer, VSSize bufferSize, KVSection& outSection, const char* pszFileName, int startLine);
	static bool ParseBinarySection(IFileStream* stream, KVSection& outSection, int depth);
	static bool ReadBinaryValue(IFileStream* stream, KVSection& addTo, int depth);

	static EKVPairType ResolvePairType(const char* name);
	static int	ReadProcessString(const char* pszStr, char* dest, int maxLength = COM_INT_MAX);
	static int	CountSpecialSymbols(const char* pszStr);
	static void PreProcessStringValue(char* out, const char* pszStr);

	static void WriteSelectQuotedString(IFileStream* out, const char* pszString);
	static void WriteValue(IFileStream* out, const KVPairValue& val, int depth);
	static void WriteValueV3(IFileStream* outStream, const KVSection& key, int nTabs);
	static void WriteValueBinary(IFileStream* outStream, const KVPairValue& value);
	static void WriteToStreamV3(IFileStream* outStream, const KVSection& section, int nTabs, bool pretty);
};


//-----------------------------------------------------------------------------------------------------
// KeyValues helpers
//-----------------------------------------------------------------------------------------------------

// DEPRECATED
bool			KV_LoadFromFile(const char* pszFileName, int nSearchFlags, KVSection& outSection);

// DEPRECATED for direct use. Use KVSection::GetValues / KVSection::GetValuesAt
const char*		KV_GetValueString(const KVSection* pBase, int nIndex = 0, const char* pszDefault = "" );
int				KV_GetValueInt(const KVSection* pBase, int nIndex = 0, int nDefault = 0 );
float			KV_GetValueFloat(const KVSection* pBase, int nIndex = 0, float fDefault = 0.0f );
bool			KV_GetValueBool(const KVSection* pBase, int nIndex = 0, bool bDefault = false );
maVec2		KV_GetVector2D(const KVSection* pBase, int nIndex = 0, const maVec2& vDefault = vec2_zero);
maIntVec2		KV_GetIVector2D(const KVSection* pBase, int nIndex = 0, const maIntVec2& vDefault = 0);
maVec3		KV_GetVector3D(const KVSection* pBase, int nIndex = 0, const maVec3& vDefault = vec3_zero);
maVec4		KV_GetVector4D(const KVSection* pBase, int nIndex = 0, const maVec4& vDefault = vec4_zero);

#include "KeyValues.inl"

#define BEGIN_KEYVALUES_DESC_TYPE(classname, descName) \
	const char* descName::GetTypeName() { return #classname; } \
	ArrayCRef<KVDescFieldInfo> descName::GetFields() { \
		using DescType = classname; \
		static KVDescFieldInfo descFields[] = {

#define BEGIN_KEYVALUES_DESC(classname) \
	BEGIN_KEYVALUES_DESC_TYPE(classname, classname::Desc)

#define END_KEYVALUES_DESC \
		}; \
		return descFields; \
	};

#define KV_DESC_FIELD(name) \
	KV_DESC_FIELD_NAMED(name, #name)

#define KV_DESC_FIELD_NAMED(name, keyName) \
	kvdetail::DescField<decltype(DescType::name)>{offsetOf(DescType, name), keyName},

// KVOptional<T> field: the key may be missing, the user code then applies its own default
#define KV_DESC_OPTIONAL(name) \
	KV_DESC_OPTIONAL_NAMED(name, #name)

#define KV_DESC_OPTIONAL_NAMED(name, keyName) \
	kvdetail::DescFieldOptional<decltype(DescType::name)>{offsetOf(DescType, name), keyName},

#define KV_DESC_EMBEDDED(name) \
	kvdetail::DescFieldEmbedded<decltype(DescType::name)::Desc>{offsetOf(DescType, name), #name},

// fields of this structure kept in the nested section keyName, described by descName (DEFINE_KEYVALUES_DESC_TYPE)
#define KV_DESC_SECTION(keyName, descName) \
	kvdetail::DescFieldEmbedded<descName>{0, keyName},

#define KV_DESC_ARRAY_FIELD(name) \
	kvdetail::DescFieldArray<decltype(DescType::name)>{offsetOf(DescType, name), #name},

#define KV_DESC_ARRAY_EMBEDDED(name) \
	kvdetail::DescFieldEmbeddedArray<decltype(DescType::name)>{offsetOf(DescType, name), #name},

#define KV_DESC_FLAGS(name, enumType) \
	KV_DESC_FLAGS_NAMED(name, #name, enumType)

#define KV_DESC_FLAGS_NAMED(name, keyName, enumType) \
	kvdetail::DescFieldFlags<decltype(DescType::name), KVFlagsEnumDesc<enumType>>{offsetOf(DescType, name), keyName},

// one of the names of enumType, described with BEGIN_KEYVALUES_FLAGS_DESC too
#define KV_DESC_ENUM(name, enumType) \
	KV_DESC_ENUM_NAMED(name, #name, enumType)

#define KV_DESC_ENUM_NAMED(name, keyName, enumType) \
	kvdetail::DescFieldEnum<decltype(DescType::name), KVFlagsEnumDesc<enumType>>{offsetOf(DescType, name), keyName},

// parseFunc: bool (const KVSection& key, T& out); writeFunc: void (KVSection& key, const T& in),
// bool (KVSection& key, const T& in) that returns false to write no key, or nullptr
#define KV_DESC_CUSTOM(name, parseFunc, writeFunc) \
	KV_DESC_CUSTOM_NAMED(name, #name, parseFunc, writeFunc)

#define KV_DESC_CUSTOM_NAMED(name, keyName, parseFunc, writeFunc) \
	kvdetail::DescFieldCustom<decltype(DescType::name), parseFunc, writeFunc>{offsetOf(DescType, name), keyName},

// Array<T> field, one element per key "name" (or keyName) at this level
#define KV_DESC_REPEATED(name) \
	KV_DESC_REPEATED_NAMED(name, #name)

#define KV_DESC_REPEATED_NAMED(name, keyName) \
	kvdetail::DescFieldRepeated<decltype(DescType::name)>{offsetOf(DescType, name), keyName},

// Array<T> field, one element per key keyName at this level read and written by user functions
// parseFunc: bool (const KVSection& key, T& out), false drops the element; writeFunc: void (KVSection& key, const T& in) or nullptr
#define KV_DESC_REPEATED_CUSTOM(name, keyName, parseFunc, writeFunc) \
	kvdetail::DescFieldRepeatedCustom<decltype(DescType::name), parseFunc, writeFunc>{offsetOf(DescType, name), keyName},

// Array<T> field of repeated keys merged over a base by the element member idField:
// a matching element is parsed over (KEYED) or replaced (CUSTOM_KEYED), new elements are appended
#define KV_DESC_REPEATED_KEYED(name, keyName, idField) \
	kvdetail::DescFieldRepeatedKeyed<decltype(DescType::name), &decltype(DescType::name)::ITEM::idField>{offsetOf(DescType, name), keyName},

#define KV_DESC_REPEATED_CUSTOM_KEYED(name, keyName, idField, parseFunc, writeFunc) \
	kvdetail::DescFieldRepeatedCustomKeyed<decltype(DescType::name), &decltype(DescType::name)::ITEM::idField, parseFunc, writeFunc>{offsetOf(DescType, name), keyName},

// field read from the values of the section itself, starting at value index
#define KV_DESC_VALUE(name, index) \
	kvdetail::DescFieldValue<decltype(DescType::name), index>{offsetOf(DescType, name), #name},

//------------------

#define BEGIN_KEYVALUES_FLAGS_DESC(enumType) \
	template<> ArrayCRef<KVDescFlagInfo> KVFlagsEnumDesc<enumType>::GetFlags() { \
		static KVDescFlagInfo descFlags[] = {

#define END_KEYVALUES_FLAGS_DESC \
		}; \
		return descFlags; \
	};

#define KV_FLAG_DESC(value, name) {name, StringIdConst24(name), static_cast<int>(value)},