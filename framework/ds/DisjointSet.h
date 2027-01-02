//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: Disjoint sets of indices (union-find), finds connected parts
//////////////////////////////////////////////////////////////////////////////////

#pragma once

class DisjointSet
{
public:
	// every index is in its own set
	DisjointSet(const PPSourceLine& sl, int count)
		: m_parents(sl)
	{
		m_parents.setNum(count);
		for (int i = 0; i < count; ++i)
			m_parents[i] = i;
	}

	int		GetCount() const { return m_parents.numElem(); }

	// the root index of the set, the smallest one in it
	int		Find(int idx);
	void	Join(int idxA, int idxB);

private:
	Array<int>	m_parents;
};

inline int DisjointSet::Find(int idx)
{
	while (m_parents[idx] != idx)
	{
		m_parents[idx] = m_parents[m_parents[idx]];
		idx = m_parents[idx];
	}
	return idx;
}

inline void DisjointSet::Join(int idxA, int idxB)
{
	const int rootA = Find(idxA);
	const int rootB = Find(idxB);
	if (rootA < rootB)
		m_parents[rootB] = rootA;
	else
		m_parents[rootA] = rootB;
}
