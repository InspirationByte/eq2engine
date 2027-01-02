//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2022
//////////////////////////////////////////////////////////////////////////////////
// Description: Object spatial list
//////////////////////////////////////////////////////////////////////////////////

#pragma once

struct SpatialListUtil
{
	static int				Hash(const maIntVec2& cell, int maxSize);
	static int				SizeInCells(float units);
	static maIntVec2		GetCell(const maVec3& pos);
	static maVec3			GetPosition(const maIntVec2& cell);
};

template<typename T>
struct SpatialObjectAccessor
{
	static maVec3 GetPosition(T* obj);
};

class SpatialList
{
public:
	using WalkCellFunc = EqFunction<bool(ushort idx)>;


	SpatialList(PPSourceLine sl, const int poolSize);

	void Clear();
	void Add(const maIntVec2 cell, ushort id);
	void QueryCell(const maIntVec2& cell, const WalkCellFunc& func) const;

	template<typename T>
	void Add(T* obj, ushort id)
	{
		const maIntVec2 cell = SpatialListUtil::GetCell(SpatialObjectAccessor<T>::GetPosition(obj));
		Add(cell, id);
	}

private:
	struct Item
	{
		ushort id;
		ushort next;
		TVec2D<short> pos;
	};

	Array<Item>		m_pool;
	int				m_poolHead{ 0 };

	Array<ushort>	m_buckets;
};
