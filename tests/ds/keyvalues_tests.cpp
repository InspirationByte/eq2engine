#include <gtest/gtest.h>
#include <gtest/gtest-spi.h>

#include "core/core_common.h"
#include "utils/KeyValues.h"

enum ETestFlags : int
{
	TEST_FLAGS_NONE,

	TEST_FLAG1 = (1 << 0),
	TEST_FLAG2 = (1 << 1),
	TEST_FLAG3 = (1 << 2),
	TEST_FLAG4 = (1 << 3),
};

BEGIN_KEYVALUES_FLAGS_DESC(ETestFlags)
	KV_FLAG_DESC(ETestFlags::TEST_FLAG1, "flag1")
	KV_FLAG_DESC(ETestFlags::TEST_FLAG2, "flag2")
	KV_FLAG_DESC(ETestFlags::TEST_FLAG3, "flag3")
	KV_FLAG_DESC(ETestFlags::TEST_FLAG4, "flag4")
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
	EqString		model;
	EmbeddedDef		embedded;
	bool			staticShadowmap{ false };
	bool			castShadow{ true };
};

BEGIN_KEYVALUES_DESC(GeomInstanceDef)
	KV_DESC_FIELD(model)
	KV_DESC_FIELD(staticShadowmap)
	KV_DESC_FIELD(castShadow)
	KV_DESC_EMBEDDED(embedded)
	KV_DESC_ARRAY_FIELD(bodyGroups)
	KV_DESC_ARRAY_EMBEDDED(arrayOfEmbedded)
END_KEYVALUES_DESC

//-----------------------------------------------

TEST(KEYVALUES_TESTS, DescParser)
{
	KVSection section;
	section.SetKey("model", "weapons/w_har77.egf")
		.SetKey("castShadow", false)
		.SetKey("staticShadowmap", true);

	KVSection& embeddedSec = section.CreateSection("embedded");
	{
		KVSection& flagsSec = embeddedSec.CreateSection("embeddedFlags");
		flagsSec.AddValue("flag1");
		flagsSec.AddValue("flag3");
	}

	KVSection& bodyGroupsSec = section.CreateSection("bodyGroups");
	bodyGroupsSec.AddValue("body1");
	bodyGroupsSec.AddValue("hat");
	bodyGroupsSec.AddValue("case");

	KVSection& arrayOfEmbeddedSec = section.CreateSection("arrayOfEmbedded");
	{
		KVSection& embeddedSec = arrayOfEmbeddedSec.CreateSection("embed1");
		{
			KVSection& flagsSec = embeddedSec.CreateSection("embeddedFlags");
			flagsSec.AddValue("flag1");
			flagsSec.AddValue("flag4");
		}
	}
	{
		KVSection& embeddedSec = arrayOfEmbeddedSec.CreateSection("embed2");
		{
			KVSection& flagsSec = embeddedSec.CreateSection("embeddedFlags");
			flagsSec.AddValue("flag2");
		}
	}

	GeomInstanceDef testDesc;
	KeyValues::ParseDesc(testDesc, section);

	EXPECT_EQ(testDesc.castShadow, false);
	EXPECT_EQ(testDesc.staticShadowmap, true);
	EXPECT_EQ(testDesc.model, "weapons/w_har77.egf");
	EXPECT_EQ(testDesc.bodyGroups.numElem(), 3);
	EXPECT_EQ(testDesc.bodyGroups[1], "hat");
	EXPECT_EQ(testDesc.bodyGroups[2], "case");
	EXPECT_EQ(testDesc.arrayOfEmbedded.numElem(), 2);
	EXPECT_EQ(testDesc.arrayOfEmbedded[0].embeddedFlags, TEST_FLAG1 | TEST_FLAG4);
	EXPECT_EQ(testDesc.arrayOfEmbedded[1].embeddedFlags, TEST_FLAG2);
}

TEST(KEYVALUES_TESTS, SerializeDeserialize)
{
	CMemoryStream memStreamText(PP_SL);
	CMemoryStream memStreamBin(PP_SL);
	memStreamText.Open(FS_OPEN_WRITE);
	memStreamBin.Open(FS_OPEN_WRITE);
	{
		KVSection section;
		section.SetKey("model", "weapons/w_har77.egf")
			.SetKey("castShadow", false)
			.SetKey("staticShadowmap", true);

		KVSection& embeddedSec = section.CreateSection("embedded");
		{
			KVSection& flagsSec = embeddedSec.CreateSection("embeddedFlags");
			flagsSec.AddValue("flag1");
			flagsSec.AddValue("flag3");
		}

		KVSection& bodyGroupsSec = section.CreateSection("bodyGroups");
		bodyGroupsSec.AddValue("body1");
		bodyGroupsSec.AddValue("hat");
		bodyGroupsSec.AddValue("case");

		KVSection& arrayOfEmbeddedSec = section.CreateSection("arrayOfEmbedded");
		{
			KVSection& embeddedSec = arrayOfEmbeddedSec.CreateSection("embed1");
			{
				KVSection& flagsSec = embeddedSec.CreateSection("embeddedFlags");
				flagsSec.AddValue("flag1");
				flagsSec.AddValue("flag4");
			}
		}
		{
			KVSection& embeddedSec = arrayOfEmbeddedSec.CreateSection("embed2");
			{
				KVSection& flagsSec = embeddedSec.CreateSection("embeddedFlags");
				flagsSec.AddValue("flag2");
			}
		}

		KeyValues::WriteText(&memStreamText, section);
		KeyValues::WriteBinary(&memStreamBin, section);
	}

	// TEST: Deserialize text stream
	{
		KVSection deserSection;
		KeyValues::Parse(&memStreamText, deserSection);

		GeomInstanceDef testDesc;
		KeyValues::ParseDesc(testDesc, deserSection);

		EXPECT_EQ(testDesc.castShadow, false);
		EXPECT_EQ(testDesc.staticShadowmap, true);
		EXPECT_EQ(testDesc.model, "weapons/w_har77.egf");
		EXPECT_EQ(testDesc.bodyGroups.numElem(), 3);
		EXPECT_EQ(testDesc.bodyGroups[1], "hat");
		EXPECT_EQ(testDesc.bodyGroups[2], "case");
		EXPECT_EQ(testDesc.arrayOfEmbedded.numElem(), 2);
		EXPECT_EQ(testDesc.arrayOfEmbedded[0].embeddedFlags, TEST_FLAG1 | TEST_FLAG4);
		EXPECT_EQ(testDesc.arrayOfEmbedded[1].embeddedFlags, TEST_FLAG2);
	}

	// TEST: Deserialize binary stream
	{
		KVSection deserSection;
		KeyValues::Parse(&memStreamBin, deserSection);

		GeomInstanceDef testDesc;
		KeyValues::ParseDesc(testDesc, deserSection);

		EXPECT_EQ(testDesc.castShadow, false);
		EXPECT_EQ(testDesc.staticShadowmap, true);
		EXPECT_EQ(testDesc.model, "weapons/w_har77.egf");
		EXPECT_EQ(testDesc.bodyGroups.numElem(), 3);
		EXPECT_EQ(testDesc.bodyGroups[1], "hat");
		EXPECT_EQ(testDesc.bodyGroups[2], "case");
		EXPECT_EQ(testDesc.arrayOfEmbedded.numElem(), 2);
		EXPECT_EQ(testDesc.arrayOfEmbedded[0].embeddedFlags, TEST_FLAG1 | TEST_FLAG4);
		EXPECT_EQ(testDesc.arrayOfEmbedded[1].embeddedFlags, TEST_FLAG2);
	}


}
//-----------------------------------------------

struct TestRange
{
	int from{ 0 };
	int to{ 0 };
};

// custom field written as a section with nested keys: range { from 1; to 5; }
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

// read-only custom field: the number of values of the key
static bool kvTestParseValueCount(const KVSection& key, int& out)
{
	out = key.ValueCount();
	return true;
}

struct WriteDescTestDef
{
	DEFINE_KEYVALUES_DESC();
	EqString			name;
	bool				enabled{ false };
	int					count{ 0 };
	float				scale{ 0.0f };
	uint8				small{ 0 };
	maVec3			position{ vec3_zero };
	maIntVec2			cell{ 0 };
	maColor				color{ 0.0f, 0.0f, 0.0f, 0.0f };
	int					flags{ TEST_FLAGS_NONE };
	int					noFlags{ TEST_FLAGS_NONE };
	EmbeddedDef			embedded;
	Array<EqString>		names{ PP_SL };
	Array<float>		weights{ PP_SL };
	Array<int>			emptyList{ PP_SL };
	Array<maVec3>		points{ PP_SL };
	maVec2			fixedPoints[2];
	int					fixedList[3]{ 0 };
	Array<EmbeddedDef>	embeddedList{ PP_SL };
	EmbeddedDef			fixedEmbeddedList[2];
	TestRange			range;
	int					valueCount{ 0 };
};

BEGIN_KEYVALUES_DESC(WriteDescTestDef)
	KV_DESC_FIELD(name)
	KV_DESC_FIELD(enabled)
	KV_DESC_FIELD(count)
	KV_DESC_FIELD(scale)
	KV_DESC_FIELD(small)
	KV_DESC_FIELD(position)
	KV_DESC_FIELD(cell)
	KV_DESC_FIELD(color)
	KV_DESC_FLAGS(flags, ETestFlags)
	KV_DESC_FLAGS(noFlags, ETestFlags)
	KV_DESC_EMBEDDED(embedded)
	KV_DESC_ARRAY_FIELD(names)
	KV_DESC_ARRAY_FIELD(weights)
	KV_DESC_ARRAY_FIELD(emptyList)
	KV_DESC_ARRAY_FIELD(points)
	KV_DESC_ARRAY_FIELD(fixedPoints)
	KV_DESC_ARRAY_FIELD(fixedList)
	KV_DESC_ARRAY_EMBEDDED(embeddedList)
	KV_DESC_ARRAY_EMBEDDED(fixedEmbeddedList)
	KV_DESC_CUSTOM(range, kvTestParseRange, kvTestWriteRange)
	KV_DESC_CUSTOM(valueCount, kvTestParseValueCount, nullptr)
END_KEYVALUES_DESC

static void kvTestFillWriteDescDef(WriteDescTestDef& def)
{
	def.name = "model with spaces";
	def.enabled = true;
	def.count = -42;
	def.scale = 0.25f;
	def.small = 200;
	def.position = maVec3(1.5f, -2.0f, 3.25f);
	def.cell = maIntVec2(7, -8);
	def.color = maColor(0.5f, 0.25f, 1.0f, 0.75f);
	def.flags = TEST_FLAG1 | TEST_FLAG3;
	def.embedded.embeddedFlags = TEST_FLAG2 | TEST_FLAG4;
	def.names.append("body1");
	def.names.append("hat");
	def.names.append("case");
	def.weights.append(0.5f);
	def.weights.append(2.0f);
	def.points.append(maVec3(1.0f, 2.0f, 3.0f));
	def.points.append(maVec3(-4.5f, 5.0f, 0.25f));
	def.fixedPoints[0] = maVec2(0.5f, -1.0f);
	def.fixedPoints[1] = maVec2(8.0f, 16.0f);
	def.fixedList[0] = 10;
	def.fixedList[1] = 20;
	def.fixedList[2] = 30;
	def.embeddedList.append().embeddedFlags = TEST_FLAG1 | TEST_FLAG4;
	def.embeddedList.append().embeddedFlags = TEST_FLAGS_NONE;
	def.embeddedList.append().embeddedFlags = TEST_FLAG3;
	def.fixedEmbeddedList[0].embeddedFlags = TEST_FLAG4;
	def.fixedEmbeddedList[1].embeddedFlags = TEST_FLAG1 | TEST_FLAG2;
	def.range.from = 1;
	def.range.to = -5;
	def.valueCount = 7;		// read-only, not written
}

static void kvTestExpectWriteDescDefEqual(const WriteDescTestDef& a, const WriteDescTestDef& b)
{
	EXPECT_EQ(a.name, b.name);
	EXPECT_EQ(a.enabled, b.enabled);
	EXPECT_EQ(a.count, b.count);
	EXPECT_EQ(a.scale, b.scale);
	EXPECT_EQ(a.small, b.small);
	EXPECT_EQ(a.position.x, b.position.x);
	EXPECT_EQ(a.position.y, b.position.y);
	EXPECT_EQ(a.position.z, b.position.z);
	EXPECT_EQ(a.cell.x, b.cell.x);
	EXPECT_EQ(a.cell.y, b.cell.y);
	EXPECT_EQ(a.color.r, b.color.r);
	EXPECT_EQ(a.color.g, b.color.g);
	EXPECT_EQ(a.color.b, b.color.b);
	EXPECT_EQ(a.color.a, b.color.a);
	EXPECT_EQ(a.flags, b.flags);
	EXPECT_EQ(a.noFlags, b.noFlags);
	EXPECT_EQ(a.embedded.embeddedFlags, b.embedded.embeddedFlags);
	EXPECT_EQ(a.range.from, b.range.from);
	EXPECT_EQ(a.range.to, b.range.to);

	ASSERT_EQ(a.names.numElem(), b.names.numElem());
	for (int i = 0; i < a.names.numElem(); ++i)
		EXPECT_EQ(a.names[i], b.names[i]);

	ASSERT_EQ(a.weights.numElem(), b.weights.numElem());
	for (int i = 0; i < a.weights.numElem(); ++i)
		EXPECT_EQ(a.weights[i], b.weights[i]);

	EXPECT_EQ(a.emptyList.numElem(), b.emptyList.numElem());

	ASSERT_EQ(a.points.numElem(), b.points.numElem());
	for (int i = 0; i < a.points.numElem(); ++i)
	{
		EXPECT_EQ(a.points[i].x, b.points[i].x);
		EXPECT_EQ(a.points[i].y, b.points[i].y);
		EXPECT_EQ(a.points[i].z, b.points[i].z);
	}

	for (int i = 0; i < 2; ++i)
	{
		EXPECT_EQ(a.fixedPoints[i].x, b.fixedPoints[i].x);
		EXPECT_EQ(a.fixedPoints[i].y, b.fixedPoints[i].y);
	}

	for (int i = 0; i < 3; ++i)
		EXPECT_EQ(a.fixedList[i], b.fixedList[i]);

	ASSERT_EQ(a.embeddedList.numElem(), b.embeddedList.numElem());
	for (int i = 0; i < a.embeddedList.numElem(); ++i)
		EXPECT_EQ(a.embeddedList[i].embeddedFlags, b.embeddedList[i].embeddedFlags);

	for (int i = 0; i < 2; ++i)
		EXPECT_EQ(a.fixedEmbeddedList[i].embeddedFlags, b.fixedEmbeddedList[i].embeddedFlags);
}

TEST(KEYVALUES_TESTS, DescWriter)
{
	WriteDescTestDef def;
	kvTestFillWriteDescDef(def);

	KVSection section;
	KeyValues::WriteDesc(def, section);

	// layout written for each field kind
	EXPECT_STREQ(KV_GetValueString(section.FindSection("name")), "model with spaces");
	EXPECT_EQ(section.Get("position").ValueCount(), 3);
	EXPECT_EQ(section.Get("color").ValueCount(), 4);
	EXPECT_EQ(section.Get("names").ValueCount(), 3);
	EXPECT_EQ(section.Get("fixedList").ValueCount(), 3);
	EXPECT_EQ(section.Get("points").ValueCount(), 6);
	EXPECT_EQ(section.Get("fixedPoints").ValueCount(), 4);
	EXPECT_NE(section.FindSection("emptyList"), nullptr);
	EXPECT_EQ(section.Get("emptyList").ValueCount(), 0);
	EXPECT_EQ(section.FindSection("noFlags"), nullptr);
	EXPECT_EQ(section.FindSection("valueCount"), nullptr);
	EXPECT_EQ(section.Get("range").ValueCount(), 0);
	EXPECT_EQ(section.Get("range").KeyCount(), 2);

	const KVSection& flagsSec = section.Get("flags");
	ASSERT_EQ(flagsSec.ValueCount(), 2);
	EXPECT_STREQ(flagsSec.ValueAt(0).GetString(), "flag1");
	EXPECT_STREQ(flagsSec.ValueAt(1).GetString(), "flag3");

	const KVSection& embeddedListSec = section.Get("embeddedList");
	ASSERT_EQ(embeddedListSec.KeyCount(), 3);
	for (int i = 0; i < embeddedListSec.KeyCount(); ++i)
		EXPECT_STREQ(embeddedListSec.KeyAt(i).GetName(), "item");

	// TEST: section round trip
	{
		WriteDescTestDef parsed;
		KeyValues::ParseDesc(parsed, section);
		kvTestExpectWriteDescDefEqual(def, parsed);
		EXPECT_EQ(parsed.valueCount, 0);
	}

	// TEST: read-only custom field is parsed
	{
		KVSection readSection;
		KVSection& countSec = readSection.CreateSection("valueCount");
		countSec.AddValue("a");
		countSec.AddValue("b");
		countSec.AddValue("c");

		WriteDescTestDef parsed;
		KeyValues::ParseDesc(parsed, readSection);
		EXPECT_EQ(parsed.valueCount, 3);
	}

	// TEST: trailing values of an incomplete array element are ignored
	{
		KVSection readSection;
		KVSection& pointsSec = readSection.CreateSection("points");
		pointsSec.AddValue(maVec3(1.0f, 2.0f, 3.0f));
		pointsSec.AddValue(4.0f);
		pointsSec.AddValue(5.0f);

		WriteDescTestDef parsed;
		KeyValues::ParseDesc(parsed, readSection);
		ASSERT_EQ(parsed.points.numElem(), 1);
		EXPECT_EQ(parsed.points[0].z, 3.0f);
	}

	// TEST: text round trip
	{
		CMemoryStream memStreamText(PP_SL);
		memStreamText.Open(FS_OPEN_WRITE);
		KeyValues::WriteText(&memStreamText, section);

		KVSection deserSection;
		ASSERT_TRUE(KeyValues::Parse(&memStreamText, deserSection));

		WriteDescTestDef parsed;
		KeyValues::ParseDesc(parsed, deserSection);
		kvTestExpectWriteDescDefEqual(def, parsed);
	}

	// TEST: binary round trip
	{
		CMemoryStream memStreamBin(PP_SL);
		memStreamBin.Open(FS_OPEN_WRITE);
		KeyValues::WriteBinary(&memStreamBin, section);

		KVSection deserSection;
		ASSERT_TRUE(KeyValues::Parse(&memStreamBin, deserSection));

		WriteDescTestDef parsed;
		KeyValues::ParseDesc(parsed, deserSection);
		kvTestExpectWriteDescDefEqual(def, parsed);
	}
}

//-----------------------------------------------

// attachment (name) (bone) (position x y z) (rotation x y z)
struct TestAttachmentDef
{
	DEFINE_KEYVALUES_DESC();
	EqString	name;
	EqString	bone;
	maVec3	position{ vec3_zero };
	maVec3	rotation{ vec3_zero };
};

BEGIN_KEYVALUES_DESC(TestAttachmentDef)
	KV_DESC_VALUE(name, 0)
	KV_DESC_VALUE(bone, 1)
	KV_DESC_VALUE(position, 2)
	KV_DESC_VALUE(rotation, 5)
END_KEYVALUES_DESC

// lod (distance) { model (name); }
struct TestLodDef
{
	DEFINE_KEYVALUES_DESC();
	float		distance{ 0.0f };
	EqString	model;
};

BEGIN_KEYVALUES_DESC(TestLodDef)
	KV_DESC_VALUE(distance, 0)
	KV_DESC_FIELD(model)
END_KEYVALUES_DESC

// bodygroup (name) (reference) or bodygroup (name) { model (reference); ... }
struct TestBodyGroupDef
{
	DEFINE_KEYVALUES_DESC();
	EqString		name;
	EqString		reference;
	Array<EqString>	models{ PP_SL };
};

BEGIN_KEYVALUES_DESC(TestBodyGroupDef)
	KV_DESC_VALUE(name, 0)
	KV_DESC_VALUE(reference, 1)
	KV_DESC_REPEATED_NAMED(models, "model")
END_KEYVALUES_DESC

struct TestModelScriptDef
{
	DEFINE_KEYVALUES_DESC();
	EqString					name;
	Array<EqString>				motionPackages{ PP_SL };
	Array<TestAttachmentDef>	attachments{ PP_SL };
	Array<TestLodDef>			lod{ PP_SL };
	Array<TestBodyGroupDef>		bodyGroups{ PP_SL };
};

BEGIN_KEYVALUES_DESC(TestModelScriptDef)
	KV_DESC_FIELD(name)
	KV_DESC_REPEATED_NAMED(motionPackages, "addMotionPackage")
	KV_DESC_REPEATED_NAMED(attachments, "attachment")
	KV_DESC_REPEATED(lod)
	KV_DESC_REPEATED_NAMED(bodyGroups, "bodygroup")
END_KEYVALUES_DESC

static void kvTestExpectModelScriptDef(const TestModelScriptDef& def)
{
	EXPECT_EQ(def.name, "test");

	ASSERT_EQ(def.motionPackages.numElem(), 2);
	EXPECT_EQ(def.motionPackages[0], "anims/a.mop");
	EXPECT_EQ(def.motionPackages[1], "anims/b.mop");

	ASSERT_EQ(def.attachments.numElem(), 2);
	EXPECT_EQ(def.attachments[0].name, "muzzle");
	EXPECT_EQ(def.attachments[0].bone, "gun");
	EXPECT_EQ(def.attachments[0].position.x, 1.0f);
	EXPECT_EQ(def.attachments[0].position.y, 2.0f);
	EXPECT_EQ(def.attachments[0].position.z, 3.0f);
	EXPECT_EQ(def.attachments[0].rotation.y, 90.0f);
	EXPECT_EQ(def.attachments[1].name, "eject");
	EXPECT_EQ(def.attachments[1].bone, "none");
	EXPECT_EQ(def.attachments[1].position.x, -1.0f);
	EXPECT_EQ(def.attachments[1].position.z, 0.5f);
	EXPECT_EQ(def.attachments[1].rotation.z, 180.0f);

	ASSERT_EQ(def.lod.numElem(), 2);
	EXPECT_EQ(def.lod[0].distance, 10.0f);
	EXPECT_EQ(def.lod[0].model, "lod1");
	EXPECT_EQ(def.lod[1].distance, 25.5f);
	EXPECT_EQ(def.lod[1].model, "lod2");

	ASSERT_EQ(def.bodyGroups.numElem(), 2);
	EXPECT_EQ(def.bodyGroups[0].name, "body");
	EXPECT_EQ(def.bodyGroups[0].reference, "ref_body");
	EXPECT_EQ(def.bodyGroups[0].models.numElem(), 0);
	EXPECT_EQ(def.bodyGroups[1].name, "hats");
	EXPECT_EQ(def.bodyGroups[1].reference, "");
	ASSERT_EQ(def.bodyGroups[1].models.numElem(), 2);
	EXPECT_EQ(def.bodyGroups[1].models[0], "hat1");
	EXPECT_EQ(def.bodyGroups[1].models[1], "hat2");
}

TEST(KEYVALUES_TESTS, DescRepeatedKeys)
{
	// different keys are interleaved, keys of one name keep their order
	// (writable buffer: the tokenizer terminates tokens in place)
	char scriptText[] =
		"name \"test\";\n"
		"addMotionPackage \"anims/a.mop\";\n"
		"attachment \"muzzle\" \"gun\" 1 2 3 0 90 0;\n"
		"lod 10 { model \"lod1\"; }\n"
		"addMotionPackage \"anims/b.mop\";\n"
		"attachment \"eject\" \"none\" -1 0 0.5 0 0 180;\n"
		"bodygroup \"body\" \"ref_body\";\n"
		"bodygroup \"hats\" { model \"hat1\"; model \"hat2\"; }\n"
		"lod 25.5 { model \"lod2\"; }\n";

	KVSection section;
	ASSERT_TRUE(KeyValues::ParseText(scriptText, static_cast<VSSize>(strlen(scriptText)), section));

	TestModelScriptDef def;
	KeyValues::ParseDesc(def, section);
	kvTestExpectModelScriptDef(def);

	// TEST: written keys
	KVSection writtenSection;
	KeyValues::WriteDesc(def, writtenSection);

	int attachmentCount = 0;
	for (const KVSection& key : writtenSection.Keys("attachment"))
	{
		EXPECT_EQ(key.ValueCount(), 8);
		++attachmentCount;
	}
	EXPECT_EQ(attachmentCount, 2);

	// TEST: text round trip
	{
		CMemoryStream memStreamText(PP_SL);
		memStreamText.Open(FS_OPEN_WRITE);
		KeyValues::WriteText(&memStreamText, writtenSection);

		KVSection deserSection;
		ASSERT_TRUE(KeyValues::Parse(&memStreamText, deserSection));

		TestModelScriptDef parsed;
		KeyValues::ParseDesc(parsed, deserSection);
		kvTestExpectModelScriptDef(parsed);
	}
}

//-----------------------------------------------

struct TestModelRefDef
{
	EqString		name;
	Array<EqString>	files{ PP_SL };
};

// model (name) (file); or model (name) { (file); (file); }; a key without a name is dropped,
// a key without files keeps the files (parsed over a base element)
static bool kvTestParseModelRef(const KVSection& key, TestModelRefDef& out)
{
	if (!key.ValueCount())
		return false;

	out.name = KV_GetValueString(&key);
	if (key.ValueCount() > 1 || key.KeyCount())
		out.files.clear();
	if (key.ValueCount() > 1)
		out.files.append(KV_GetValueString(&key, 1));
	for (const KVSection& fileKey : key.Keys())
		out.files.append(fileKey.GetName());
	return true;
}

static void kvTestWriteModelRef(KVSection& key, const TestModelRefDef& in)
{
	key.AddValue(in.name);
	if (in.files.numElem() == 1)
	{
		key.AddValue(in.files[0]);
		return;
	}
	for (const EqString& fileName : in.files)
		key.CreateSection(fileName);
}

struct TestModelRefsDef
{
	DEFINE_KEYVALUES_DESC();
	Array<TestModelRefDef>	models{ PP_SL };
};

BEGIN_KEYVALUES_DESC(TestModelRefsDef)
	KV_DESC_REPEATED_CUSTOM(models, "model", kvTestParseModelRef, kvTestWriteModelRef)
END_KEYVALUES_DESC

static void kvTestExpectModelRefsDef(const TestModelRefsDef& def)
{
	ASSERT_EQ(def.models.numElem(), 2);
	EXPECT_EQ(def.models[0].name, "body");
	ASSERT_EQ(def.models[0].files.numElem(), 1);
	EXPECT_EQ(def.models[0].files[0], "body.fbx");
	EXPECT_EQ(def.models[1].name, "parts");
	ASSERT_EQ(def.models[1].files.numElem(), 2);
	EXPECT_EQ(def.models[1].files[0], "a.fbx");
	EXPECT_EQ(def.models[1].files[1], "b.fbx");
}

TEST(KEYVALUES_TESTS, DescRepeatedCustom)
{
	char scriptText[] =
		"model \"body\" \"body.fbx\";\n"
		"model { \"x.fbx\"; }\n"
		"model \"parts\" { \"a.fbx\"; \"b.fbx\"; }\n";

	KVSection section;
	ASSERT_TRUE(KeyValues::ParseText(scriptText, static_cast<VSSize>(strlen(scriptText)), section));

	TestModelRefsDef def;
	KeyValues::ParseDesc(def, section);
	kvTestExpectModelRefsDef(def);

	// TEST: text round trip
	KVSection writtenSection;
	KeyValues::WriteDesc(def, writtenSection);

	CMemoryStream memStreamText(PP_SL);
	memStreamText.Open(FS_OPEN_WRITE);
	KeyValues::WriteText(&memStreamText, writtenSection);

	KVSection deserSection;
	ASSERT_TRUE(KeyValues::Parse(&memStreamText, deserSection));

	TestModelRefsDef parsed;
	KeyValues::ParseDesc(parsed, deserSection);
	kvTestExpectModelRefsDef(parsed);
}

//-----------------------------------------------

struct OptionalTestDef
{
	DEFINE_KEYVALUES_DESC();
	KVOptional<maVec3>	center;
	KVOptional<bool>		division;
	KVOptional<float>		missing;
	bool					isStatic{ false };
};

BEGIN_KEYVALUES_DESC(OptionalTestDef)
	KV_DESC_OPTIONAL(center)
	KV_DESC_OPTIONAL_NAMED(division, "group_division")
	KV_DESC_OPTIONAL(missing)
	KV_DESC_FIELD_NAMED(isStatic, "static")
END_KEYVALUES_DESC

TEST(KEYVALUES_TESTS, DescOptional)
{
	KVSection section;
	section.SetKey("center", maVec3(1.0f, 2.0f, 3.0f));
	section.SetKey("group_division", false);
	section.SetKey("static", true);

	OptionalTestDef def;
	def.missing.value = 5.0f;
	KeyValues::ParseDesc(def, section);

	EXPECT_TRUE(def.center.set);
	EXPECT_EQ(def.center.value, maVec3(1.0f, 2.0f, 3.0f));
	EXPECT_TRUE(def.division.set);
	EXPECT_EQ(def.division.value, false);
	EXPECT_FALSE(def.missing.set);
	EXPECT_EQ(def.missing.value, 5.0f);
	EXPECT_EQ(def.isStatic, true);

	// a key without values is not set
	KVSection noValueSection;
	noValueSection.CreateSection("center");
	OptionalTestDef noValueDef;
	KeyValues::ParseDesc(noValueDef, noValueSection);
	EXPECT_FALSE(noValueDef.center.set);

	// only the set values are written
	KVSection written;
	KeyValues::WriteDesc(def, written);
	EXPECT_NE(written.FindSection("center"), nullptr);
	EXPECT_NE(written.FindSection("group_division"), nullptr);
	EXPECT_EQ(written.FindSection("missing"), nullptr);
	EXPECT_NE(written.FindSection("static"), nullptr);

	OptionalTestDef parsed;
	KeyValues::ParseDesc(parsed, written);
	EXPECT_TRUE(parsed.center.set);
	EXPECT_EQ(parsed.center.value, def.center.value);
	EXPECT_TRUE(parsed.division.set);
	EXPECT_EQ(parsed.division.value, false);
	EXPECT_FALSE(parsed.missing.set);
	EXPECT_EQ(parsed.isStatic, true);
}

// a custom field whose key presence is a value: the writer returns false to write no key
struct PresenceTestValue
{
	int		count{ 0 };
	bool	set{ false };
};

static bool kvTestParsePresenceValue(const KVSection& key, PresenceTestValue& out)
{
	out.set = true;
	out.count = key.KeyCount();
	return true;
}

static bool kvTestWritePresenceValue(KVSection& key, const PresenceTestValue& in)
{
	if (!in.set)
		return false;

	for (int i = 0; i < in.count; ++i)
		key.CreateSection("item");
	return true;
}

struct PresenceTestDef
{
	DEFINE_KEYVALUES_DESC();
	PresenceTestValue	bones;
};

BEGIN_KEYVALUES_DESC(PresenceTestDef)
	KV_DESC_CUSTOM(bones, kvTestParsePresenceValue, kvTestWritePresenceValue)
END_KEYVALUES_DESC

TEST(KEYVALUES_TESTS, DescCustomPresence)
{
	PresenceTestDef unset;
	KVSection unsetWritten;
	KeyValues::WriteDesc(unset, unsetWritten);
	EXPECT_EQ(unsetWritten.FindSection("bones"), nullptr);

	PresenceTestDef unsetParsed;
	KeyValues::ParseDesc(unsetParsed, unsetWritten);
	EXPECT_FALSE(unsetParsed.bones.set);

	// an empty key is written when set
	PresenceTestDef empty;
	empty.bones.set = true;
	KVSection emptyWritten;
	KeyValues::WriteDesc(empty, emptyWritten);
	EXPECT_NE(emptyWritten.FindSection("bones"), nullptr);

	PresenceTestDef emptyParsed;
	KeyValues::ParseDesc(emptyParsed, emptyWritten);
	EXPECT_TRUE(emptyParsed.bones.set);
	EXPECT_EQ(emptyParsed.bones.count, 0);

	// a diff over a base that has it does not write it
	PresenceTestDef base;
	base.bones.set = true;
	base.bones.count = 2;
	KVSection diffWritten;
	KeyValues::WriteDesc(base, diffWritten, base);
	EXPECT_EQ(diffWritten.FindSection("bones"), nullptr);
}

//-----------------------------------------------

// both structures write the same section
template<typename T>
static bool kvTestIsDescWrittenEqual(const T& a, const T& b)
{
	KVSection sectionA;
	KVSection sectionB;
	KeyValues::WriteDesc(a, sectionA);
	KeyValues::WriteDesc(b, sectionB);
	return sectionA.Equals(sectionB);
}

// derived data: the fields changed over kvTestFillWriteDescDef
static void kvTestChangeWriteDescDef(WriteDescTestDef& def)
{
	def.count = 7;
	def.flags = TEST_FLAGS_NONE;
	def.embedded.embeddedFlags = TEST_FLAG1;
	def.names.clear();
	def.names.append("helmet");
	def.fixedList[1] = 25;
	def.embeddedList.removeIndex(1);
	def.range.to = 8;
}

TEST(KEYVALUES_TESTS, DescOverlay)
{
	WriteDescTestDef base;
	kvTestFillWriteDescDef(base);

	KVSection baseSection;
	KeyValues::WriteDesc(base, baseSection);

	// missing keys keep the base values, present keys replace them (an empty flags key resets the flags)
	char derivedText[] =
		"count 7;\n"
		"flags;\n"
		"embedded { embeddedFlags flag1; }\n"
		"names helmet;\n"
		"fixedList 10 25 30;\n"
		"embeddedList { item { embeddedFlags flag1 flag4; } item { embeddedFlags flag3; } }\n"
		"range { to 8; }\n";

	KVSection derivedSection;
	ASSERT_TRUE(KeyValues::ParseText(derivedText, static_cast<VSSize>(strlen(derivedText)), derivedSection));

	WriteDescTestDef parsed;
	KeyValues::ParseDesc(parsed, baseSection);
	KeyValues::ParseDesc(parsed, derivedSection);

	WriteDescTestDef expected;
	kvTestFillWriteDescDef(expected);
	kvTestChangeWriteDescDef(expected);
	kvTestExpectWriteDescDefEqual(expected, parsed);

	// TEST: parsing the same section again changes nothing (arrays are replaced, not appended)
	KeyValues::ParseDesc(parsed, baseSection);
	kvTestExpectWriteDescDefEqual(base, parsed);
}

TEST(KEYVALUES_TESTS, DescWriteDiff)
{
	WriteDescTestDef base;
	kvTestFillWriteDescDef(base);

	WriteDescTestDef derived;
	kvTestFillWriteDescDef(derived);
	kvTestChangeWriteDescDef(derived);

	KVSection diffSection;
	KeyValues::WriteDesc(derived, diffSection, base);

	// only the changed fields: count, flags, embedded, names, fixedList, embeddedList, range
	EXPECT_EQ(diffSection.KeyCount(), 7);
	EXPECT_EQ(diffSection.FindSection("weights"), nullptr);
	ASSERT_NE(diffSection.FindSection("flags"), nullptr);
	EXPECT_EQ(diffSection.Get("flags").ValueCount(), 0);
	EXPECT_EQ(diffSection.Get("embedded").KeyCount(), 1);

	// TEST: the base and then the text of the difference give the derived data
	{
		CMemoryStream memStreamText(PP_SL);
		memStreamText.Open(FS_OPEN_WRITE);
		KeyValues::WriteText(&memStreamText, diffSection);

		KVSection deserSection;
		ASSERT_TRUE(KeyValues::Parse(&memStreamText, deserSection));

		WriteDescTestDef parsed;
		kvTestFillWriteDescDef(parsed);
		KeyValues::ParseDesc(parsed, deserSection);
		kvTestExpectWriteDescDefEqual(derived, parsed);
	}

	// TEST: no difference writes nothing
	KVSection emptyDiff;
	KeyValues::WriteDesc(base, emptyDiff, base);
	EXPECT_EQ(emptyDiff.KeyCount(), 0);
	EXPECT_EQ(emptyDiff.ValueCount(), 0);
}

//-----------------------------------------------

struct TestKeyedScriptDef
{
	DEFINE_KEYVALUES_DESC();
	Array<TestAttachmentDef>	attachments{ PP_SL };
	Array<TestModelRefDef>		models{ PP_SL };
};

BEGIN_KEYVALUES_DESC(TestKeyedScriptDef)
	KV_DESC_REPEATED_KEYED(attachments, "attachment", name)
	KV_DESC_REPEATED_CUSTOM_KEYED(models, "model", name, kvTestParseModelRef, kvTestWriteModelRef)
END_KEYVALUES_DESC

TEST(KEYVALUES_TESTS, DescKeyedMerge)
{
	char baseText[] =
		"attachment \"muzzle\" \"gun\" 1 2 3 0 90 0;\n"
		"attachment \"eject\" \"none\" -1 0 0.5 0 0 180;\n"
		"model \"body\" \"body.fbx\";\n"
		"model \"parts\" { \"a.fbx\"; \"b.fbx\"; }\n";

	// muzzle: new bone, position kept; scope twice: elements of one section are not merged;
	// parts: files replaced; wheel: new; body: parsed over the base element, files kept
	char derivedText[] =
		"attachment \"muzzle\" \"gun2\";\n"
		"attachment \"scope\" \"gun\" 0 1 0 0 0 0;\n"
		"attachment \"scope\" \"gun\" 0 2 0 0 0 0;\n"
		"model \"parts\" \"c.fbx\";\n"
		"model \"wheel\" \"wheel.fbx\";\n"
		"model \"body\";\n";

	KVSection baseSection;
	KVSection derivedSection;
	ASSERT_TRUE(KeyValues::ParseText(baseText, static_cast<VSSize>(strlen(baseText)), baseSection));
	ASSERT_TRUE(KeyValues::ParseText(derivedText, static_cast<VSSize>(strlen(derivedText)), derivedSection));

	TestKeyedScriptDef base;
	KeyValues::ParseDesc(base, baseSection);

	TestKeyedScriptDef derived;
	KeyValues::ParseDesc(derived, baseSection);
	KeyValues::ParseDesc(derived, derivedSection);

	ASSERT_EQ(derived.attachments.numElem(), 4);
	EXPECT_EQ(derived.attachments[0].name, "muzzle");
	EXPECT_EQ(derived.attachments[0].bone, "gun2");
	EXPECT_EQ(derived.attachments[0].position.y, 2.0f);
	EXPECT_EQ(derived.attachments[1].name, "eject");
	EXPECT_EQ(derived.attachments[1].bone, "none");
	EXPECT_EQ(derived.attachments[2].name, "scope");
	EXPECT_EQ(derived.attachments[2].position.y, 1.0f);
	EXPECT_EQ(derived.attachments[3].name, "scope");
	EXPECT_EQ(derived.attachments[3].position.y, 2.0f);

	ASSERT_EQ(derived.models.numElem(), 3);
	EXPECT_EQ(derived.models[0].name, "body");
	ASSERT_EQ(derived.models[0].files.numElem(), 1);
	EXPECT_EQ(derived.models[0].files[0], "body.fbx");
	EXPECT_EQ(derived.models[1].name, "parts");
	ASSERT_EQ(derived.models[1].files.numElem(), 1);
	EXPECT_EQ(derived.models[1].files[0], "c.fbx");
	EXPECT_EQ(derived.models[2].name, "wheel");

	// TEST: the difference has the changed and new elements only
	KVSection diffSection;
	KeyValues::WriteDesc(derived, diffSection, base);

	int attachmentCount = 0;
	for (const KVSection& key : diffSection.Keys("attachment"))
	{
		EXPECT_STRNE(KV_GetValueString(&key), "eject");
		++attachmentCount;
	}
	EXPECT_EQ(attachmentCount, 3);
	EXPECT_EQ(diffSection.KeyCount(), 5);

	// TEST: the base and then the difference give the derived data
	TestKeyedScriptDef parsed;
	KeyValues::ParseDesc(parsed, baseSection);
	KeyValues::ParseDesc(parsed, diffSection);
	EXPECT_TRUE(kvTestIsDescWrittenEqual(derived, parsed));
}

//-----------------------------------------------

static void kvTestFillBinarySection(KVSection& section)
{
	section.SetKey("name", "value with spaces");
	section.SetKey("count", 12);
	section.SetKey("scale", 0.5f);
	section.SetKey("enabled", true);
	section.SetKey("position", maVec3(1.0f, 2.0f, 3.0f));

	KVSection& nested = section.CreateSection("item", "first");
	nested.SetKey("value", 1);
	section.CreateSection("item", "second").SetKey("value", 2);
	section.CreateSection("empty");
}

TEST(KEYVALUES_TESTS, BinaryRoundTrip)
{
	KVSection section;
	kvTestFillBinarySection(section);

	CMemoryStream stream(PP_SL);
	stream.Open(FS_OPEN_READ | FS_OPEN_WRITE, nullptr, 0);
	KeyValues::WriteBinary(&stream, section);
	stream.Seek(0, FS_SEEK_SET);

	KVSection readSection;
	ASSERT_TRUE(KeyValues::ParseBinary(&stream, readSection));

	EqString name;
	int count = 0;
	float scale = 0.0f;
	bool enabled = false;
	maVec3 position = vec3_zero;
	readSection.Get("name").GetValues(name);
	readSection.Get("count").GetValues(count);
	readSection.Get("scale").GetValues(scale);
	readSection.Get("enabled").GetValues(enabled);
	readSection.Get("position").GetValues(position);

	EXPECT_EQ(name, "value with spaces");
	EXPECT_EQ(count, 12);
	EXPECT_FLOAT_EQ(scale, 0.5f);
	EXPECT_TRUE(enabled);
	EXPECT_FLOAT_EQ(position.x, 1.0f);
	EXPECT_FLOAT_EQ(position.y, 2.0f);
	EXPECT_FLOAT_EQ(position.z, 3.0f);

	// repeated keys keep their order
	int itemCount = 0;
	for (const KVSection& item : readSection.Keys("item"))
	{
		int value = 0;
		EqString itemName;
		item.Get("value").GetValues(value);
		item.GetValues(itemName);

		EXPECT_EQ(value, itemCount + 1);
		EXPECT_EQ(itemName, itemCount == 0 ? "first" : "second");
		++itemCount;
	}
	EXPECT_EQ(itemCount, 2);
	EXPECT_NE(readSection.FindSection("empty"), nullptr);
}

TEST(KEYVALUES_TESTS, BinaryEqualBytes)
{
	// equal sections give equal bytes, the value headers have no garbage
	KVSection sectionA;
	KVSection sectionB;
	kvTestFillBinarySection(sectionA);
	kvTestFillBinarySection(sectionB);

	CMemoryStream streamA(PP_SL);
	CMemoryStream streamB(PP_SL);
	streamA.Open(FS_OPEN_READ | FS_OPEN_WRITE, nullptr, 0);
	streamB.Open(FS_OPEN_READ | FS_OPEN_WRITE, nullptr, 0);
	KeyValues::WriteBinary(&streamA, sectionA);
	KeyValues::WriteBinary(&streamB, sectionB);

	ASSERT_EQ(streamA.GetSize(), streamB.GetSize());
	EXPECT_EQ(memcmp(streamA.GetBasePointer(), streamB.GetBasePointer(), streamA.GetSize()), 0);
}

TEST(KEYVALUES_TESTS, BinaryTruncated)
{
	KVSection section;
	kvTestFillBinarySection(section);

	CMemoryStream stream(PP_SL);
	stream.Open(FS_OPEN_READ | FS_OPEN_WRITE, nullptr, 0);
	KeyValues::WriteBinary(&stream, section);

	// every cut of the data fails without reading past its end
	for (VSSize size = 0; size < stream.GetSize(); ++size)
	{
		CMemoryStream cut(PP_SL);
		cut.Open(FS_OPEN_READ | FS_OPEN_WRITE, nullptr, size);
		cut.Write(stream.GetBasePointer(), 1, size);
		cut.Seek(0, FS_SEEK_SET);

		KVSection readSection;
		EXPECT_FALSE(KeyValues::ParseBinary(&cut, readSection)) << "size " << size;
	}
}

TEST(KEYVALUES_TESTS, BinaryCorrupt)
{
	KVSection section;
	section.SetKey("name", "value");

	CMemoryStream stream(PP_SL);
	stream.Open(FS_OPEN_READ | FS_OPEN_WRITE, nullptr, 0);
	KeyValues::WriteBinary(&stream, section);

	// root header (16 bytes, empty name), the "name" key header (16 bytes) and name (4 bytes),
	// then its value header: type, string length
	const int keyCountOffset = 16 + 8;
	const int stringLengthOffset = 16 + 16 + 4 + 4;
	const int hugeValue = 0x7fffffff;

	for (const int offset : { keyCountOffset, stringLengthOffset })
	{
		CMemoryStream corrupt(PP_SL);
		corrupt.Open(FS_OPEN_READ | FS_OPEN_WRITE, nullptr, stream.GetSize());
		corrupt.Write(stream.GetBasePointer(), 1, stream.GetSize());
		memcpy(corrupt.GetBasePointer() + offset, &hugeValue, sizeof(hugeValue));
		corrupt.Seek(0, FS_SEEK_SET);

		KVSection readSection;
		EXPECT_FALSE(KeyValues::ParseBinary(&corrupt, readSection)) << "offset " << offset;
	}
}

//-----------------------------------------------
// sections of one structure, enumerations, field types

enum ETestWeather : int
{
	TEST_WEATHER_CLEAR = 0,
	TEST_WEATHER_RAIN,
	TEST_WEATHER_UNNAMED,
};

BEGIN_KEYVALUES_FLAGS_DESC(ETestWeather)
	KV_FLAG_DESC(TEST_WEATHER_CLEAR, "clear")
	KV_FLAG_DESC(TEST_WEATHER_RAIN, "rain")
END_KEYVALUES_FLAGS_DESC

// fog 1 { fog_far 100; }
struct TestEnvDef
{
	DEFINE_KEYVALUES_DESC();
	DEFINE_KEYVALUES_DESC_TYPE(FogDesc);

	maVec3			sunColor{ 1.0f };
	int				lights{ 0 };
	ETestWeather	weather{ TEST_WEATHER_CLEAR };
	bool			fogEnable{ false };
	float			fogFar{ 50.0f };
	Array<EqString>	names{ PP_SL };
};

BEGIN_KEYVALUES_DESC_TYPE(TestEnvDef, TestEnvDef::FogDesc)
	KV_DESC_VALUE(fogEnable, 0)
	KV_DESC_FIELD_NAMED(fogFar, "fog_far")
END_KEYVALUES_DESC

BEGIN_KEYVALUES_DESC(TestEnvDef)
	KV_DESC_FIELD(sunColor)
	KV_DESC_FLAGS_NAMED(lights, "light", ETestFlags)
	KV_DESC_ENUM(weather, ETestWeather)
	KV_DESC_SECTION("fog", FogDesc)
	KV_DESC_REPEATED_NAMED(names, "name")
END_KEYVALUES_DESC

static void ParseTestEnv(TestEnvDef& def, EqString text)
{
	// the tokenizer writes into the buffer, so it cannot be a string literal
	KVSection section;
	EXPECT_TRUE(KeyValues::ParseText(text, text.Length(), section));
	KeyValues::ParseDesc(def, section);
}

TEST(KEYVALUES_TESTS, DescSectionAndEnum)
{
	TestEnvDef base;
	ParseTestEnv(base, "light flag1; weather RAIN; fog 1 { fog_far 100; }");
	EXPECT_EQ(base.lights, TEST_FLAG1);
	EXPECT_EQ(base.weather, TEST_WEATHER_RAIN);
	EXPECT_TRUE(base.fogEnable);
	EXPECT_EQ(base.fogFar, 100.0f);

	// missing keys and unknown names change nothing
	TestEnvDef def = base;
	ParseTestEnv(def, "weather unknown; fog { fog_far 20; }");
	EXPECT_EQ(def.lights, TEST_FLAG1);
	EXPECT_EQ(def.weather, TEST_WEATHER_RAIN);
	EXPECT_TRUE(def.fogEnable);
	EXPECT_EQ(def.fogFar, 20.0f);

	// the difference from the base
	KVSection diff;
	KeyValues::WriteDesc(def, diff, base);
	EXPECT_EQ(diff.KeyCount(), 1);
	EXPECT_TRUE(diff.Get("fog").GetValues(def.fogEnable));
	EXPECT_EQ(diff.Get("fog").KeyCount(), 1);

	TestEnvDef restored = base;
	KeyValues::ParseDesc(restored, diff);
	EXPECT_EQ(restored.fogFar, 20.0f);
	EXPECT_TRUE(restored.fogEnable);

	// all fields
	KVSection written;
	KeyValues::WriteDesc(base, written);
	EXPECT_EQ(EqStringRef(KV_GetValueString(written.FindSection("weather"))), "rain");
	TestEnvDef copy;
	KeyValues::ParseDesc(copy, written);
	EXPECT_EQ(copy.lights, TEST_FLAG1);
	EXPECT_EQ(copy.weather, TEST_WEATHER_RAIN);
	EXPECT_EQ(copy.fogFar, 100.0f);

	// a value without a name is not written
	base.weather = TEST_WEATHER_UNNAMED;
	KVSection unnamed;
	KeyValues::WriteDesc(base, unnamed);
	EXPECT_EQ(unnamed.FindSection("weather"), nullptr);
}

TEST(KEYVALUES_TESTS, DescFieldTypes)
{
	const ArrayCRef<KVDescFieldInfo> fields = TestEnvDef::Desc::GetFields();
	ASSERT_EQ(fields.numElem(), 5);

	EXPECT_EQ(fields[0].type.kind, KVDESC_VALUES);
	EXPECT_EQ(fields[0].type.valueType, KVPAIR_FLOAT);
	EXPECT_EQ(fields[0].type.valueCount, 3);

	EXPECT_EQ(fields[1].type.kind, KVDESC_FLAGS);
	EXPECT_EQ(fields[1].type.getNames().numElem(), 4);
	EXPECT_EQ(fields[2].type.kind, KVDESC_ENUM);
	EXPECT_EQ(fields[2].type.getNames()[1].name, "rain");

	EXPECT_EQ(fields[3].type.kind, KVDESC_SECTION);
	const ArrayCRef<KVDescFieldInfo> fogFields = fields[3].type.getFields();
	ASSERT_EQ(fogFields.numElem(), 2);
	EXPECT_EQ(fogFields[0].type.valueType, KVPAIR_BOOL);
	EXPECT_EQ(fogFields[0].type.valueIndex, 0);
	EXPECT_EQ(fogFields[1].type.valueIndex, -1);

	EXPECT_EQ(fields[4].type.valueType, KVPAIR_STRING);
	EXPECT_TRUE(fields[4].type.isRepeated);
	EXPECT_FALSE(fields[4].type.isArray);

	const ArrayCRef<KVDescFieldInfo> geomFields = GeomInstanceDef::Desc::GetFields();
	EXPECT_EQ(geomFields[3].type.kind, KVDESC_SECTION);
	EXPECT_TRUE(geomFields[4].type.isArray);
	EXPECT_EQ(geomFields[5].type.kind, KVDESC_SECTION);
	EXPECT_TRUE(geomFields[5].type.isArray);
}
