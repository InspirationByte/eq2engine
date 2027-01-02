# KeyValues

`framework/utils/KeyValues.h` implements the engine's lightweight JSON-like key-value format. It is
used for configuration (`E2.CONFIG`), UI layouts (`.res`), localization, shader package info and
most other text data. The file is part of `frameworkLib` and is not included by `core_common.h`:

```cpp
#include "utils/KeyValues.h"
```

The template implementation (value iterators, value getters and setters, `ParseDesc` /
`WriteDesc`) lives in `KeyValues.inl`, included at the end of `KeyValues.h`; the description
structures are in `KeyValuesDesc.h` and the `KV_DESC_*` macros in `KeyValues.h`.

## Data model

Everything is a `KVSection`:

- `name` — key name;
- `values` — zero or more typed values (`KVPairValue`: string, int, float, bool, or a nested section);
- `keys` — nested child sections (when the key has a `{ ... }` block).

A parsed file is a root `KVSection` whose `keys` are the top-level keys of the file. Key names are
matched case-insensitively by hash.

## Text format (V2, default)

```
// DO NOT DELETE

ApplicationDebug
{
	// FullCrashDumps;
	PrintLeaksOnExit;					// key without values
	ForceLogApplications				// key with several values (array)
		"DrvSyn"
		"Editor"
		"egfMan";
}

FileSystem
{
	EngineDataDir		"E2Base";		// key with a single value
	DefaultGameDir	 	"GameData";
	UseSourceControl 	p4;				// unquoted value
}

SourceControl p4						// key with a value and a nested section
{
	AutoCheckoutPrompt 0;
	ChangelistDesc	"+auto $APP_NAME$";
}
```

- A key is followed by values separated by whitespace. A key without a section must end with `;`
  (see the examples above): a newline does not terminate an entry, so without the `;` the following
  tokens are read as more values of the same key. A `{ ... }` section also ends the value list.
- Values may be unquoted (no spaces or special characters) or quoted; quoted strings support
  escapes such as `\n`, `\t`, `\"`.
- `//` and `/* ... */` comments.
- Values are stored as strings in V2; they are converted when read as `int`/`float`/`bool`.

## Text format (V3, `$schema_kv3`) — experimental

V3 is experimental and not widely used; prefer V2 for new files unless V3 features are needed.

A file starting with `$schema_kv3` is parsed with the V3 rules, which add typed values, arrays and
section values:

```
$schema_kv3

panel
{
	position 		int: [0, 0];					// typed array
	size 			int: [640, 480];

	child [file "resources/ui_partial/menu_fonts.res"];	// array of values

	child [image "background"]						// key with values and a section
	{
		path			"ui/ui_menu_bg1";
		align			[vcenter, hcenter];
		scaling			aspecth;
		textWeight		float: 0.05;				// typed single value
	}

	%script											// '%' key: {} content is a raw string
	{
		function step(dt)
			ui.fade.transform.position = vec2(1,2)
		end
	}
}
```

- `type: value` or `type: [v1, v2, ...]` — typed values; types are `int`, `float`, `bool`
  (strings are the default).
- `[a, b, c]` — array of values; elements are separated by `,` or whitespace.
- The same key name may repeat (`child` above); iterate with `Keys("child")`.
- `%` at the start of a key name (`%script`) means the content inside the following `{ }` is not
  parsed and is stored as a raw string value (used for embedded scripts). The key name is stored
  without `%`.

## Loading and saving

```cpp
KVSection root;

// from a file stream
IFileStreamPtr file = g_fileSystem->Open("resources/ui_title.res", FS_OPEN_READ, SP_MOD);
if (!file || !KeyValues::Parse(file, root))
	return false;

// from a memory buffer
KeyValues::ParseText(buffer, bufferSize, root, fileName);
KeyValues::IsTextValid(buffer, bufferSize);	// ParseText only prints the errors of the text, this returns false

// writing
KeyValues::WriteText(outStream, root);
KeyValues::WriteBinary(outStream, root);	// binary form, read back with ParseBinary
```

`KV_LoadFromFile` is deprecated; open the stream through `g_fileSystem` and call `KeyValues::Parse`.
Parse errors are reported to the log with the file name and line.

The binary form is also the wire format of the RPC messages
([network_rpc_overview.md](network_rpc_overview.md#binary-keyvalues)). `ParseBinary` checks every
count and length against the rest of the stream and limits the nesting depth, so broken or foreign
data fails the parse; `WriteBinary` gives equal bytes for equal sections.

## Reading values

### Finding keys

```cpp
// Get: returns an empty default section when the key is missing, never null
const KVSection& fsSec = root.Get("FileSystem");

// FindSection: returns nullptr when the key is missing
const KVSection* regionalCfg = root.FindSection("RegionalSettings", KV_FLAG_SECTION);
if (!regionalCfg)
	return;
```

Search flags (`EKVSearchFlags`, also accepted by `Keys()`): `KV_FLAG_SECTION` — key must have
nested keys, `KV_FLAG_NOVALUE` — key must have no values, `KV_FLAG_ARRAY` — key must have more than
one value.

### Typed getters

`GetValues(out...)` reads consecutive values into the given variables and returns how many were
read. Variables keep their previous values when the key has fewer values, so initialize them with
defaults first.

```cpp
EqString language = "english";
regionalCfg->Get("DefaultLanguage").GetValues(language);

int maxLines = 10;
bool enable = true;
consoleSec.Get("MaxLines").GetValues(maxLines);
consoleSec.Get("Enable").GetValues(enable);

maIntVec2 position;							// vector types consume 2/3/4 values
panelSec.Get("position").GetValues(position);

EqString type, name;
childSec.GetValues(type, name);				// child [image "background"] -> "image", "background"
```

- `GetValuesAt(index, out...)` starts reading at a value index.
- `TryGetValues(out...)` / `TryGetValuesAt(...)` return a `KVValues` object that writes the results
  to the variables when destroyed; call `Cancel()` on it to discard them. Convert it to `int` for
  the number of values read.
- Supported types: `const char*`, `EqString`, `EqStringRef`, `int`, `uint`, `int8`…`uint16`,
  `float`, `bool`, `TVec2D`/`TVec3D`/`TVec4D` (`maVec2`, `maIntVec2`, ...), `maColor`.
- `KV_GetValueString`, `KV_GetValueInt`, `KV_GetVector3D` and other `KV_Get*` functions are
  deprecated for direct use; prefer `GetValues`.

### Iterating

```cpp
// all keys of a section
for (const KVSection& key : root.Keys())
	Msg("%s\n", key.GetName());

// keys with a given name only
for (const KVSection& childSec : panelSec.Keys("child"))
	...

// values of a key as a given type
for (EqStringRef appName : debugSec.Get("ForceLogApplications").Values<EqStringRef>())
	...

for (maVec2 point : sec.Get("points").Values<maVec2>())	// steps by 2 values
	...
```

Low-level access: `KeyCount()`, `KeyAt(i)`, `ValueCount()`, `ValueAt(i)` (`KVPairValue` with
`GetString`, `GetInt`, `GetFloat`, `GetBool`), `IsSection()`, `IsArray()`, `GetType()`.

## Building and modifying

```cpp
KVSection root;
KVSection& sec = root.CreateSection("Console");
sec.SetKey("MaxLines", 10);		// creates or replaces the key
sec.SetKey("Enable", true);
sec.AddKey("Font", "Roboto");		// always adds a new key, even if the name exists

KVSection& langs = root.CreateSection("Languages");
langs.AddValue("English");
langs.AddValue("Russian");
```

- `SetKey` / `AddKey` accept strings, numbers, bools and vectors and return the section itself, so
  calls can be chained: `section.SetKey("model", path).SetKey("castShadow", false);`
- `AddValue` / `SetValue(value, idx)` edit the values of a key.
- `RemoveSectionByName(name, removeAll)`, `RemoveSection(sec)`, `Clear()`, `ClearValues()`.
- `Clone()` (new section outside the pool), `CopyTo(dest)`, `MergeFrom(base, recursive)`.
- `Equals(other)`: same names (case-insensitive), value strings and nested keys in the same order.

### Lua tables with types

`KVSection:FromTable(tbl, true, nil, true)` of `eqKeyValues.lua` keeps the types, `ToTable` reads them back. The key `__type` has
the name of the type:

```
bombsLeft 3;
target
{
	__type Vector3D;
	x 1.5;
	y -2;
	z 3;
};
```

- `__type` is the name from the metatable. The type has `__kvwrite` (returns the fields) and `__kvread` (makes the value from
  them), in `eqVectorMath.lua` for the vectors and `Quaternion`. A section with an unknown `__type` is read as a plain table.
- `__type table` marks empty tables and the root section, so that lists of one element stay lists.
- Numbers are 32 bit int and float. The binary form keeps the type of each value. The text form does not: bools are read as 0
  and 1, numeric strings as numbers (as strings with `autoConvert = false`, together with the numbers).

## Description-based parsing and writing (`KeyValuesDesc.h`)

Plain structures can be filled from a section with field descriptions, and written back into a
section with the same descriptions. Field names in the description are the key names in the file;
fields whose keys are missing keep their default values. Reference usage:
`tests/ds/keyvalues_tests.cpp` (`DescParser`, `DescWriter`, `DescOverlay`, `DescWriteDiff`,
`DescKeyedMerge`).

```cpp
enum ETestFlags : int
{
	TEST_FLAGS_NONE,
	TEST_FLAG1 = (1 << 0),
	TEST_FLAG2 = (1 << 1),
	TEST_FLAG3 = (1 << 2),
};

BEGIN_KEYVALUES_FLAGS_DESC(ETestFlags)
	KV_FLAG_DESC(ETestFlags::TEST_FLAG1, "flag1")
	KV_FLAG_DESC(ETestFlags::TEST_FLAG2, "flag2")
	KV_FLAG_DESC(ETestFlags::TEST_FLAG3, "flag3")
END_KEYVALUES_FLAGS_DESC

struct EmbeddedDef
{
	DEFINE_KEYVALUES_DESC();
	int embeddedFlags{ TEST_FLAGS_NONE };
};

BEGIN_KEYVALUES_DESC(EmbeddedDef)
	KV_DESC_FLAGS(embeddedFlags, ETestFlags)
END_KEYVALUES_DESC

struct GeomInstanceDef
{
	DEFINE_KEYVALUES_DESC();
	Array<EqString>		bodyGroups{ PP_SL };
	Array<EmbeddedDef>	arrayOfEmbedded{ PP_SL };
	EqString			model;
	EmbeddedDef			embedded;
	bool				staticShadowmap{ false };
	bool				castShadow{ true };
};

BEGIN_KEYVALUES_DESC(GeomInstanceDef)
	KV_DESC_FIELD(model)
	KV_DESC_FIELD(staticShadowmap)
	KV_DESC_FIELD(castShadow)
	KV_DESC_EMBEDDED(embedded)
	KV_DESC_ARRAY_FIELD(bodyGroups)
	KV_DESC_ARRAY_EMBEDDED(arrayOfEmbedded)
END_KEYVALUES_DESC

// usage
GeomInstanceDef def;
KeyValues::ParseDesc(def, section);

// writing back: appends one key per field to the section
KVSection outSection;
KeyValues::WriteDesc(def, outSection);
```

Matching file contents:

```
model				"weapons/w_har77.egf";
castShadow			0;
staticShadowmap		1;
embedded
{
	embeddedFlags	flag1 flag3;
}
bodyGroups			body1 hat case;
arrayOfEmbedded
{
	embed1 { embeddedFlags flag1 flag3; }
	embed2 { embeddedFlags flag2; }
}
```

- `DEFINE_KEYVALUES_DESC()` goes inside the structure declaration; `BEGIN_KEYVALUES_DESC` /
  `END_KEYVALUES_DESC` and `BEGIN_KEYVALUES_FLAGS_DESC` / `END_KEYVALUES_FLAGS_DESC` go in a `.cpp`.
- For `KV_DESC_ARRAY_EMBEDDED` the names of the nested keys (`embed1`, `embed2`) are not used; each
  nested key becomes one array element in order.

| Macro | Field kind |
|---|---|
| `KV_DESC_FIELD(name)` | Value(s) of key `name` read with `GetValues` |
| `KV_DESC_FIELD_NAMED(name, "key")` | Same, from key `key` (a script key that is not a valid field name, such as `static`) |
| `KV_DESC_OPTIONAL(name)` / `KV_DESC_OPTIONAL_NAMED(name, "key")` | `KVOptional<T>`: `value` read like `KV_DESC_FIELD`, `set` becomes true when the key has the values; a missing key leaves both unchanged, so the user code applies its own default (one computed from other data, for example) |
| `KV_DESC_EMBEDDED(name)` | Nested structure with its own `Desc`, read from section `name` |
| `KV_DESC_ARRAY_FIELD(name)` | `Array<T>` or C array filled from the values of key `name`; an element takes as many values as its type (3 for `maVec3`), trailing values of an incomplete element are ignored |
| `KV_DESC_ARRAY_EMBEDDED(name)` | `Array<T>` or C array of structures, one per nested key of `name` |
| `KV_DESC_SECTION("key", descName)` | Fields of this same structure kept in the nested section `key`, described by a second description of the structure (`DEFINE_KEYVALUES_DESC_TYPE(descName)`) |
| `KV_DESC_FLAGS(name, enumType)` / `KV_DESC_FLAGS_NAMED(name, "key", enumType)` | Bit flags combined from value names, matched case-insensitively |
| `KV_DESC_ENUM(name, enumType)` / `KV_DESC_ENUM_NAMED(name, "key", enumType)` | One of the names described with `BEGIN_KEYVALUES_FLAGS_DESC(enumType)`; an unknown name leaves the field unchanged |
| `KV_DESC_CUSTOM(name, parseFunc, writeFunc)` / `KV_DESC_CUSTOM_NAMED(name, "key", parseFunc, writeFunc)` | Any type, read by `parseFunc` from the key section `name` (or `key`) |
| `KV_DESC_REPEATED(name)` / `KV_DESC_REPEATED_NAMED(name, "key")` | `Array<T>`, one element per key `name` (or `key`) at this level, in file order |
| `KV_DESC_REPEATED_CUSTOM(name, "key", parseFunc, writeFunc)` | `Array<T>`, one element per key `key`, read by `parseFunc`; an element it refuses is dropped |
| `KV_DESC_REPEATED_KEYED(name, "key", idField)` | Like `KV_DESC_REPEATED` for elements with a `Desc`, merged over a base by the element member `idField` (see [Overlay](#overlay-and-difference-writing)) |
| `KV_DESC_REPEATED_CUSTOM_KEYED(name, "key", idField, parseFunc, writeFunc)` | Like `KV_DESC_REPEATED_CUSTOM`, merged over a base by `idField` |
| `KV_DESC_VALUE(name, index)` | Value(s) of the section itself starting at value `index` |

Each field description holds a parse and a write function. `KeyValues::WriteDesc(def, section)`
is the inverse of `ParseDesc`: `ParseDesc` of the written section, directly or after a
`WriteText` / `WriteBinary` round trip, gives back the same values. It appends keys in the
description order and does not replace keys already in the section, so write into an empty section.

| Macro | Written as |
|---|---|
| `KV_DESC_FIELD(name)` | Key `name` with the field values (a vector or `maColor` writes one value per component) |
| `KV_DESC_OPTIONAL(name)` | Key `name` with the value only when `set`, no key otherwise |
| `KV_DESC_EMBEDDED(name)` | Section `name` with the nested description written into it |
| `KV_DESC_ARRAY_FIELD(name)` | Key `name` with one value per element: all `N` elements of a C array, the `Array<T>` elements in order; the key is written even if the array is empty |
| `KV_DESC_ARRAY_EMBEDDED(name)` | Section `name` with one nested section `item` per element |
| `KV_DESC_FLAGS(name, enumType)` | Key `name` with the names of the described flags whose bits are all set; no key if the value is zero. Bits without a flag description are not written |
| `KV_DESC_SECTION("key", descName)` | Section `key` with the fields of `descName` |
| `KV_DESC_ENUM(name, enumType)` | Key `name` with the name of the value; no key if the value has no name |
| `KV_DESC_CUSTOM(name, parseFunc, writeFunc)` | Key section `name` filled by `writeFunc`; not written if `writeFunc` is `nullptr` or returns false |
| `KV_DESC_REPEATED(name)` / `KV_DESC_REPEATED_NAMED(name, "key")` | One key per element |
| `KV_DESC_REPEATED_CUSTOM(name, "key", parseFunc, writeFunc)` | One key per element filled by `writeFunc`; not written if `writeFunc` is `nullptr` |
| `KV_DESC_VALUE(name, index)` | Values appended to the section itself; positional fields must be described in increasing `index` order (asserted) |

Values are written by `KVPairValuesSetter<T>`, the counterpart of `KVPairValuesGetter<T>`, with
specializations for strings (`const char*`, `EqString`, `EqStringRef`), `bool`, integer types,
`float`, `FReal`, `TVec2D` / `TVec3D` / `TVec4D` and `maColor`. A `KV_DESC_FIELD` or
`KV_DESC_ARRAY_FIELD` whose (element) type has only a getter, such as the ImGui style values in
`shared/imgui_backend/imgui_host.cpp`, gets no write function and `WriteDesc` skips it. Floats are
written as text with `%g` (six significant digits), so the text round trip is exact only for
values representable in that form.

### Repeated keys and positional values

Script formats such as the egfCa model scripts repeat a key at one level and put the element data
on the key line, with an optional section body:

```
addMotionPackage "anims/a.mop";
attachment "muzzle" "gun" 1 2 3 0 90 0;
lod 10 { model "lod1"; }
bodygroup "body" "ref_body";
bodygroup "hats" { model "hat1"; model "hat2"; }
```

`KV_DESC_REPEATED` describes an `Array<T>` field filled from every key of that name at the current
level, in file order. An element type with its own `Desc` is parsed from the key section (its
values and nested keys); any other element type is read from the key values, like `KV_DESC_FIELD`.
`KV_DESC_REPEATED_NAMED` sets the key name when it differs from the field name. Unlike
`KV_DESC_ARRAY_EMBEDDED`, there is no container section around the elements.

`KV_DESC_VALUE(field, index)` reads a field from the values of the section being parsed, starting
at value `index`; a vector takes as many values as it has components. Together with ordinary fields
in the same description it covers keys that have both values and a section body:

```cpp
struct AttachmentDef
{
	DEFINE_KEYVALUES_DESC();
	EqString	name;
	EqString	bone;
	maVec3	position{ vec3_zero };
	maVec3	rotation{ vec3_zero };
};

BEGIN_KEYVALUES_DESC(AttachmentDef)
	KV_DESC_VALUE(name, 0)
	KV_DESC_VALUE(bone, 1)
	KV_DESC_VALUE(position, 2)	// values 2..4
	KV_DESC_VALUE(rotation, 5)
END_KEYVALUES_DESC

struct BodyGroupDef
{
	DEFINE_KEYVALUES_DESC();
	EqString		name;
	EqString		reference;		// bodygroup "body" "ref_body";
	Array<EqString>	models{ PP_SL };	// bodygroup "hats" { model "hat1"; model "hat2"; }
};

BEGIN_KEYVALUES_DESC(BodyGroupDef)
	KV_DESC_VALUE(name, 0)
	KV_DESC_VALUE(reference, 1)
	KV_DESC_REPEATED_NAMED(models, "model")
END_KEYVALUES_DESC

// in the model script description
	KV_DESC_REPEATED_NAMED(motionPackages, "addMotionPackage")	// Array<EqString>
	KV_DESC_REPEATED_NAMED(attachments, "attachment")			// Array<AttachmentDef>
	KV_DESC_REPEATED_NAMED(bodyGroups, "bodygroup")			// Array<BodyGroupDef>
```

Limitations:

- `ParseDesc` walks the description, not the file: the order of keys with one name is kept, the
  relative order of keys with different names is lost, and `WriteDesc` writes the fields in the
  description order.
- Key names are matched case-insensitively; `WriteDesc` writes the name from the description.
- A missing positional value keeps the field default; a field that occupies a value index must be
  written for the following positional fields to keep their indices.

### Custom fields

`KV_DESC_CUSTOM` gives one key its own parse and write code: values in a special form, nested keys
of a type without a `Desc`, conversions. The functions get the key section `name` and the field
with its type, and are passed as template arguments, so they are named functions (not lambdas)
declared before the description block:

```cpp
struct TestRange
{
	int from{ 0 };
	int to{ 0 };
};

// range { from 1; to 5; }
static bool kvTestParseRange(const KVSection& key, TestRange& out)
{
	key.Get("from").GetValues(out.from);
	key.Get("to").GetValues(out.to);
	return true;
}

static void kvTestWriteRange(KVSection& key, const TestRange& in)
{
	key.SetKey("from", in.from);
	key.SetKey("to", in.to);
}

BEGIN_KEYVALUES_DESC(SomeDef)
	KV_DESC_CUSTOM(range, kvTestParseRange, kvTestWriteRange)
	KV_DESC_CUSTOM(valueCount, kvTestParseValueCount, nullptr)	// read-only
END_KEYVALUES_DESC
```

`parseFunc` is called only when the key is present and must replace the field value (clear the
arrays it fills), so a description can be parsed over a base (see
[Overlay](#overlay-and-difference-writing)). `writeFunc` gets a new empty key section `name`
appended by `WriteDesc`. A `writeFunc` that returns `bool` writes no key when it returns false: a
field whose key presence is a value (the `bones` section of a physics object makes a ragdoll, even
empty) is not written when it is not set.
`KV_DESC_CUSTOM_NAMED` sets the key name when it differs from the field name.

`KV_DESC_REPEATED_CUSTOM` is the repeated form: `parseFunc(const KVSection& key, ITEM& out)` is
called for every key `key` at this level with a new element and returns false to drop it (an
invalid key line), `writeFunc(KVSection& key, const ITEM& in)` fills one new key per element. The
egfCa model script description in `shared/egf/EGFGenerator.cpp` uses it for keys whose form depends
on the value count (`model <name> <file>` or `model <name> { <files> }`).
A type whose form is only a fixed number of values can instead specialize `KVPairValuesGetter` /
`KVPairValuesSetter` and use `KV_DESC_FIELD`.

### Overlay and difference writing

`ParseDesc` can parse a section over a structure filled before, for example a base description
that a derived one overrides. Where the base comes from (a `base` key, an included file, a
registry of descriptions) is decided by the calling code: KVDesc has no base key of its own. The
caller parses the chain from the root to the derived section:

```cpp
ModelScriptDesc desc;
KeyValues::ParseDesc(desc, baseSection);		// the base
KeyValues::ParseDesc(desc, derivedSection);		// the overrides
```

Every field kind follows one rule: a missing key leaves the field unchanged, a present key replaces
it.

| Field kind | Present key |
|---|---|
| `FIELD`, `OPTIONAL`, `VALUE` | Replaces the values it has (`OPTIONAL` becomes `set`) |
| `EMBEDDED`, `SECTION` | Parsed over the nested structure, field by field |
| `ARRAY_FIELD`, `ARRAY_EMBEDDED` | Replaces an `Array<T>`; C array elements are replaced (parsed over) by index |
| `FLAGS` | Replaces the flags; an empty key (`flags;`) resets them to zero |
| `ENUM` | Replaces the value when the name is known |
| `CUSTOM` | `parseFunc` replaces the value; it is not called for a missing key |
| `REPEATED`, `REPEATED_CUSTOM` | The keys of the section replace the whole array |
| `REPEATED_KEYED` | An element whose `idField` matches an element of the base is parsed over it, the others are appended in file order |
| `REPEATED_CUSTOM_KEYED` | `parseFunc` reads the key into a new element for its id; when the id matches an element of the base, `parseFunc` reads the key again over that element (it decides what to replace and what to merge), the others are appended |

Keyed fields match only the elements that were in the array before the section was parsed, so two
keys with one id in a section stay two elements, as without a base. Ids are compared with
`operator==` (case-sensitive for `EqString`).

`KeyValues::WriteDesc(def, section, baseDef)` writes only what differs from `baseDef`, so parsing
the base and then the written section gives `def` back. The caller writes its own base reference
into the section next to the difference.

- A field is written whole when its written form differs from the base one (`KVSection::Equals` of
  the two written sections); `EMBEDDED` and `SECTION` write the difference of the nested structure.
- `REPEATED_KEYED` writes the elements whose id is not in the base whole and the changed ones as their
  difference; `REPEATED_CUSTOM_KEYED` writes new and changed elements whole (so `parseFunc` over a base
  element must give back what `writeFunc` wrote); unchanged elements are not
  written.
- `VALUE` fields are always written, so the following positional values keep their indices (a
  changed keyed element repeats its whole key line).
- `FLAGS` that differ are written even when zero, as an empty key.

What a derived section cannot express: removing a base element of a repeated field, clearing a
repeated field (no keys means no change), unsetting a `KVOptional` that the base sets.

`DEFINE_KEYVALUES_DESC_TYPE(descName)` / `BEGIN_KEYVALUES_DESC_TYPE(classname, descName)` define a
description outside the structure, or a second one of the same structure for `KV_DESC_SECTION`:

```cpp
// fog 1 { fog_far 300; }
struct EnvDef
{
	DEFINE_KEYVALUES_DESC();
	DEFINE_KEYVALUES_DESC_TYPE(FogDesc);
	bool	fogEnable{ false };
	float	fogFar{ 200.0f };
};

BEGIN_KEYVALUES_DESC_TYPE(EnvDef, EnvDef::FogDesc)
	KV_DESC_VALUE(fogEnable, 0)
	KV_DESC_FIELD_NAMED(fogFar, "fog_far")
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(EnvDef)
	KV_DESC_SECTION("fog", FogDesc)
END_KEYVALUES_DESC
```

### Field types

`KVDescFieldInfo::type` (`KVDescFieldType`) tells what the key of a field holds, so editors and scripts
can work with a description without knowing the structure: `kind` (values, flags, enum, section or
custom), the type and the number of the values of one element, `isArray` / `isRepeated`,
`valueIndex` of a positional field, `getNames` of flags and enums, `getFields` of a nested description.
A `KVPairValuesGetter` specialization gives the value type as `vtype` next to `vcount`.
`KeyValues::ParseDescFields` / `WriteDescFields` parse and write by `ArrayCRef<KVDescFieldInfo>` and a
`void*`. Types bound to Lua get the same with `EQSCRIPT_BIND_KVDESC`, see
[scripting_esl_overview.md](scripting_esl_overview.md#keyvalues-descriptions--esl_kvdesch).

## Custom tokenizing

`KeyValues::Tokenizer(buffer, size, fileName, startLine, callback)` runs only the lexer and calls
the callback for each token (`t` text token, `b` break, `s+`/`s-` section depth, ...). Return
`KV_PARSE_RESUME` to continue. It is used for formats that only borrow the KeyValues syntax, such as
localization files (`core/e2core/Localize.cpp`).
