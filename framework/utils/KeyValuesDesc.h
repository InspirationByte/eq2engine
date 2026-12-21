// Key-Values Desc parser and writer

#pragma once

struct KVSection;
struct KVDescFieldInfo;
struct KVDescFlagInfo;
enum EKVPairType : int;

enum EKVDescFieldKind : int
{
	KVDESC_CUSTOM = 0,		// user functions, the format is not described
	KVDESC_VALUES,			// valueCount values of valueType
	KVDESC_FLAGS,			// names of the set flags
	KVDESC_ENUM,			// name of the value
	KVDESC_SECTION,			// nested structure with its own description
};

// What the key of a field holds, for the code that does not know the structure (editors, scripts)
struct KVDescFieldType
{
	using GetNamesFunc = ArrayCRef<KVDescFlagInfo> (*)();
	using GetFieldsFunc = ArrayCRef<KVDescFieldInfo> (*)();

	EKVDescFieldKind	kind{ KVDESC_CUSTOM };
	EKVPairType			valueType{};			// KVDESC_VALUES
	int					valueCount{ 0 };		// KVDESC_VALUES, of one element
	GetNamesFunc		getNames{ nullptr };	// KVDESC_FLAGS, KVDESC_ENUM
	GetFieldsFunc		getFields{ nullptr };	// KVDESC_SECTION
	int					valueIndex{ -1 };		// position in the values of the section itself, -1: the field has its key
	bool				isArray{ false };		// one key with all elements
	bool				isRepeated{ false };	// one key per element
};

struct KVDescFieldInfo
{
	template<class T>
	struct CArrayLenGetter;

	template<class T, std::size_t N>
	struct CArrayLenGetter<T[N]> { inline static int len = N; };

	using ParseFunc = bool (*)(const KVSection& section, const char* name, void* outPtr);
	using WriteFunc = void (*)(KVSection& section, const char* name, const void* inPtr);
	using WriteDiffFunc = void (*)(KVSection& section, const char* name, const void* inPtr, const void* basePtr);

	KVDescFieldInfo(int offset, const char* name, ParseFunc parseFunc, WriteFunc writeFunc, WriteDiffFunc writeDiffFunc = nullptr, const KVDescFieldType& type = {})
		: name(name)
		, type(type)
		, parseFunc(parseFunc)
		, writeFunc(writeFunc)
		, writeDiffFunc(writeDiffFunc)
		, offset(offset)
	{
	}

	EqStringRef		name;
	KVDescFieldType	type;
	ParseFunc		parseFunc;
	WriteFunc		writeFunc;		// nullptr if the field type has no KVPairValuesSetter (read-only field)
	WriteDiffFunc	writeDiffFunc;	// writes the difference from a base value; nullptr: the field is written whole when it differs
	int				offset;
};

struct KVDescFlagInfo
{
	EqStringRef		name;
	int				nameHash;
	int				value;
};

// value of a KV_DESC_OPTIONAL field: set when the section has the key with its values
template<typename T>
struct KVOptional
{
	T		value{};
	bool	set{ false };
};

#define DEFINE_KEYVALUES_DESC_TYPE(descName) \
	struct descName { \
		static const char* GetTypeName(); \
		static ArrayCRef<KVDescFieldInfo> GetFields(); \
	};

#define DEFINE_KEYVALUES_DESC() \
	DEFINE_KEYVALUES_DESC_TYPE(Desc)

// See KeyValues.h for next defines:
// 
//		BEGIN_KEYVALUES_DESC_TYPE
//		END_KEYVALUES_DESC_TYPE
//		KV_DESC_FIELD

//-----------------------

template<typename EnumType>
struct KVFlagsEnumDesc {
	static ArrayCRef<KVDescFlagInfo> GetFlags();
};

// See KeyValues.h for next defines:
// 
//		BEGIN_KEYVALUES_FLAGS_DESC
//		END_KEYVALUES_FLAGS_DESC
//		KV_FLAG_DESC


//-----------------------

// TODO: Map support as Dictionary type

