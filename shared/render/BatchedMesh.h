//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Batched Indexed mesh data
//////////////////////////////////////////////////////////////////////////////////

#pragma once

// generic indexed mesh. File-friendly
template <typename VERTEX_TYPE, typename INDEX_TYPE>
struct BatchedMesh
{
public:
	virtual ~BatchedMesh() = default;

	struct Batch
	{
		INDEX_TYPE	startVertex{ 0 };
		INDEX_TYPE	startIndex{ 0 };
		INDEX_TYPE	numVertices{ 0 };
		INDEX_TYPE	numIndices{ 0 };

		short		materialIndex{ -1 };
		ushort		flags{ 0 };
	};

	struct FileHeader
	{
		int			numBatches{ 0 };
		INDEX_TYPE	numVertices{ 0 };
		INDEX_TYPE	numIndices{ 0 };
	};

	// converts a batch of a mesh with another index type
	template <typename SOURCE_BATCH>
	static Batch ConvertBatch(const SOURCE_BATCH& from)
	{
		Batch batch;
		batch.startVertex = static_cast<INDEX_TYPE>(from.startVertex);
		batch.startIndex = static_cast<INDEX_TYPE>(from.startIndex);
		batch.numVertices = static_cast<INDEX_TYPE>(from.numVertices);
		batch.numIndices = static_cast<INDEX_TYPE>(from.numIndices);
		batch.materialIndex = from.materialIndex;
		batch.flags = from.flags;
		return batch;
	}

	Array<Batch>		batches{ PP_SL };
	Array<VERTEX_TYPE>	vertices{ PP_SL };
	Array<INDEX_TYPE>	indices{ PP_SL };

	// creates new batch in this instance
	// also will fill start vertex and start index
	Batch& New_Batch() 
	{
		Batch& newBatch = batches.append();

		newBatch.startVertex = vertices.numElem();
		newBatch.startIndex = indices.numElem();
		return newBatch;
	}

	Batch& FindOrAdd_Batch(short materialIndex)
	{
		for (int i = 0; i < batches.numElem(); ++i)
		{
			if (batches[i].materialIndex == materialIndex) 
				return batches[i];
		}

		Batch& newBatch = New_Batch();
		newBatch.materialIndex = materialIndex;
		return newBatch;
	}

	// deletes all data
	void Clear(bool deallocate = false)
	{
		batches.clear(deallocate);
		vertices.clear(deallocate);
		indices.clear(deallocate);
	}

	template <typename DEST_VERTEX, typename SOURCE_VERTEX>
	using VertexConvertFunc = DEST_VERTEX(*)(const SOURCE_VERTEX& from);

	static VERTEX_TYPE DefaultConvertVertexFunc(const VERTEX_TYPE& from)
	{
		return from;
	}

	// writes only the indices, as STORE_INDEX_TYPE
	template <class STORE_INDEX_TYPE = INDEX_TYPE>
	void SaveIndices(IFileStream* stream) const
	{
		if constexpr (std::is_same_v<STORE_INDEX_TYPE, INDEX_TYPE>)
		{
			stream->Write(indices.ptr(), indices.numElem(), sizeof(INDEX_TYPE));
		}
		else
		{
			Array<STORE_INDEX_TYPE> storeIndices(PP_SL);
			storeIndices.reserve(indices.numElem());
			for (const INDEX_TYPE index : indices)
				storeIndices.append(static_cast<STORE_INDEX_TYPE>(index));
			stream->Write(storeIndices.ptr(), storeIndices.numElem(), sizeof(STORE_INDEX_TYPE));
		}
	}

	// reads only the indices stored as STORE_INDEX_TYPE
	template <class STORE_INDEX_TYPE = INDEX_TYPE>
	void LoadIndices(IFileStream* stream, int numIndices)
	{
		indices.setNum(numIndices);
		if constexpr (std::is_same_v<STORE_INDEX_TYPE, INDEX_TYPE>)
		{
			stream->Read(indices.ptr(), numIndices, sizeof(INDEX_TYPE));
		}
		else
		{
			Array<STORE_INDEX_TYPE> storeIndices(PP_SL);
			storeIndices.setNum(numIndices);
			stream->Read(storeIndices.ptr(), numIndices, sizeof(STORE_INDEX_TYPE));
			for (int i = 0; i < numIndices; ++i)
				indices[i] = static_cast<INDEX_TYPE>(storeIndices[i]);
		}
	}

	// serializes data. The mesh must fit STORE_INDEX_TYPE
	template <class STORE_INDEX_TYPE = INDEX_TYPE, class STORE_VERTEX_TYPE = VERTEX_TYPE>
	void Save(
		IFileStream* stream, 
		VertexConvertFunc<STORE_VERTEX_TYPE, VERTEX_TYPE> convertVertexFunc = DefaultConvertVertexFunc) const
	{
		using StoreMesh = BatchedMesh<VERTEX_TYPE, STORE_INDEX_TYPE>;

		// write header
		typename StoreMesh::FileHeader hdr;
		hdr.numBatches = batches.numElem();
		hdr.numVertices = static_cast<STORE_INDEX_TYPE>(vertices.numElem());
		hdr.numIndices = static_cast<STORE_INDEX_TYPE>(indices.numElem());

		stream->Write(&hdr, 1, sizeof(hdr));

		// write batches
		for (const Batch& batch : batches)
		{
			const typename StoreMesh::Batch storeBatch = StoreMesh::ConvertBatch(batch);
			stream->Write(&storeBatch, 1, sizeof(storeBatch));
		}

		// write vertices
		for (int i = 0; i < vertices.numElem(); i++)
		{
			STORE_VERTEX_TYPE vtx = convertVertexFunc(vertices[i]);
			stream->Write(&vtx, 1, sizeof(STORE_VERTEX_TYPE));
		}

		// write indices
		SaveIndices<STORE_INDEX_TYPE>(stream);
	}

	// loads all data
	template <class STORE_INDEX_TYPE = INDEX_TYPE, class STORE_VERTEX_TYPE = VERTEX_TYPE>
	void Load(IFileStream* stream,
		VertexConvertFunc<VERTEX_TYPE, STORE_VERTEX_TYPE> convertVertexFunc = DefaultConvertVertexFunc)
	{
		using StoreMesh = BatchedMesh<VERTEX_TYPE, STORE_INDEX_TYPE>;

		// read header
		typename StoreMesh::FileHeader hdr;
		stream->Read(&hdr, 1, sizeof(hdr));

		// resize arrays
		batches.setNum(hdr.numBatches);
		vertices.setNum(hdr.numVertices);

		// read batches
		for (Batch& batch : batches)
		{
			typename StoreMesh::Batch storeBatch;
			stream->Read(&storeBatch, 1, sizeof(storeBatch));
			batch = ConvertBatch(storeBatch);
		}

		// read vertices
		for (int i = 0; i < hdr.numVertices; i++)
		{
			STORE_VERTEX_TYPE vert;
			stream->Read(&vert, 1, sizeof(STORE_VERTEX_TYPE));

			vertices[i] = convertVertexFunc(vert);
		}

		// read indices
		LoadIndices<STORE_INDEX_TYPE>(stream, hdr.numIndices);
	}
};

struct BatchedMeshLodInfo	// maps to batches[firstBatchIdx .. numBatches]
{
	int		firstBatchIdx{ -1 };
	int		numBatches{ 0 };
	float	simplifyThreshold{ 1.0f };
};

using BatchedMeshLodTable = Array<BatchedMeshLodInfo>;
