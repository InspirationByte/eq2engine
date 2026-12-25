//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: ESM model, ESX shape key and ESA animation loaders
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "ds/MemoryStream.h"
#include "utils/Tokenizer.h"
#include "dsm_esm_loader.h"
#include "dsm_loader.h"
#include "egf/studiomodel.h"
#include "egf/model.h"

namespace SharedModel
{

bool isNotWhiteSpace(const char ch)
{
	return (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n');
}

float readFloat(Tokenizer &tok)
{
	const char *str = tok.next( isNotWhiteSpace );
	return (float)atof(str);
}

int readInt(Tokenizer &tok)
{
	const char *str = tok.next( isNotWhiteSpace );
	return atoi(str);
}

bool isQuotes(const char ch)
{
	return (ch != '\"');
}

bool ReadBones(Tokenizer& tok, DSModel& pModel)
{
	char *str;

	bool bCouldRead = false;

	while ((str = tok.next()) != nullptr)
	{
		if(str[0] == '{')
		{
			bCouldRead = true;
		}
		else if(str[0] == '}')
		{
			return true;
		}
		else if(bCouldRead)
		{
			// read bone definition
			DSBone& bone = pModel.bones.append();

			bone.name = tok.next(isQuotes);
			tok.next(); // skip quote

			bone.boneIdx = readInt(tok);
			bone.parentIdx = readInt(tok);

			bone.position.x = readFloat(tok);
			bone.position.y = readFloat(tok);
			bone.position.z = readFloat(tok);

			bone.angles.x = readFloat(tok);
			bone.angles.y = readFloat(tok);
			bone.angles.z = readFloat(tok);
		}
		else
			tok.goToNextLine();
	}

	return false;
}


bool ReadFaces(Tokenizer& tok, DSModel& pModel)
{
	char *str;

	bool bCouldRead = false;

	DSMesh* pCurrentGroup = nullptr;
	while ((str = tok.next()) != nullptr)
	{
		if(str[0] == '{')
		{
			bCouldRead = true;
		}
		else if(str[0] == '}')
		{
			return true;
		}
		else if(bCouldRead)
		{
			if(!CString::CompareCaseIns(str, "mat"))
			{
				char* matName = tok.next();

				// read tokens if we have one
				if(*matName == '\"')
					matName = tok.next(isQuotes); 

				// find or create group
				pCurrentGroup = pModel.FindMeshByName(matName);

				if(!pCurrentGroup)
				{
					pCurrentGroup = PPNew DSMesh;

					pCurrentGroup->texture = matName;
					pCurrentGroup->verts.setGranularity(4096);	// the text has no vertex count

					pModel.meshes.append( pCurrentGroup );
				}
			}
			else if(!CString::CompareCaseIns(str, "vtx"))
			{
				// parse vertex

				if(!pCurrentGroup)
				{
					MsgError("ESM parse error, the vtx is specified, but there is no material\n");
					return false;
				}

				DSVertex newvertex;

				newvertex.position.x = readFloat(tok);
				newvertex.position.y = readFloat(tok);
				newvertex.position.z = readFloat(tok);

				newvertex.normal.x = readFloat(tok);
				newvertex.normal.y = readFloat(tok);
				newvertex.normal.z = readFloat(tok);

				newvertex.texcoord.x = readFloat(tok);
				newvertex.texcoord.y = readFloat(tok);

				int numWeights = readInt(tok);

				if(numWeights)
				{
					Array<float> tempWeights(PP_SL);
					Array<int> tempWeightBones(PP_SL);

					for(int i = 0; i < numWeights; i++)
					{
						tempWeightBones.append(readInt(tok));
						tempWeights.append(readFloat(tok));
					}

					if (numWeights > MAX_MODEL_VERTEX_WEIGHTS)
					{
						// HACK: ugly format
						if (numWeights == 1 && tempWeightBones[0] == -1)
						{
							numWeights = 0;
						}
						else
						{
							// sort em all and clip.
							numWeights = SortAndBalanceBones(numWeights, MAX_MODEL_VERTEX_WEIGHTS, tempWeightBones.ptr(), tempWeights.ptr());
						}

						for (int i = 0; i < numWeights; i++)
						{
							DSWeight& weight = newvertex.weights.append();
							weight.bone = tempWeightBones[i];
							weight.weight = tempWeights[i];
						}
					}
					else
					{
						// copy weights
						for (int i = 0; i < numWeights; i++)
						{
							DSWeight& weight = newvertex.weights.append();
							weight.bone = tempWeightBones[i];
							weight.weight = tempWeights[i];
						}
					}
				}

				newvertex.vertexId = -1;

				//nVertexIdAccum++;

				pCurrentGroup->verts.append(newvertex);
			}
		}
		else
			tok.goToNextLine();
	}

	return false;
}

bool ReadShapes(Tokenizer& tok, DSShapeData& data)
{
	char *str;

	bool bCouldRead = false;

	DSShapeKey* curShapeKey = nullptr;
	char key_name[256];
	key_name[0] = '\0';

	while ((str = tok.next()) != nullptr)
	{
		if(str[0] == '{')
		{
			bCouldRead = true;
		}
		else if(str[0] == '}')
		{
			return true;
		}
		else if(bCouldRead)
		{
			if(!CString::CompareCaseIns(str, "key"))
			{
				curShapeKey = PPNew DSShapeKey;

				curShapeKey->time = readInt(tok);

				strcpy(key_name, tok.next());
				curShapeKey->name = key_name;
				curShapeKey->verts.resize(1024);

				data.shapes.append( curShapeKey );
			}
			else if(!CString::CompareCaseIns(str, "vtx"))
			{
				if(!curShapeKey)
				{
					MsgError("ESX parse error, the vtx is specified, but there is no shape key specified ('key')\n");
					return false;
				}

				// parse shape vertex
				DSShapeVert newvertex;
				memset(&newvertex, 0, sizeof(DSShapeVert));

				newvertex.vertexId = readInt(tok);

				newvertex.position.x = readFloat(tok);
				newvertex.position.y = readFloat(tok);
				newvertex.position.z = readFloat(tok);

				newvertex.normal.x = readFloat(tok);
				newvertex.normal.y = readFloat(tok);
				newvertex.normal.z = readFloat(tok);

				curShapeKey->verts.append(newvertex);
			}
		}
		else
			tok.goToNextLine();
	}

	return false;
}

// the whole file in memory: the binary reader reads the stream, Tokenizer the buffer of the text
static bool esmReadSourceFile(const char* filename, const char* formatName, CMemoryStream& data)
{
	IFileStreamPtr file = g_fileSystem->Open(filename, FS_OPEN_READ);
	if (!file)
	{
		MsgError("Failed to open %s '%s'\n", formatName, filename);
		return false;
	}

	data.Open(FS_OPEN_WRITE | FS_OPEN_READ, nullptr, file->GetSize());
	data.AppendStream(file);
	data.Seek(0, FS_SEEK_SET);
	return true;
}

// moves the frames read per bone to animData
static void esmSetESAFrames(const Array<Array<DSAnimFrame>>& boneFrames, DSAnimData& animData)
{
	animData.bones = PPNew DSBoneFrames[boneFrames.numElem()];
	for (auto [i, frames] : arrayEnumerate(boneFrames))
	{
		DSBoneFrames& bone = animData.bones[i];
		bone.numFrames = frames.numElem();
		bone.keyFrames = PPNew DSAnimFrame[bone.numFrames];
		memcpy(bone.keyFrames, frames.ptr(), bone.numFrames * sizeof(DSAnimFrame));
	}
}

//------------------------------------------------------------------------------------
// Binary ESM2 / ESX2 / ESA2: a lump file (lumpfilehdr_t, then lumpfilelump_t + data per lump).
// A reader skips the lumps it doesn't know. The data may come from another process (the Blender
// link), so every count and size is checked against the rest of the lump.

enum EESMBinaryLump : int
{
	ESM_LUMP_BONES = 0,		// int count, per bone: name, parent name, int boneIdx, int parentIdx, Vector3D position, Vector3D angles

	ESM_LUMP_MESH,			// starts a mesh: material name, int vertex count; the stream lumps after it fill it
	ESM_LUMP_POSITIONS,		// int vertex count, Vector3D per vertex
	ESM_LUMP_NORMALS,		// int vertex count, Vector3D per vertex
	ESM_LUMP_TEXCOORDS,		// int vertex count, Vector2D per vertex
	ESM_LUMP_COLORS,		// int vertex count, MColor per vertex
	ESM_LUMP_WEIGHTS,		// per vertex: ubyte count, DSWeight[count]
	ESM_LUMP_VERTEX_IDS,	// int vertex count, int per vertex
	ESM_LUMP_INDICES,		// int count, int[count]

	ESX_LUMP_REFERENCE,		// reference model name
	ESX_LUMP_SHAPE_KEY,		// name, int time, int count, DSShapeVert[count]

	ESA_LUMP_FRAMES,		// int bone count, per bone: int count, DSAnimFrame[count]
};

static constexpr int ESM_BINARY_VERSION = 1;
static constexpr int ESM_BINARY_MAX_STRING = 4096;

// writes the lumps to a memory stream and the file header with them
class CESMBinaryWriter
{
public:
	CESMBinaryWriter()
	{
		m_lumps.Open(FS_OPEN_WRITE);
	}

	void BeginLump(int type)
	{
		ASSERT(m_lumpStart == -1);
		m_lumpStart = m_lumps.Tell();

		lumpfilelump_t lump{};
		lump.type = type;
		m_lumps.Write(&lump, 1, sizeof(lump));
	}

	void EndLump()
	{
		ASSERT(m_lumpStart != -1);
		const VSSize lumpEnd = m_lumps.Tell();

		// the size in the lump header
		const int lumpSize = static_cast<int>(lumpEnd - m_lumpStart - sizeof(lumpfilelump_t));
		m_lumps.Seek(m_lumpStart + offsetof(lumpfilelump_t, size), FS_SEEK_SET);
		m_lumps.Write(&lumpSize, 1, sizeof(lumpSize));
		m_lumps.Seek(lumpEnd, FS_SEEK_SET);

		m_lumpStart = -1;
		++m_numLumps;
	}

	// IFileStream::WriteObj: a value, EqString as length + chars, an array as int count + elements
	template<typename T>
	void Write(const T& value) { m_lumps.WriteObj(value); }

	// elements without the count
	template<typename T>
	void WriteArray(const T* values, int count) { m_lumps.WriteArray(values, count); }

	void WriteBones(ArrayCRef<DSBone> bones)
	{
		BeginLump(ESM_LUMP_BONES);
		Write(bones.numElem());
		for (const DSBone& bone : bones)
		{
			Write(bone.name);
			Write(bone.parentName);
			Write(bone.boneIdx);
			Write(bone.parentIdx);
			Write(bone.position);
			Write(bone.angles);
		}
		EndLump();
	}

	void WriteTo(IFileStream* stream, int ident)
	{
		ASSERT(m_lumpStart == -1);

		lumpfilehdr_t hdr{};
		hdr.ident = ident;
		hdr.version = ESM_BINARY_VERSION;
		hdr.numLumps = m_numLumps;
		stream->Write(&hdr, 1, sizeof(hdr));
		m_lumps.WriteToStream(stream);
	}

private:
	CMemoryStream	m_lumps{ PP_SL };
	VSSize			m_lumpStart{ -1 };
	int				m_numLumps{ 0 };
};

// reads checked values of a lump from the stream: a count is checked against the rest of the lump
class CESMBinaryLumpReader
{
public:
	CESMBinaryLumpReader(IFileStream* stream, VSSize lumpEnd) : m_stream(stream), m_lumpEnd(lumpEnd) {}

	// the counterparts of CESMBinaryWriter::Write: a value, EqString, an array (int count + elements)
	template<typename T>
	bool Read(T& value) { return ReadArray(&value, 1); }

	template<typename T>
	bool Read(Array<T>& values)
	{
		int count = 0;
		if (!ReadCount(count, sizeof(T)))
			return false;
		values.setNum(count);
		return ReadArray(values.ptr(), count);
	}

	bool Read(EqString& str)
	{
		int length = 0;
		if (!ReadCount(length, 1) || length > ESM_BINARY_MAX_STRING)
			return false;
		char chars[ESM_BINARY_MAX_STRING];
		if (!ReadArray(chars, length))
			return false;
		str = EqString(chars, length);
		return true;
	}

	// elements without the count
	template<typename T>
	bool ReadArray(T* values, int count)
	{
		if (count < 0 || count > Remaining() / static_cast<VSSize>(sizeof(T)))
			return false;
		return count == 0 || m_stream->Read(values, count, sizeof(T)) == count;
	}

	// reads a count and checks that count elements of elemSize bytes at least are left
	bool ReadCount(int& count, int elemSize)
	{
		return Read(count) && count >= 0 && count <= Remaining() / maMax(elemSize, 1);
	}

private:
	VSSize Remaining() const { return m_lumpEnd - m_stream->Tell(); }

	IFileStream*	m_stream;
	VSSize			m_lumpEnd;
};

// the identifier in the first bytes of the stream, the position is kept
static int esmPeekIdent(IFileStream* stream)
{
	int ident = 0;
	const VSSize pos = stream->Tell();
	if (stream->GetSize() - pos < static_cast<VSSize>(sizeof(ident)) || stream->Read(&ident, 1, sizeof(ident)) != 1)
		ident = 0;
	stream->Seek(pos, FS_SEEK_SET);
	return ident;
}

// calls readLump(type, reader) for each lump from the stream position; false on a broken file or
// when readLump fails
template<typename F>
static bool esmReadBinaryLumps(IFileStream* stream, int ident, const char* name, F readLump)
{
	const VSSize streamSize = stream->GetSize();

	lumpfilehdr_t hdr;
	if (streamSize - stream->Tell() < static_cast<VSSize>(sizeof(hdr)) || stream->Read(&hdr, 1, sizeof(hdr)) != 1)
	{
		MsgError("%s: no header\n", name);
		return false;
	}

	if (hdr.ident != ident || hdr.version != ESM_BINARY_VERSION || hdr.numLumps < 0)
	{
		MsgError("%s: unknown identifier or version %d\n", name, hdr.version);
		return false;
	}

	for (int i = 0; i < hdr.numLumps; ++i)
	{
		lumpfilelump_t lump;
		if (streamSize - stream->Tell() < static_cast<VSSize>(sizeof(lump)) || stream->Read(&lump, 1, sizeof(lump)) != 1
			|| lump.size < 0 || lump.size > streamSize - stream->Tell())
		{
			MsgError("%s: lump %d is out of the data\n", name, i);
			return false;
		}

		const VSSize lumpEnd = stream->Tell() + lump.size;
		CESMBinaryLumpReader reader(stream, lumpEnd);
		if (!readLump(lump.type, reader))
		{
			MsgError("%s: broken lump %d (type %d)\n", name, i, lump.type);
			return false;
		}
		stream->Seek(lumpEnd, FS_SEEK_SET);
	}
	return true;
}

static bool esmReadBinaryBones(CESMBinaryLumpReader& reader, Array<DSBone>& bones)
{
	int count = 0;
	if (!reader.ReadCount(count, sizeof(int) * 4 + sizeof(maVec3) * 2))
		return false;

	bones.setNum(count);
	for (DSBone& bone : bones)
	{
		if (!reader.Read(bone.name) || !reader.Read(bone.parentName)
			|| !reader.Read(bone.boneIdx) || !reader.Read(bone.parentIdx)
			|| !reader.Read(bone.position) || !reader.Read(bone.angles))
			return false;
	}
	return true;
}

void WriteESM(IFileStream* stream, const DSModel& model)
{
	CESMBinaryWriter writer;
	writer.WriteBones(model.bones);

	Array<maVec3> positions(PP_SL);
	Array<maVec3> normals(PP_SL);
	Array<maVec2> texcoords(PP_SL);
	Array<maColor> colors(PP_SL);
	Array<int> vertexIds(PP_SL);

	for (const DSMesh* mesh : model.meshes)
	{
		const int numVerts = mesh->verts.numElem();

		writer.BeginLump(ESM_LUMP_MESH);
		writer.Write(mesh->texture);
		writer.Write(numVerts);
		writer.EndLump();

		positions.setNum(numVerts);
		normals.setNum(numVerts);
		texcoords.setNum(numVerts);
		colors.setNum(numVerts);
		vertexIds.setNum(numVerts);
		for (int i = 0; i < numVerts; ++i)
		{
			const DSVertex& vert = mesh->verts[i];
			positions[i] = vert.position;
			normals[i] = vert.normal;
			texcoords[i] = vert.texcoord;
			colors[i] = vert.color;
			vertexIds[i] = vert.vertexId;
		}

		writer.BeginLump(ESM_LUMP_POSITIONS);
		writer.Write(positions);
		writer.EndLump();

		writer.BeginLump(ESM_LUMP_NORMALS);
		writer.Write(normals);
		writer.EndLump();

		writer.BeginLump(ESM_LUMP_TEXCOORDS);
		writer.Write(texcoords);
		writer.EndLump();

		writer.BeginLump(ESM_LUMP_COLORS);
		writer.Write(colors);
		writer.EndLump();

		writer.BeginLump(ESM_LUMP_WEIGHTS);
		for (const DSVertex& vert : mesh->verts)
		{
			writer.Write(static_cast<ubyte>(vert.weights.numElem()));
			writer.WriteArray(vert.weights.ptr(), vert.weights.numElem());
		}
		writer.EndLump();

		writer.BeginLump(ESM_LUMP_VERTEX_IDS);
		writer.Write(vertexIds);
		writer.EndLump();

		if (mesh->indices.numElem())
		{
			writer.BeginLump(ESM_LUMP_INDICES);
			writer.Write(mesh->indices);
			writer.EndLump();
		}
	}

	writer.WriteTo(stream, ESM_BINARY_IDENT);
}

bool ReadESM(IFileStream* stream, DSModel& model)
{
	DSMesh* mesh = nullptr;
	Array<maVec3> vec3s(PP_SL);
	Array<maVec2> vec2s(PP_SL);
	Array<maColor> colors(PP_SL);
	Array<int> ints(PP_SL);

	return esmReadBinaryLumps(stream, ESM_BINARY_IDENT, "ESM2", [&](int type, CESMBinaryLumpReader& reader) {
		if (type == ESM_LUMP_BONES)
			return esmReadBinaryBones(reader, model.bones);

		if (type == ESM_LUMP_MESH)
		{
			mesh = PPNew DSMesh;
			model.meshes.append(mesh);

			// a vertex takes a byte at least (its weight count), a larger count is broken
			int numVerts = 0;
			if (!reader.Read(mesh->texture) || !reader.Read(numVerts) || numVerts < 0 || numVerts > stream->GetSize())
				return false;

			mesh->verts.setNum(numVerts);
			return true;
		}

		// the stream lumps fill the mesh started before them
		if (type >= ESM_LUMP_POSITIONS && type <= ESM_LUMP_INDICES && !mesh)
			return false;

		const int numVerts = mesh ? mesh->verts.numElem() : 0;
		switch (type)
		{
		case ESM_LUMP_POSITIONS:
		case ESM_LUMP_NORMALS:
			if (!reader.Read(vec3s) || vec3s.numElem() != numVerts)
				return false;
			for (int i = 0; i < numVerts; ++i)
				(type == ESM_LUMP_POSITIONS ? mesh->verts[i].position : mesh->verts[i].normal) = vec3s[i];
			return true;
		case ESM_LUMP_TEXCOORDS:
			if (!reader.Read(vec2s) || vec2s.numElem() != numVerts)
				return false;
			for (int i = 0; i < numVerts; ++i)
				mesh->verts[i].texcoord = vec2s[i];
			return true;
		case ESM_LUMP_COLORS:
			if (!reader.Read(colors) || colors.numElem() != numVerts)
				return false;
			for (int i = 0; i < numVerts; ++i)
				mesh->verts[i].color = colors[i];
			return true;
		case ESM_LUMP_WEIGHTS:
			for (DSVertex& vert : mesh->verts)
			{
				ubyte numWeights = 0;
				if (!reader.Read(numWeights) || numWeights > vert.weights.numAllocated())
					return false;
				vert.weights.setNum(numWeights);
				if (!reader.ReadArray(vert.weights.ptr(), numWeights))
					return false;
			}
			return true;
		case ESM_LUMP_VERTEX_IDS:
			if (!reader.Read(ints) || ints.numElem() != numVerts)
				return false;
			for (int i = 0; i < numVerts; ++i)
				mesh->verts[i].vertexId = ints[i];
			return true;
		case ESM_LUMP_INDICES:
			return reader.Read(mesh->indices);
		}
		return true;
	});
}

void WriteESX(IFileStream* stream, const DSShapeData& data)
{
	CESMBinaryWriter writer;

	writer.BeginLump(ESX_LUMP_REFERENCE);
	writer.Write(data.reference);
	writer.EndLump();

	for (const DSShapeKey* key : data.shapes)
	{
		writer.BeginLump(ESX_LUMP_SHAPE_KEY);
		writer.Write(key->name);
		writer.Write(key->time);
		writer.Write(key->verts);
		writer.EndLump();
	}

	writer.WriteTo(stream, ESX_BINARY_IDENT);
}

bool ReadESX(IFileStream* stream, DSShapeData& shapeData)
{
	return esmReadBinaryLumps(stream, ESX_BINARY_IDENT, "ESX2", [&](int type, CESMBinaryLumpReader& reader) {
		if (type == ESX_LUMP_REFERENCE)
			return reader.Read(shapeData.reference);

		if (type == ESX_LUMP_SHAPE_KEY)
		{
			DSShapeKey* key = PPNew DSShapeKey;
			shapeData.shapes.append(key);

			return reader.Read(key->name) && reader.Read(key->time) && reader.Read(key->verts);
		}
		return true;
	});
}

void WriteESA(IFileStream* stream, const DSModel& skeleton, const DSAnimData& animData)
{
	CESMBinaryWriter writer;
	writer.WriteBones(skeleton.bones);

	writer.BeginLump(ESA_LUMP_FRAMES);
	writer.Write(skeleton.bones.numElem());
	for (int i = 0; i < skeleton.bones.numElem(); ++i)
	{
		const DSBoneFrames& bone = animData.bones[i];
		writer.Write(ArrayCRef<DSAnimFrame>(bone.keyFrames, bone.numFrames));
	}
	writer.EndLump();

	writer.WriteTo(stream, ESA_BINARY_IDENT);
}

bool ReadESA(IFileStream* stream, DSModel& skeleton, DSAnimData& animData)
{
	Array<Array<DSAnimFrame>> boneFrames(PP_SL);
	bool hasFrames = false;

	const bool ok = esmReadBinaryLumps(stream, ESA_BINARY_IDENT, "ESA2", [&](int type, CESMBinaryLumpReader& reader) {
		if (type == ESM_LUMP_BONES)
			return esmReadBinaryBones(reader, skeleton.bones);

		if (type == ESA_LUMP_FRAMES)
		{
			int numBones = 0;
			if (!reader.ReadCount(numBones, sizeof(int)))
				return false;

			boneFrames.setNum(numBones);
			for (Array<DSAnimFrame>& frames : boneFrames)
			{
				if (!reader.Read(frames))
					return false;
			}
			hasFrames = true;
		}
		return true;
	});

	if (!ok)
		return false;

	if (!hasFrames || boneFrames.numElem() != skeleton.bones.numElem())
	{
		MsgError("ESA2: no frames or their bone count %d is not the bone count %d\n", boneFrames.numElem(), skeleton.bones.numElem());
		return false;
	}

	esmSetESAFrames(boneFrames, animData);
	return true;
}

bool LoadESM(DSModel& model, const char* filename)
{
	CMemoryStream file(PP_SL);
	if (!esmReadSourceFile(filename, "ESM", file))
		return false;

	if (esmPeekIdent(&file) == ESM_BINARY_IDENT)
		return ReadESM(&file, model);

	Tokenizer tok;
	tok.setString(reinterpret_cast<const char*>(file.GetBasePointer()), static_cast<int>(file.GetSize()));

	char* str;

	// find faces section
	while ((str = tok.next()) != nullptr)
	{
		if (!CString::CompareCaseIns(str, "bones"))
		{
			if (!ReadBones(tok, model))
				return false;
		}
		else if (!CString::CompareCaseIns(str, "faces"))
		{
			if (!ReadFaces(tok, model))
				return false;
		}

		tok.goToNextLine();
	}

	return true;
}

// The text ESX keys hold the shape positions and normals, the first key (basis) those of the mesh. The keys
// after it become differences from the basis as the other sources give them; the basis stays, the EGF
// generator finds the mesh vertex of a shape vertex by it (AssignShapeKeyVertexIndexes).
static void esmShapesToDifferences(DSShapeData& data)
{
	if (data.shapes.numElem() <= 1)
		return;

	const DSShapeKey& basis = *data.shapes[0];
	Map<int, int> basisVerts(PP_SL);
	for (int i = 0; i < basis.verts.numElem(); ++i)
		basisVerts.insert(basis.verts[i].vertexId, i);

	for (int i = 1; i < data.shapes.numElem(); ++i)
	{
		for (DSShapeVert& vert : data.shapes[i]->verts)
		{
			auto it = basisVerts.find(vert.vertexId);
			if (it.atEnd())
				continue;

			const DSShapeVert& basisVert = basis.verts[*it];
			vert.position -= basisVert.position;
			vert.normal -= basisVert.normal;
		}
	}
}

bool LoadESXShapes( DSShapeData& data, const char* filename )
{
	CMemoryStream file(PP_SL);
	if (!esmReadSourceFile(filename, "ESX", file))
		return false;

	if (esmPeekIdent(&file) == ESX_BINARY_IDENT)
		return ReadESX(&file, data);

	Tokenizer tok;
	tok.setString(reinterpret_cast<const char*>(file.GetBasePointer()), static_cast<int>(file.GetSize()));

	char *str;

	// find faces section
	while ((str = tok.next()) != nullptr)
	{
		if(!CString::CompareCaseIns(str, "reference"))
		{
			data.reference = tok.next(isNotWhiteSpace);
		}
		else if(!CString::CompareCaseIns(str, "verts"))
		{
			if(!ReadShapes(tok, data))
				return false;
		}
			
		tok.goToNextLine();
	}

	esmShapesToDifferences(data);
	return true;
}

// reads one frame: a line per bone with its index, position and angles
static bool esmReadESAFrame(Tokenizer& tok, Array<Array<DSAnimFrame>>& boneFrames)
{
	char* str;
	bool couldRead = false;

	while ((str = tok.next()) != nullptr)
	{
		if (str[0] == '{')
		{
			couldRead = true;
		}
		else if (str[0] == '}')
		{
			return true;
		}
		else if (couldRead)
		{
			const int boneIdx = atoi(str);
			if (!boneFrames.inRange(boneIdx))
			{
				MsgError("ESA parse error, frame of bone %d which is not in the bones\n", boneIdx);
				return false;
			}

			DSAnimFrame& frame = boneFrames[boneIdx].append();
			frame.position.x = readFloat(tok);
			frame.position.y = readFloat(tok);
			frame.position.z = readFloat(tok);

			frame.angles.x = readFloat(tok);
			frame.angles.y = readFloat(tok);
			frame.angles.z = readFloat(tok);
		}
		else
			tok.goToNextLine();
	}

	return false;
}

// reads the frames section: a frame time followed by the frame in braces
static bool esmReadESAFrames(Tokenizer& tok, Array<Array<DSAnimFrame>>& boneFrames)
{
	char* str;
	bool couldRead = false;

	while ((str = tok.next()) != nullptr)
	{
		if (str[0] == '{')
		{
			couldRead = true;
		}
		else if (str[0] == '}')
		{
			return true;
		}
		else if (couldRead)
		{
			// the frame time is not used, the frames go in order
			if (!esmReadESAFrame(tok, boneFrames))
				return false;
		}
		else
			tok.goToNextLine();
	}

	return true;
}

EqString FindESAFile(const char* dir, const char* animName)
{
	const EqString fileName = fnmPathExtractExt(animName, true) == "esa" ? EqString(animName) : EqString(animName) + ".esa";

	// the exporter writes to anims
	EqString filePath = fnmPathCombine(dir, "anims", fileName);
	if (g_fileSystem->FileExist(filePath))
		return filePath;

	filePath = fnmPathCombine(dir, fileName);
	if (g_fileSystem->FileExist(filePath))
		return filePath;

	return EqString::EmptyStr;
}

bool LoadESA(DSModel& skeleton, DSAnimData& animData, const char* filename)
{
	CMemoryStream file(PP_SL);
	if (!esmReadSourceFile(filename, "ESA", file))
		return false;

	if (esmPeekIdent(&file) == ESA_BINARY_IDENT)
		return ReadESA(&file, skeleton, animData);

	Tokenizer tok;
	tok.setString(reinterpret_cast<const char*>(file.GetBasePointer()), static_cast<int>(file.GetSize()));

	Array<Array<DSAnimFrame>> boneFrames(PP_SL);
	bool hasFrames = false;

	char* str;
	while ((str = tok.next()) != nullptr)
	{
		if (!CString::CompareCaseIns(str, "bones"))
		{
			if (!ReadBones(tok, skeleton))
				return false;
		}
		else if (!CString::CompareCaseIns(str, "frames"))
		{
			boneFrames.setNum(skeleton.bones.numElem());
			if (!esmReadESAFrames(tok, boneFrames))
				return false;

			hasFrames = true;
		}
		else
			tok.goToNextLine();
	}

	if (!hasFrames)
	{
		MsgError("ESA '%s' has no frames\n", filename);
		return false;
	}

	esmSetESAFrames(boneFrames, animData);
	return true;
}

DSShapeData::~DSShapeData()
{
	for(int i = 0; i < shapes.numElem(); i++)
		delete shapes[i];
}

int FindShapeKeyIndex(const DSShapeData& data, const char* shapeKeyName )
{
	for(int i = 0; i < data.shapes.numElem(); i++)
	{
		if(!CString::CompareCaseIns(data.shapes[i]->name.ToCString(), shapeKeyName))
			return i;
	}

	return -1;
}

void AssignShapeKeyVertexIndexes(DSModel& mod, const DSShapeData* shapeData)
{
	if (!shapeData || shapeData->shapes.numElem() <= 1)
		return;

	Msg("Assigning vertex indiexes to shape keys\n");

	const DSShapeKey& basis = *shapeData->shapes[0];
	for(DSMesh* grp : mod.meshes)
	{
		for(DSVertex& grpVert : grp->verts)
		{
			for(const DSShapeVert& basisVert : basis.verts)
			{
				if(grpVert.position == basisVert.position && grpVert.normal == basisVert.normal)
					grpVert.vertexId = basisVert.vertexId;
			}
		}
	}
}

} // namespace