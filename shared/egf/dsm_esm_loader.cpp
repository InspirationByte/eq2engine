//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: ESM model, ESX shape key and ESA animation loaders
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "core/IFileSystem.h"
#include "utils/Tokenizer.h"
#include "dsm_esm_loader.h"
#include "dsm_loader.h"
#include "egf/studiomodel.h"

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
					pCurrentGroup->verts.resize(1024);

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

bool LoadESM(DSModel& model, const char* filename)
{
	Tokenizer tok;
	{
		IFileStreamPtr pFile = g_fileSystem->Open(filename, FS_OPEN_READ);
		if (!pFile)
		{
			MsgError("Failed to open ESM '%s'\n", filename);
			return false;
		}
		tok.setFile(pFile);
	}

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

bool LoadESXShapes( DSShapeData& data, const char* filename )
{
	Tokenizer tok;
	{
		IFileStreamPtr pFile = g_fileSystem->Open(filename, FS_OPEN_READ);
		if (!pFile)
		{
			MsgError("Failed to open ESX '%s'\n", filename);
			return false;
		}
		tok.setFile(pFile);
	}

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

	return true;
}

// reads one frame: a line per bone with its index, position and angles
static bool ReadESAFrame(Tokenizer& tok, Array<Array<DSAnimFrame>>& boneFrames)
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
static bool ReadESAFrames(Tokenizer& tok, Array<Array<DSAnimFrame>>& boneFrames)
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
			if (!ReadESAFrame(tok, boneFrames))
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
	Tokenizer tok;
	{
		IFileStreamPtr pFile = g_fileSystem->Open(filename, FS_OPEN_READ);
		if (!pFile)
		{
			MsgError("Failed to open ESA '%s'\n", filename);
			return false;
		}
		tok.setFile(pFile);
	}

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
			if (!ReadESAFrames(tok, boneFrames))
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

	animData.bones = PPNew DSBoneFrames[boneFrames.numElem()];
	for (int i = 0; i < boneFrames.numElem(); ++i)
	{
		DSBoneFrames& bone = animData.bones[i];
		bone.numFrames = boneFrames[i].numElem();
		bone.keyFrames = PPNew DSAnimFrame[bone.numFrames];
		memcpy(bone.keyFrames, boneFrames[i].ptr(), bone.numFrames * sizeof(DSAnimFrame));
	}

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