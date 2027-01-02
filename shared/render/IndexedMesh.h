//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: Indexed mesh data with batches
//////////////////////////////////////////////////////////////////////////////////

#pragma once

// part of a mesh with one material, the same in the memory and in the files. The indices are of the whole mesh
struct MeshBatch
{
	uint32	startVertex{ 0 };
	uint32	startIndex{ 0 };
	uint32	numVertices{ 0 };
	uint32	numIndices{ 0 };

	short	materialIndex{ -1 };
	ushort	flags{ 0 };
};
static_assert(sizeof(MeshBatch) == 20, "MeshBatch is stored in files");

struct MeshLodInfo	// maps to batches[firstBatchIdx .. numBatches]
{
	int		firstBatchIdx{ -1 };
	int		numBatches{ 0 };
	float	simplifyThreshold{ 1.0f };
};

using MeshLodTable = Array<MeshLodInfo>;

// Indices of 16 or 32 bits. 32 bits by default, the size changes only by Set16Bit
class MeshIndices
{
public:
	uint32					operator[](int idx) const { return m_is16Bit ? m_indices16[idx] : m_indices32[idx]; }

	int						numElem() const { return m_is16Bit ? m_indices16.numElem() : m_indices32.numElem(); }
	bool					isEmpty() const { return numElem() == 0; }
	void					clear(bool deallocate = false);
	void					reserve(int numIndices);
	void					setNum(int numIndices);
	void					append(uint32 index);

	bool					Is16Bit() const { return m_is16Bit; }
	void					Set16Bit(bool is16Bit);		// converts the indices, they must fit

	int						GetStride() const { return m_is16Bit ? sizeof(uint16) : sizeof(uint32); }
	ubyte*					GetData() { return m_is16Bit ? reinterpret_cast<ubyte*>(m_indices16.ptr()) : reinterpret_cast<ubyte*>(m_indices32.ptr()); }
	const ubyte*			GetData() const { return const_cast<MeshIndices*>(this)->GetData(); }

	// direct access of the code that works only with 32 bits
	Array<uint32>&			Get32() { ASSERT(!m_is16Bit); return m_indices32; }
	const Array<uint32>&	Get32() const { ASSERT(!m_is16Bit); return m_indices32; }

private:
	Array<uint16>			m_indices16{ PP_SL };
	Array<uint32>			m_indices32{ PP_SL };
	bool					m_is16Bit{ false };
};

template <typename VERTEX_TYPE>
struct IndexedMesh
{
	using Batch = MeshBatch;

	// new batch that starts at the end of the mesh
	Batch& New_Batch()
	{
		Batch& newBatch = batches.append();
		newBatch.startVertex = vertices.numElem();
		newBatch.startIndex = indices.numElem();
		return newBatch;
	}

	void Clear(bool deallocate = false)
	{
		batches.clear(deallocate);
		vertices.clear(deallocate);
		indices.clear(deallocate);
	}

	Array<Batch>		batches{ PP_SL };
	Array<VERTEX_TYPE>	vertices{ PP_SL };
	MeshIndices			indices;
};

//-------------------------------------------------------------------------------------------------

inline void MeshIndices::clear(bool deallocate)
{
	m_indices16.clear(deallocate);
	m_indices32.clear(deallocate);
}

inline void MeshIndices::reserve(int numIndices)
{
	if (m_is16Bit)
		m_indices16.reserve(numIndices);
	else
		m_indices32.reserve(numIndices);
}

inline void MeshIndices::setNum(int numIndices)
{
	if (m_is16Bit)
		m_indices16.setNum(numIndices);
	else
		m_indices32.setNum(numIndices);
}

inline void MeshIndices::append(uint32 index)
{
	if (m_is16Bit)
	{
		ASSERT_MSG(index <= USHRT_MAX, "Index %u does not fit 16 bits", index);
		m_indices16.append(static_cast<uint16>(index));
	}
	else
		m_indices32.append(index);
}

inline void MeshIndices::Set16Bit(bool is16Bit)
{
	if (m_is16Bit == is16Bit)
		return;

	MeshIndices converted;
	converted.m_is16Bit = is16Bit;
	converted.reserve(numElem());
	for (int i = 0; i < numElem(); ++i)
		converted.append((*this)[i]);

	m_indices16.swap(converted.m_indices16);
	m_indices32.swap(converted.m_indices32);
	m_is16Bit = is16Bit;
}
