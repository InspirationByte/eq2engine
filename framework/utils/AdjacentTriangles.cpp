//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: The triangle adjacency generator
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "AdjacentTriangles.h"

namespace AdjacentTriangles
{

Edge Edge::Swap() const
{
	return Edge{ idx[1], idx[0] };
}

bool Edge::IsConnected(const Edge& other, bool &swap) const
{
	swap = false;

	const bool connected = ((idx[0] == other.idx[0]) || (idx[1] == other.idx[1]));
	if (connected)
	{
		swap = true;
		return true;
	}

	const Edge swapped_edge = other.Swap();
	return ((idx[0] == swapped_edge.idx[0]) || (idx[1] == swapped_edge.idx[1]));
}

void Triangle::InitEdge(int i, Edge& e)
{
	e.idx[0] = indices[i];
	e.idx[1] = indices[(i + 1) % 3];
}

bool Triangle::GetValidEdge(const Edge& edge, int &edge_idx, bool ignoreOrder) const
{
	edge_idx = -1;
	for(int i = 0; i < 3; i++)
	{
		if(edges[i] == edge || (ignoreOrder && edges[i] == edge.Swap()) )
		{
			edge_idx = i;
			return true;
		}
	}
	return false;
}

// quad helper
int Triangle::GetOppositeVertexIndex(int edge_idx) const
{
	return indices[(edge_idx + 2) % 3];
}

bool Triangle::Compare(int v1, int v2, int v3) const
{
	return	(indices[0] == v1 && indices[1] == v2 && indices[2] == v3 ) ||
			(indices[1] == v1 && indices[2] == v2 && indices[0] == v3 ) ||
			(indices[2] == v1 && indices[0] == v2 && indices[1] == v3 );
}

//--------------------------------------------

CAdjacentTriangleGraph::CAdjacentTriangleGraph(const Array<int>& indices)
{
	Build(indices.ptr(), indices.numElem());
}

CAdjacentTriangleGraph::CAdjacentTriangleGraph(const int* indices, int num_indices)
{
	Build(indices, num_indices);
}

CAdjacentTriangleGraph::CAdjacentTriangleGraph(	const ubyte* input_verts,
												int vert_stride, 
												int vert_ofs, 
												const int* indices, 
												int num_indices)
{
	BuildWithVertices(input_verts, vert_stride, vert_ofs, indices, num_indices);
}

void CAdjacentTriangleGraph::Clear()
{
	m_triangleList.clear();
}

int CAdjacentTriangleGraph::FindTriangleByEdge(	const Edge& edge,
												int& found_edge_idx, 
												bool ignore_order) const
{
	for(int i = 0; i < m_triangleList.numElem(); i++)
	{
		if(m_triangleList[i].GetValidEdge(edge, found_edge_idx, ignore_order))
			return i;
	}

	return -1;
}

int CAdjacentTriangleGraph::FindTriangle(int v1, int v2, int v3, bool ignore_order) const
{
	for(int i = 0; i < m_triangleList.numElem(); i++)
	{
		if(m_triangleList[i].Compare(v1,v2,v3) || (ignore_order && m_triangleList[i].Compare(v3,v2,v1)))
			return i;
	}

	return -1;
}

//----------------------------------------------------------------------------------------------

void CAdjacentTriangleGraph::GetIslands(Array<Island>& islands) const
{
	Array<bool> visited(PP_SL);
	visited.setNum(m_triangleList.numElem());
	for (bool& isVisited : visited)
		isVisited = false;

	// sort triangles to new islands
	Array<const Triangle*> openSet(PP_SL);
	for (int i = 0; i < m_triangleList.numElem(); i++)
	{
		if (visited[i])
			continue;
		visited[i] = true;
		openSet.append(&m_triangleList[i]);

		Island& island = islands.append();
		while (openSet.numElem())
		{
			const Triangle* tri = openSet.popBack();
			island.append({ tri->indices[0], tri->indices[1], tri->indices[2] });

			for (const Triangle* con : tri->vertexCon)
			{
				bool& isVisited = visited[static_cast<int>(con - m_triangleList.ptr())];
				if (isVisited)
					continue;
				isVisited = true;
				openSet.append(con);
			}
		}
	}
}

void CAdjacentTriangleGraph::GenOptimizedTriangleList( Array<int>& output ) const
{
	// sort triangles to new islands
	Array<Island> islands(PP_SL);
	GetIslands(islands);

	// next we need to join islands
	for(int i = 0; i < islands.numElem(); i++)
	{
		const Island& island = islands[i];
		output.resize(output.numElem() + island.numElem()*3);

		for(const ITriangle& tri : island)
		{
			output.append(tri[0]);
			output.append(tri[1]);
			output.append(tri[2]);
		}
	}
}

void CAdjacentTriangleGraph::GenOptimizedStrips( Array<int>& output, bool usePrimRestart ) const
{
	ASSERT_FAIL("CAdjacentTriangleGraph::GenOptimizedStrips not implemented");
}

// builds triangles and their neighbour tables, connected triangles have same vertexIds
void CAdjacentTriangleGraph::BuildTriangles(ArrayCRef<int> indices, ArrayCRef<int> vertexIds)
{
	const int numTriangles = indices.numElem() / 3;

	// neighbours are referenced by pointers, the list must not be reallocated
	m_triangleList.clear();
	m_triangleList.resize(numTriangles);
	for (int i = 0; i < numTriangles; ++i)
	{
		Triangle& newTri = m_triangleList.append();
		for (int j = 0; j < 3; ++j)
			newTri.indices[j] = indices[i * 3 + j];
		for (int j = 0; j < 3; ++j)
			newTri.InitEdge(j, newTri.edges[j]);
	}

	// triangle corners of every vertex are linked one after another, the last one goes first
	int numVertices = 0;
	for (const int vertexId : vertexIds)
		numVertices = maMax(numVertices, vertexId + 1);

	Array<int> firstCorner(PP_SL);
	firstCorner.setNum(numVertices);
	for (int& corner : firstCorner)
		corner = -1;

	Array<int> nextCorner(PP_SL);
	nextCorner.setNum(numTriangles * 3);
	for (int i = 0; i < nextCorner.numElem(); ++i)
	{
		nextCorner[i] = firstCorner[vertexIds[i]];
		firstCorner[vertexIds[i]] = i;
	}

	Array<int> neighbours(PP_SL);
	for (int i = 0; i < numTriangles; ++i)
	{
		Triangle& tri = m_triangleList[i];

		neighbours.clear();
		for (int j = 0; j < 3; ++j)
		{
			for (int corner = firstCorner[vertexIds[i * 3 + j]]; corner != -1; corner = nextCorner[corner])
			{
				if (corner / 3 != i)
					neighbours.append(corner / 3);
			}
		}
		arraySort(neighbours, [](int a, int b) { return a - b; });

		for (int n = 0; n < neighbours.numElem(); ++n)
		{
			const int neighbourIdx = neighbours[n];
			if (n > 0 && neighbours[n - 1] == neighbourIdx)
				continue;
			Triangle& neighbour = m_triangleList[neighbourIdx];
			tri.vertexCon.append(&neighbour);

			// edge connections in any direction
			for (int j = 0; j < 3; ++j)
			{
				const int from = vertexIds[i * 3 + j];
				const int to = vertexIds[i * 3 + (j + 1) % 3];
				for (int k = 0; k < 3; ++k)
				{
					const int otherFrom = vertexIds[neighbourIdx * 3 + k];
					const int otherTo = vertexIds[neighbourIdx * 3 + (k + 1) % 3];
					if ((from == otherFrom && to == otherTo) || (from == otherTo && to == otherFrom))
						tri.edgeCon[j] = &neighbour;
				}
			}
		}
	}
}

// builds adjacency and neigbourhood data for triangles using only indices
void CAdjacentTriangleGraph::Build( const int* in_trilistidxs, int num_indices)
{
	const ArrayCRef<int> indices(in_trilistidxs, num_indices);
	BuildTriangles(indices, indices);
}

// builds adjacency and neigbourhood data for triangles with vertex position comparison
void CAdjacentTriangleGraph::BuildWithVertices(	const ubyte* input_verts, int vert_stride, int vert_ofs, const int* in_trilistidxs, int num_indices)
{
	auto getPosition = [&](int index) -> const maVec3& {
		return *(const maVec3*)(input_verts + vert_ofs + index * vert_stride);
	};

	// corners along the X axis, so the same positions are near each other
	Array<int> corners(PP_SL);
	corners.setNum(num_indices);
	for (int i = 0; i < num_indices; ++i)
		corners[i] = i;
	arraySort(corners, [&](int a, int b) {
		return sortCompare(getPosition(in_trilistidxs[a]).x, getPosition(in_trilistidxs[b]).x);
	});

	Array<int> vertexIds(PP_SL);
	vertexIds.setNum(num_indices);
	for (int& vertexId : vertexIds)
		vertexId = -1;

	// every group of the same positions has the id of its first corner
	Array<int> openSet(PP_SL);
	for (int i = 0; i < num_indices; ++i)
	{
		if (vertexIds[corners[i]] != -1)
			continue;
		vertexIds[corners[i]] = i;
		openSet.append(i);
		while (openSet.numElem())
		{
			const int current = openSet.popBack();
			const maVec3& position = getPosition(in_trilistidxs[corners[current]]);
			for (const int step : { -1, 1 })
			{
				for (int j = current + step; j >= 0 && j < num_indices; j += step)
				{
					const maVec3 offset = getPosition(in_trilistidxs[corners[j]]) - position;
					if (maSqr(offset.x) >= F_EPS)
						break;
					if (vertexIds[corners[j]] != -1 || maLengthSqr(offset) >= F_EPS)
						continue;
					vertexIds[corners[j]] = i;
					openSet.append(j);
				}
			}
		}
	}

	BuildTriangles(ArrayCRef<int>(in_trilistidxs, num_indices), vertexIds);
}

#if 0
// TODO: adjacency edges outline

struct Triangle
{
	maVec3 v1;
	maVec3 v2;
	maVec3 v3;

	const maVec3& operator[](int index) const 
	{
		ASSERT(index >= 0 && index <= 2);
		return (&v1)[index];
	}

	maVec3& operator[](int index)
	{
		ASSERT(index >= 0 && index <= 2);
		return (&v1)[index];
	}
};

struct EdgeSpan
{
	int first = 0;
	int count = 0;
	float direction = 1.0f;
};

static void EdgeListToStripXZ(Array<maVec3>& edgeVerts, Array<EdgeSpan>& edgeSpans)
{
	// make edgeVerts unique and sort them by connection
	using VertHash = std::pair<uint, int>;
	struct Edge
	{
		VertHash vertA;
		VertHash vertB;
	};

	Array<Edge> edges(PP_SL);
	edges.reserve(edgeVerts.numElem() / 2);

	// identify unique vertices and hash edges
	{
		Array<VertHash> edgeVertsUniqueMap(PP_SL);
		edgeVertsUniqueMap.reserve(edgeVerts.numElem());
		for (int i = 0; i < edgeVerts.numElem(); ++i)
		{
			const UINT fixedHash = maHashVector2D(edgeVerts[i].xz(), 0.1f);
			int vertIdx = arrayFindIndexF(edgeVertsUniqueMap, [=](const VertHash& vertId) {
				return vertId.first == fixedHash;
			});

			if (vertIdx == -1)
				vertIdx = edgeVertsUniqueMap.numElem();
			edgeVertsUniqueMap.appendEmplace(fixedHash, vertIdx);
		}

		for (int i = 0; i < edgeVertsUniqueMap.numElem(); i += 2)
		{
			if (edgeVertsUniqueMap[i] != edgeVertsUniqueMap[i + 1])
				edges.append(Edge{ edgeVertsUniqueMap[i], edgeVertsUniqueMap[i + 1] });
		}
	}

	const int numOldVerts = edgeVerts.numElem();
	edgeVerts.reserve(numOldVerts + edges.numElem());

	EdgeSpan* curEdgeSpan = &edgeSpans.append();

	// sorted insert by shared edges and remap edgeVerts
	int nextEdge = 0;
	while (edges.numElem())
	{
		const Edge edge = edges[nextEdge];
		edges.fastRemoveIndex(nextEdge);

		// add first vertex of edge
		edgeVerts.append(edgeVerts[edge.vertA.second]);
		++curEdgeSpan->count;

		// find next edge and proceed
		nextEdge = arrayFindIndexF(edges, [&](const Edge& otherEdge) {
			return edge.vertB.first == otherEdge.vertA.first;
		});

		if (nextEdge != -1)
			continue;

		// skip them and restart
		if (curEdgeSpan->count <= 2)
		{
			curEdgeSpan->first = edgeVerts.numElem() - numOldVerts;
			curEdgeSpan->count = 0;
			nextEdge = 0;
		}
		else
		{
			// if any vertex of current edge set lies inside of any previous edge span, invert current span
			ArrayCRef<maVec3> currentEdgeVerts(edgeVerts.ptr() + curEdgeSpan->first + numOldVerts, curEdgeSpan->count);
			bool anyInside = false;
			for (int i = 0; i < edgeSpans.numElem() - 1; ++i)
			{
				ArrayCRef<maVec3> otherEdgeVerts(edgeVerts.ptr() + edgeSpans[i].first, edgeSpans[i].count);
				for (const maVec3 vert : currentEdgeVerts)
				{
					maVec3 tmp;
					if (maDistancePointPoly2D(vert, otherEdgeVerts, tmp) > 0.0f)
					{
						curEdgeSpan->direction *= -1;
						anyInside = true;
						break;
					}
				}

				if (anyInside)
					break;
			}

			// start over
			if (edges.numElem()) {
				curEdgeSpan = &edgeSpans.append();
				curEdgeSpan->first = edgeVerts.numElem() - numOldVerts;
				nextEdge = 0;
			}
		}
	}

	edgeVerts.removeRange(0, numOldVerts);
	edgeVerts.resize(edgeVerts.numElem());
}

static bool MeshEdgeIsExternalXZ(int indPolyCheck, ArrayCRef<Triangle> triList, const maVec2& p1, const maVec2& p2)
{
	static float tolerance = maSqr(0.1f);

	for (int i = 0; i < triList.numElem(); i++) 
	{
		if (i == indPolyCheck)
			continue;

		const Triangle& tri = triList[i];
		for (int j = 0; j < 3; j++)
		{
			maVec2 edge[2];
			edge[0] = tri[j].xz();
			edge[1] = tri[(j + 1) % 3].xz();

			if (maDistanceSqr(p1, edge[0]) < tolerance && maDistanceSqr(p2, edge[1]) < tolerance)
				return false;
			if (maDistanceSqr(p1, edge[1]) < tolerance && maDistanceSqr(p2, edge[0]) < tolerance)
				return false;
		}
	}
	return true;
}

static void MeshGetOutermostEdgesXZ(ArrayCRef<Triangle> triList, Array<maVec3>& edgeVerts, Array<EdgeSpan>& edgeSpans)
{
	edgeVerts.reserve(triList.numElem() * 3);

	for (int i = 0; i < triList.numElem(); i++)
	{
		const Triangle& tri = triList[i];
		for (int j = 0; j < 3; j++)
		{
			maVec3 edge[2];
			edge[0] = tri[j];
			edge[1] = tri[(j + 1) % 3];

			if (!MeshEdgeIsExternalXZ(i, triList, edge[0].xz(), edge[1].xz()))
				continue;

			edgeVerts.append(edge[0]);
			edgeVerts.append(edge[1]);
		}
	}

	EdgeListToStripXZ(edgeVerts, edgeSpans);
}
#endif

}; // namespace AdjacentTriangles