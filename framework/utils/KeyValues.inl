//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: Key-Values template implementation: value iterators, value getters
//				and setters, description-based parsing and writing (ParseDesc, WriteDesc)
//////////////////////////////////////////////////////////////////////////////////

// For KV Value iterator

template<typename T>
KVValueIterator<T>::KVValueIterator(const KVSection& key, int index)
	: key(key)
	, index(maMin(index, key.ValueCount())) // limit to end()
{
}

template<typename T>
KVValueIterator<T>::operator KVPairValue& () const
{
	return const_cast<KVPairValue&>(key.ValueAt(index));
}

template<typename T>
T KVValueIterator<T>::operator*() const
{
	return KVPairValuesGetter<T>::Get(key, index);
}

template<typename T>
void KVValueIterator<T>::operator++()
{
	index += KVPairValuesGetter<T>::vcount;
}

template<typename T>
bool KVValueIterator<T>::atEnd() const
{
	return index >= key.ValueCount();
}

template<typename T>
void KVValueIterator<T>::Rewind()
{
	index = 0;
}

template<typename T>
KVValueIterator<T> KVValueIterator<T>::Init::end() const
{
	return KVValueIterator<T>(_initial.key, _initial.key.ValueCount());
}

template<> struct KVPairValuesGetter<const char*>
{
	static const char* Get(const KVSection& section, int index) { return section.ValueAt(index).GetString(); }
	static constexpr EKVPairType vtype = KVPAIR_STRING;
	static const int vcount = 1;
};

template<> struct KVPairValuesGetter<float>
{
	static float Get(const KVSection& section, int index) { return section.ValueAt(index).GetFloat(); }
	static constexpr EKVPairType vtype = KVPAIR_FLOAT;
	static const int vcount = 1;
};

template<> struct KVPairValuesGetter<int>
{
	static int Get(const KVSection& section, int index) { return section.ValueAt(index).GetInt(); }
	static constexpr EKVPairType vtype = KVPAIR_INT;
	static const int vcount = 1;
};

template<> struct KVPairValuesGetter<bool>
{
	static bool Get(const KVSection& section, int index) { return section.ValueAt(index).GetBool(); }
	static constexpr EKVPairType vtype = KVPAIR_BOOL;
	static const int vcount = 1;
};

// define aliases that use same code
template<> struct KVPairValuesGetter<EqStringRef> : KVPairValuesGetter<const char*> {};
template<> struct KVPairValuesGetter<EqString> : KVPairValuesGetter<const char*> {};
template<> struct KVPairValuesGetter<FReal> : KVPairValuesGetter<float> {};
template<> struct KVPairValuesGetter<uint> : KVPairValuesGetter<int> {};
template<> struct KVPairValuesGetter<int16> : KVPairValuesGetter<int> {};
template<> struct KVPairValuesGetter<uint16> : KVPairValuesGetter<int> {};
template<> struct KVPairValuesGetter<int8> : KVPairValuesGetter<int> {};
template<> struct KVPairValuesGetter<uint8> : KVPairValuesGetter<int> {};

template <typename T>
struct KVPairValuesGetter<TVec2D<T>>
{
	using CompGetter = KVPairValuesGetter<T>;
	static TVec2D<T> Get(const KVSection& section, int index)
	{
		return TVec2D<T>(CompGetter::Get(section, index), CompGetter::Get(section, index+1));
	}
	static constexpr EKVPairType vtype = CompGetter::vtype;
	static const int vcount = 2;
};

template <typename T>
struct KVPairValuesGetter<TVec3D<T>>
{
	using CompGetter = KVPairValuesGetter<T>;
	static TVec3D<T> Get(const KVSection& section, int index)
	{
		return TVec3D<T>(CompGetter::Get(section, index), CompGetter::Get(section, index + 1), CompGetter::Get(section, index + 2));
	}
	static constexpr EKVPairType vtype = CompGetter::vtype;
	static const int vcount = 3;
};

template <typename T>
struct KVPairValuesGetter<TVec4D<T>>
{
	using CompGetter = KVPairValuesGetter<T>;
	static TVec4D<T> Get(const KVSection& section, int index)
	{
		return TVec4D<T>(CompGetter::Get(section, index), CompGetter::Get(section, index + 1), CompGetter::Get(section, index + 2), CompGetter::Get(section, index + 3));
	}
	static constexpr EKVPairType vtype = CompGetter::vtype;
	static const int vcount = 4;
};

template <>
struct KVPairValuesGetter<maColor>
{
	using CompGetter = KVPairValuesGetter<float>;
	static maColor Get(const KVSection& section, int index)
	{
		return maColor(CompGetter::Get(section, index), CompGetter::Get(section, index + 1), CompGetter::Get(section, index + 2), CompGetter::Get(section, index + 3));
	}
	static constexpr EKVPairType vtype = CompGetter::vtype;
	static const int vcount = 4;
};

//-----------------------------------------------------------------------------------------------------
// Value setters: append the values of T to the key, the inverse of KVPairValuesGetter.
// The primary template has no Set; types without a specialization cannot be written.

template<typename T>
struct KVPairValuesSetter {};

template<> struct KVPairValuesSetter<const char*>
{
	static void Set(KVSection& key, const char* value) { key.AddValue(value); }
};

template<> struct KVPairValuesSetter<float>
{
	static void Set(KVSection& key, float value) { key.AddValue(value); }
};

template<> struct KVPairValuesSetter<int>
{
	static void Set(KVSection& key, int value) { key.AddValue(value); }
};

template<> struct KVPairValuesSetter<bool>
{
	static void Set(KVSection& key, bool value) { key.AddValue(value); }
};

// define aliases that use same code
template<> struct KVPairValuesSetter<EqStringRef> : KVPairValuesSetter<const char*> {};
template<> struct KVPairValuesSetter<EqString> : KVPairValuesSetter<const char*> {};
template<> struct KVPairValuesSetter<FReal> : KVPairValuesSetter<float> {};
template<> struct KVPairValuesSetter<uint> : KVPairValuesSetter<int> {};
template<> struct KVPairValuesSetter<int16> : KVPairValuesSetter<int> {};
template<> struct KVPairValuesSetter<uint16> : KVPairValuesSetter<int> {};
template<> struct KVPairValuesSetter<int8> : KVPairValuesSetter<int> {};
template<> struct KVPairValuesSetter<uint8> : KVPairValuesSetter<int> {};

template <typename T>
struct KVPairValuesSetter<TVec2D<T>>
{
	using CompSetter = KVPairValuesSetter<T>;
	static void Set(KVSection& key, const TVec2D<T>& value)
	{
		CompSetter::Set(key, value.x);
		CompSetter::Set(key, value.y);
	}
};

template <typename T>
struct KVPairValuesSetter<TVec3D<T>>
{
	using CompSetter = KVPairValuesSetter<T>;
	static void Set(KVSection& key, const TVec3D<T>& value)
	{
		CompSetter::Set(key, value.x);
		CompSetter::Set(key, value.y);
		CompSetter::Set(key, value.z);
	}
};

template <typename T>
struct KVPairValuesSetter<TVec4D<T>>
{
	using CompSetter = KVPairValuesSetter<T>;
	static void Set(KVSection& key, const TVec4D<T>& value)
	{
		CompSetter::Set(key, value.x);
		CompSetter::Set(key, value.y);
		CompSetter::Set(key, value.z);
		CompSetter::Set(key, value.w);
	}
};

template <>
struct KVPairValuesSetter<maColor>
{
	using CompSetter = KVPairValuesSetter<float>;
	static void Set(KVSection& key, const maColor& value)
	{
		CompSetter::Set(key, value.r);
		CompSetter::Set(key, value.g);
		CompSetter::Set(key, value.b);
		CompSetter::Set(key, value.a);
	}
};

namespace kvdetail
{
inline int GetValuesR(const KVSection& key, int idx, int cntIdx)
{
	return cntIdx; // end of recursion
}

template<typename T, typename ...Rest>
inline int GetValuesR(const KVSection& key, int idx, int cntIdx, T& out, Rest&... outArgs)
{
	if (idx + KVPairValuesGetter<T>::vcount > key.ValueCount())
		return cntIdx;
	out = KVPairValuesGetter<T>::Get(key, idx);

	return GetValuesR(key, idx + KVPairValuesGetter<T>::vcount, cntIdx + 1, outArgs...);
}

template<typename ...Args, std::size_t... Is>
int GetValuesImpl(const KVSection& key, int idx, std::index_sequence<Is...>, std::tuple<Args...>& newValues)
{
	return GetValuesR(key, idx, 0, std::get<Is>(newValues)...);
}
}

template<typename ...Args>
int KV_GetValuesAt(const KVSection& key, int idx, Args&... outArgs)
{
	return kvdetail::GetValuesR(key, idx, 0, outArgs...);
}

template<typename ...Args>
int KV_GetValues(const KVSection& key, Args&... outArgs)
{
	return kvdetail::GetValuesR(key, 0, 0, outArgs...);
}

template<typename ...Args>
KVValues<Args...> KV_TryGetValuesAt(const KVSection& key, int idx, Args&... outArgs)
{
	KVValues<Args...> values(outArgs...);
	values.count = kvdetail::GetValuesImpl(key, idx, std::index_sequence_for<Args...>{}, values.newValues);
	return values;
}

template<typename ...Args>
KVValues<Args...> KV_TryGetValues(const KVSection& key, Args&... outArgs)
{
	KVValues<Args...> values(outArgs...);
	values.count = kvdetail::GetValuesImpl(key, 0, std::index_sequence_for<Args...>{}, values.newValues);
	return values;
}

// KeyValues parser desc detail impl
//
// Overlay rule: ParseDesc can parse over a structure filled before (a base): a missing key leaves the
// field unchanged, a present key replaces it (keyed repeated fields merge their elements by id).
// WriteDesc with a base writes only what differs, so parsing the base then the written section restores the data.

namespace kvdetail
{
template<typename T, typename = void>
inline constexpr bool HasValuesSetter = false;

template<typename T>
inline constexpr bool HasValuesSetter<T, std::void_t<decltype(&KVPairValuesSetter<T>::Set)>> = true;

template<typename T, typename = void>
inline constexpr bool HasDesc = false;

template<typename T>
inline constexpr bool HasDesc<T, std::void_t<typename T::Desc>> = true;

template<typename T>
struct DescArrayItem { using Type = typename T::ITEM; };

template<typename T, std::size_t N>
struct DescArrayItem<T[N]> { using Type = T; };

// writes a section "name" with the difference of a structure from its base, nothing if they are equal
void WriteDescDiffSection(KVSection& section, const char* name, ArrayCRef<KVDescFieldInfo> fields, const void* data, const void* base);

// the key of a field holds values of T
template<typename T>
inline KVDescFieldType GetDescValuesType()
{
	KVDescFieldType type;
	type.kind = KVDESC_VALUES;
	type.valueType = KVPairValuesGetter<T>::vtype;
	type.valueCount = KVPairValuesGetter<T>::vcount;
	return type;
}

template<typename DESC>
inline KVDescFieldType GetDescSectionType()
{
	KVDescFieldType type;
	type.kind = KVDESC_SECTION;
	type.getFields = &DESC::GetFields;
	return type;
}

inline KVDescFieldType GetDescNamesType(EKVDescFieldKind kind, KVDescFieldType::GetNamesFunc getNames)
{
	KVDescFieldType type;
	type.kind = kind;
	type.getNames = getNames;
	return type;
}

inline KVDescFieldType GetDescArrayType(KVDescFieldType type)
{
	type.isArray = true;
	return type;
}

inline KVDescFieldType GetDescRepeatedType(KVDescFieldType type)
{
	type.isRepeated = true;
	return type;
}

inline KVDescFieldType GetDescPositionalType(KVDescFieldType type, int valueIndex)
{
	type.valueIndex = valueIndex;
	return type;
}

// index of the first of count elements with the id, -1 if none
template<typename ITEM, typename ID_TYPE>
int FindDescItemById(const Array<ITEM>& items, int count, ID_TYPE ITEM::* idMember, const ID_TYPE& id)
{
	for (int i = 0; i < count; ++i)
	{
		if (items[i].*idMember == id)
			return i;
	}
	return -1;
}

template<typename T>
struct DescField : public KVDescFieldInfo
{
	DescField(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, GetWriteFunc(), nullptr, GetDescValuesType<T>()) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		return section.Get(name).GetValues(*reinterpret_cast<T*>(outPtr));
	}

	static WriteFunc GetWriteFunc()
	{
		if constexpr (HasValuesSetter<T>)
			return &Write;
		else
			return nullptr;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		KVPairValuesSetter<T>::Set(section.CreateSection(name), *reinterpret_cast<const T*>(inPtr));
	}
};

// KVOptional<T>: set when the key has the values, written only when set
template<typename T>
struct DescFieldOptional : public KVDescFieldInfo
{
	using VALUE = decltype(T::value);

	DescFieldOptional(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, GetWriteFunc(), nullptr, GetDescValuesType<VALUE>()) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		T& optional = *reinterpret_cast<T*>(outPtr);
		if (section.Get(name).GetValues(optional.value) > 0)
			optional.set = true;
		return true;
	}

	static WriteFunc GetWriteFunc()
	{
		if constexpr (HasValuesSetter<VALUE>)
			return &Write;
		else
			return nullptr;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		const T& optional = *reinterpret_cast<const T*>(inPtr);
		if (optional.set)
			KVPairValuesSetter<VALUE>::Set(section.CreateSection(name), optional.value);
	}
};

// nested structure: parsed over the current one, the difference written field by field
template<typename DESC>
struct DescFieldEmbedded : public KVDescFieldInfo
{
	DescFieldEmbedded(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, &Write, &WriteDiff, GetDescSectionType<DESC>()) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		KeyValues::ParseDescFields(DESC::GetFields(), outPtr, section.Get(name));
		return true;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		KeyValues::WriteDescFields(DESC::GetFields(), inPtr, section.CreateSection(name));
	}

	static void WriteDiff(KVSection& section, const char* name, const void* inPtr, const void* basePtr)
	{
		WriteDescDiffSection(section, name, DESC::GetFields(), inPtr, basePtr);
	}
};

// values array: a present key replaces an Array, C array elements are replaced up to the value count
template<typename T>
struct DescFieldArray : public KVDescFieldInfo
{
	using ITEM = typename DescArrayItem<T>::Type;

	DescFieldArray(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, GetWriteFunc(), nullptr, GetDescArrayType(GetDescValuesType<ITEM>())) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		const KVSection* sec = section.FindSection(name);
		if (!sec)
			return true;

		// an element takes vcount values (3 for Vector3D); trailing values of an incomplete element are ignored
		constexpr int itemValueCount = KVPairValuesGetter<ITEM>::vcount;
		const int itemCount = sec->ValueCount() / itemValueCount;

		if constexpr (std::is_array_v<T>)
		{
			T& arrayRef = *reinterpret_cast<T*>(outPtr);

			for (int i = 0; i < maMin(static_cast<int>(CArrayLenGetter<T>::len), itemCount); ++i)
				KV_GetValuesAt(*sec, i * itemValueCount, arrayRef[i]);
		}
		else
		{
			Array<ITEM>& arrayRef = *reinterpret_cast<T*>(outPtr);

			arrayRef.clear();
			arrayRef.reserve(itemCount);
			for (int i = 0; i < itemCount; ++i)
				KV_GetValuesAt(*sec, i * itemValueCount, arrayRef.append());
		}
		return true;
	}

	static WriteFunc GetWriteFunc()
	{
		if constexpr (HasValuesSetter<ITEM>)
			return &Write;
		else
			return nullptr;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		KVSection& sec = section.CreateSection(name);
		if constexpr (std::is_array_v<T>)
		{
			const T& arrayRef = *reinterpret_cast<const T*>(inPtr);
			for (int i = 0; i < static_cast<int>(CArrayLenGetter<T>::len); ++i)
				KVPairValuesSetter<ITEM>::Set(sec, arrayRef[i]);
		}
		else
		{
			const Array<ITEM>& arrayRef = *reinterpret_cast<const T*>(inPtr);
			for (int i = 0; i < arrayRef.numElem(); ++i)
				KVPairValuesSetter<ITEM>::Set(sec, arrayRef[i]);
		}
	}
};

// WriteDesc names every nested section of an embedded array "item"; ParseDesc ignores the names.
// A present key replaces an Array; C array elements are parsed over the current ones by index.
template<typename T>
struct DescFieldEmbeddedArray : public KVDescFieldInfo
{
	using ITEM = typename DescArrayItem<T>::Type;

	DescFieldEmbeddedArray(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, &Write, nullptr, GetDescArrayType(GetDescSectionType<typename ITEM::Desc>())) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		const KVSection* sec = section.FindSection(name);
		if (!sec)
			return true;

		if constexpr (std::is_array_v<T>)
		{
			T& arrayRef = *reinterpret_cast<T*>(outPtr);
			for (int i = 0; i < maMin(static_cast<int>(CArrayLenGetter<T>::len), sec->KeyCount()); ++i)
				KeyValues::ParseDesc(arrayRef[i], sec->KeyAt(i));
		}
		else
		{
			Array<ITEM>& arrayRef = *reinterpret_cast<T*>(outPtr);

			arrayRef.clear();
			arrayRef.reserve(sec->KeyCount());
			for (const KVSection& embSec : sec->Keys())
				KeyValues::ParseDesc(arrayRef.append(), embSec);
		}
		return true;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		KVSection& sec = section.CreateSection(name);
		if constexpr (std::is_array_v<T>)
		{
			const T& arrayRef = *reinterpret_cast<const T*>(inPtr);
			for (int i = 0; i < static_cast<int>(CArrayLenGetter<T>::len); ++i)
				KeyValues::WriteDesc(arrayRef[i], sec.CreateSection("item"));
		}
		else
		{
			const Array<ITEM>& arrayRef = *reinterpret_cast<const T*>(inPtr);
			for (int i = 0; i < arrayRef.numElem(); ++i)
				KeyValues::WriteDesc(arrayRef[i], sec.CreateSection("item"));
		}
	}
};

// Flags: a present key replaces the value. WriteDesc writes the names of the described flags set
// in the value, no key if the value is zero; the difference from a base is written even when zero (empty key).
template<typename T, typename FLAGS_DESC>
struct DescFieldFlags : public KVDescFieldInfo
{
	DescFieldFlags(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, &Write, &WriteDiff, GetDescNamesType(KVDESC_FLAGS, &FLAGS_DESC::GetFlags)) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		const KVSection* sec = section.FindSection(name);
		if (!sec)
			return true;

		T& flagsValue = *reinterpret_cast<T*>(outPtr);
		flagsValue = 0;

		for (EqStringRef flagName : sec->Values<EqStringRef>())
		{
			const int flagNameHash = StringId24(flagName, true);
			for (const KVDescFlagInfo& flagInfo : FLAGS_DESC::GetFlags())
			{
				if (flagInfo.nameHash == flagNameHash)
				{
					flagsValue |= flagInfo.value;
					break;
				}
			}
		}

		return true;
	}

	static void WriteFlagNames(KVSection& sec, int flagsValue)
	{
		for (const KVDescFlagInfo& flagInfo : FLAGS_DESC::GetFlags())
		{
			if (flagInfo.value && (flagsValue & flagInfo.value) == flagInfo.value)
				sec.AddValue(flagInfo.name.ToCString());
		}
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		const int flagsValue = static_cast<int>(*reinterpret_cast<const T*>(inPtr));
		if (flagsValue)
			WriteFlagNames(section.CreateSection(name), flagsValue);
	}

	static void WriteDiff(KVSection& section, const char* name, const void* inPtr, const void* basePtr)
	{
		const int flagsValue = static_cast<int>(*reinterpret_cast<const T*>(inPtr));
		if (flagsValue != static_cast<int>(*reinterpret_cast<const T*>(basePtr)))
			WriteFlagNames(section.CreateSection(name), flagsValue);
	}
};

// Enumeration: the first value of the key is one of the described names, an unknown name leaves the field
// unchanged. A value that is not described is not written.
template<typename T, typename NAMES_DESC>
struct DescFieldEnum : public KVDescFieldInfo
{
	DescFieldEnum(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, &Write, nullptr, GetDescNamesType(KVDESC_ENUM, &NAMES_DESC::GetFlags)) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		EqStringRef valueName;
		if (!section.Get(name).GetValues(valueName))
			return true;

		const int valueNameHash = StringId24(valueName, true);
		for (const KVDescFlagInfo& valueInfo : NAMES_DESC::GetFlags())
		{
			if (valueInfo.nameHash == valueNameHash)
			{
				*reinterpret_cast<T*>(outPtr) = static_cast<T>(valueInfo.value);
				break;
			}
		}
		return true;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		const int value = static_cast<int>(*reinterpret_cast<const T*>(inPtr));
		for (const KVDescFlagInfo& valueInfo : NAMES_DESC::GetFlags())
		{
			if (valueInfo.value == value)
			{
				section.CreateSection(name).AddValue(valueInfo.name.ToCString());
				break;
			}
		}
	}
};

// Repeated key: every key "name" of the section is one Array<ITEM> element in file order; present keys replace the array.
// An ITEM with Desc is parsed from / written into the key section, other ITEM types from / into the key values.
template<typename T>
struct DescFieldRepeated : public KVDescFieldInfo
{
	static_assert(!std::is_array_v<T>, "KV_DESC_REPEATED needs Array<T>");
	using ITEM = typename T::ITEM;

	DescFieldRepeated(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, GetWriteFunc(), nullptr, GetDescRepeatedType(GetItemType())) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		if (!section.FindSection(name))
			return true;

		Array<ITEM>& arrayRef = *reinterpret_cast<T*>(outPtr);
		arrayRef.clear();
		for (const KVSection& key : section.Keys(name))
		{
			if constexpr (HasDesc<ITEM>)
				KeyValues::ParseDesc(arrayRef.append(), key);
			else
				KV_GetValues(key, arrayRef.append());
		}
		return true;
	}

	static KVDescFieldType GetItemType()
	{
		if constexpr (HasDesc<ITEM>)
			return GetDescSectionType<typename ITEM::Desc>();
		else
			return GetDescValuesType<ITEM>();
	}

	static WriteFunc GetWriteFunc()
	{
		if constexpr (HasDesc<ITEM> || HasValuesSetter<ITEM>)
			return &Write;
		else
			return nullptr;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		const Array<ITEM>& arrayRef = *reinterpret_cast<const T*>(inPtr);
		for (int i = 0; i < arrayRef.numElem(); ++i)
		{
			KVSection& key = section.CreateSection(name);
			if constexpr (HasDesc<ITEM>)
				KeyValues::WriteDesc(arrayRef[i], key);
			else if constexpr (HasValuesSetter<ITEM>)
				KVPairValuesSetter<ITEM>::Set(key, arrayRef[i]);
		}
	}
};

// Repeated key merged by element id (the ID member of ITEM, which has a Desc): a key whose element id
// matches an element that was in the array before this parse (from a base) is parsed over that element,
// other keys are appended in file order. Elements of one section are never merged with each other.
// The difference from a base is written per element: new elements whole, changed ones as their difference.
template<typename T, auto ID>
struct DescFieldRepeatedKeyed : public KVDescFieldInfo
{
	static_assert(!std::is_array_v<T>, "KV_DESC_REPEATED_KEYED needs Array<T>");
	using ITEM = typename T::ITEM;
	static_assert(HasDesc<ITEM>, "KV_DESC_REPEATED_KEYED needs an element type with Desc");

	DescFieldRepeatedKeyed(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, &Write, &WriteDiff, GetDescRepeatedType(GetDescSectionType<typename ITEM::Desc>())) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		Array<ITEM>& arrayRef = *reinterpret_cast<T*>(outPtr);
		const int baseCount = arrayRef.numElem();
		for (const KVSection& key : section.Keys(name))
		{
			ITEM item;
			KeyValues::ParseDesc(item, key);

			const int baseIdx = FindDescItemById(arrayRef, baseCount, ID, item.*ID);
			if (baseIdx != -1)
				KeyValues::ParseDesc(arrayRef[baseIdx], key);
			else
				arrayRef.append(std::move(item));
		}
		return true;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		const Array<ITEM>& arrayRef = *reinterpret_cast<const T*>(inPtr);
		for (int i = 0; i < arrayRef.numElem(); ++i)
			KeyValues::WriteDesc(arrayRef[i], section.CreateSection(name));
	}

	static void WriteDiff(KVSection& section, const char* name, const void* inPtr, const void* basePtr)
	{
		const Array<ITEM>& arrayRef = *reinterpret_cast<const T*>(inPtr);
		const Array<ITEM>& baseRef = *reinterpret_cast<const T*>(basePtr);
		for (int i = 0; i < arrayRef.numElem(); ++i)
		{
			const ITEM& item = arrayRef[i];
			const int baseIdx = FindDescItemById(baseRef, baseRef.numElem(), ID, item.*ID);
			if (baseIdx == -1)
				KeyValues::WriteDesc(item, section.CreateSection(name));
			else
				WriteDescDiffSection(section, name, ITEM::Desc::GetFields(), &item, &baseRef[baseIdx]);
		}
	}
};

// Repeated key with user functions: PARSE reads each key into a new element, an element it refuses
// (returns false) is dropped; WRITE fills one new key per element. Present keys replace the array.
template<typename T, bool (*PARSE)(const KVSection& key, typename T::ITEM& out), void (*WRITE)(KVSection& key, const typename T::ITEM& in)>
struct DescFieldRepeatedCustom : public KVDescFieldInfo
{
	static_assert(!std::is_array_v<T>, "KV_DESC_REPEATED_CUSTOM needs Array<T>");
	using ITEM = typename T::ITEM;

	DescFieldRepeatedCustom(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, GetWriteFunc(), nullptr, GetDescRepeatedType({})) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		if (!section.FindSection(name))
			return true;

		Array<ITEM>& arrayRef = *reinterpret_cast<T*>(outPtr);
		arrayRef.clear();
		for (const KVSection& key : section.Keys(name))
		{
			if (!PARSE(key, arrayRef.append()))
				arrayRef.removeIndex(arrayRef.numElem() - 1);
		}
		return true;
	}

	static WriteFunc GetWriteFunc()
	{
		if constexpr (WRITE != nullptr)
			return &Write;
		else
			return nullptr;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		if constexpr (WRITE != nullptr)
		{
			const Array<ITEM>& arrayRef = *reinterpret_cast<const T*>(inPtr);
			for (const ITEM& item : arrayRef)
				WRITE(section.CreateSection(name), item);
		}
	}
};

// Repeated key with user functions merged by element id: PARSE reads each key into a new element to get
// its id; when the id matches an element that was in the array before this parse, PARSE reads the key again
// over that element (it decides what it replaces and what it merges), other elements are appended.
// The difference from a base is written per element: new and changed elements whole, so PARSE over an
// element must give back what WRITE wrote.
template<typename T, auto ID, bool (*PARSE)(const KVSection& key, typename T::ITEM& out), void (*WRITE)(KVSection& key, const typename T::ITEM& in)>
struct DescFieldRepeatedCustomKeyed : public KVDescFieldInfo
{
	static_assert(!std::is_array_v<T>, "KV_DESC_REPEATED_CUSTOM_KEYED needs Array<T>");
	using ITEM = typename T::ITEM;

	DescFieldRepeatedCustomKeyed(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, GetWriteFunc(), GetWriteDiffFunc(), GetDescRepeatedType({})) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		Array<ITEM>& arrayRef = *reinterpret_cast<T*>(outPtr);
		const int baseCount = arrayRef.numElem();
		for (const KVSection& key : section.Keys(name))
		{
			ITEM item;
			if (!PARSE(key, item))
				continue;

			const int baseIdx = FindDescItemById(arrayRef, baseCount, ID, item.*ID);
			if (baseIdx != -1)
				PARSE(key, arrayRef[baseIdx]);
			else
				arrayRef.append(std::move(item));
		}
		return true;
	}

	static WriteFunc GetWriteFunc()
	{
		if constexpr (WRITE != nullptr)
			return &Write;
		else
			return nullptr;
	}

	static WriteDiffFunc GetWriteDiffFunc()
	{
		if constexpr (WRITE != nullptr)
			return &WriteDiff;
		else
			return nullptr;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		if constexpr (WRITE != nullptr)
		{
			const Array<ITEM>& arrayRef = *reinterpret_cast<const T*>(inPtr);
			for (const ITEM& item : arrayRef)
				WRITE(section.CreateSection(name), item);
		}
	}

	static void WriteDiff(KVSection& section, const char* name, const void* inPtr, const void* basePtr)
	{
		if constexpr (WRITE != nullptr)
		{
			const Array<ITEM>& arrayRef = *reinterpret_cast<const T*>(inPtr);
			const Array<ITEM>& baseRef = *reinterpret_cast<const T*>(basePtr);
			for (const ITEM& item : arrayRef)
			{
				const int baseIdx = FindDescItemById(baseRef, baseRef.numElem(), ID, item.*ID);
				if (baseIdx != -1)
				{
					KVSection written;
					KVSection baseWritten;
					WRITE(written, item);
					WRITE(baseWritten, baseRef[baseIdx]);
					if (written.Equals(baseWritten))
						continue;
				}
				WRITE(section.CreateSection(name), item);
			}
		}
	}
};

// Positional value: the field is read from the values of the section itself starting at INDEX.
// Positional fields are written in the description order, so they must be described with increasing INDEX;
// they are always written, also as a difference from a base, so the following values keep their indices.
template<typename T, int INDEX>
struct DescFieldValue : public KVDescFieldInfo
{
	DescFieldValue(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, GetWriteFunc(), GetWriteDiffFunc(), GetDescPositionalType(GetDescValuesType<T>(), INDEX)) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		return KV_GetValuesAt(section, INDEX, *reinterpret_cast<T*>(outPtr)) > 0;
	}

	static WriteFunc GetWriteFunc()
	{
		if constexpr (HasValuesSetter<T>)
			return &Write;
		else
			return nullptr;
	}

	static WriteDiffFunc GetWriteDiffFunc()
	{
		if constexpr (HasValuesSetter<T>)
			return &WriteDiff;
		else
			return nullptr;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		ASSERT_MSG(section.ValueCount() == INDEX, "KV_DESC_VALUE(%s, %d) is written at value %d, describe positional values in index order", name, INDEX, section.ValueCount());
		KVPairValuesSetter<T>::Set(section, *reinterpret_cast<const T*>(inPtr));
	}

	static void WriteDiff(KVSection& section, const char* name, const void* inPtr, const void* basePtr)
	{
		Write(section, name, inPtr);
	}
};

// Custom field: PARSE reads the field from the key section "name" only when the key is present and must
// replace the field value; WRITE writes it into a new key section "name" (nullptr WRITE makes the field read-only),
// a WRITE that returns bool writes no key when it returns false (a field whose key presence is a value)
template<typename T, bool (*PARSE)(const KVSection& key, T& out), auto WRITE>
struct DescFieldCustom : public KVDescFieldInfo
{
	DescFieldCustom(int offset, const char* name) : KVDescFieldInfo(offset, name, &Parse, GetWriteFunc()) {}
	static bool Parse(const KVSection& section, const char* name, void* outPtr)
	{
		const KVSection* key = section.FindSection(name);
		if (!key)
			return true;
		return PARSE(*key, *reinterpret_cast<T*>(outPtr));
	}

	static WriteFunc GetWriteFunc()
	{
		if constexpr (WRITE != nullptr)
			return &Write;
		else
			return nullptr;
	}

	static void Write(KVSection& section, const char* name, const void* inPtr)
	{
		if constexpr (WRITE != nullptr)
		{
			KVSection& key = section.CreateSection(name);
			const T& value = *reinterpret_cast<const T*>(inPtr);
			if constexpr (std::is_same_v<decltype(WRITE(key, value)), bool>)
			{
				if (!WRITE(key, value))
					section.RemoveSection(&key);
			}
			else
				WRITE(key, value);
		}
	}
};
} // namespace kvdetail

template<typename T>
inline bool KeyValues::ParseDesc(T& descData, const KVSection& section)
{
	ParseDescFields(T::Desc::GetFields(), &descData, section);
	return true;
}

template<typename T>
inline void KeyValues::WriteDesc(const T& descData, KVSection& section)
{
	WriteDescFields(T::Desc::GetFields(), &descData, section);
}

template<typename T>
inline void KeyValues::WriteDesc(const T& descData, KVSection& section, const T& baseData)
{
	WriteDescFields(T::Desc::GetFields(), &descData, section, &baseData);
}
