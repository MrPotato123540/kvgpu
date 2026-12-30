// SPDX-License-Identifier: GPL-3.0-or-later
// Puts the triangles of a mesh in an order that uses each transformed vertex
// again while the GPU still has it. kvgpu keeps the last 32 of them and needs
// 16 clocks for each one that it lost.

#ifndef HPL_TRIANGLE_ORDER_H
#define HPL_TRIANGLE_ORDER_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hpl {

	// Vertices transformed for a triangle list: the cache drops the oldest one.
	inline size_t CountTransformedVertices(const uint16_t* apIndices, size_t alCount,
		size_t alVertexCount, size_t alCacheSize = 32)
	{
		std::vector<size_t> vEntered(alVertexCount, 0);	// the number of its last miss
		size_t lMisses = 0;
		for(size_t i = 0; i < alCount; ++i)
		{
			size_t& lEntered = vEntered[apIndices[i]];
			if(lEntered == 0 || lMisses - lEntered >= alCacheSize) lEntered = ++lMisses;
		}
		return lMisses;
	}

	// Goes from vertex to vertex and emits all triangles left around it. The
	// next one is the neighbour that entered the cache first and will still be
	// there when its own triangles are done. Every triangle keeps its winding.
	// alCount is a multiple of three, all indices are below alVertexCount.
	inline void OrderTriangles(const uint16_t* apIndices, size_t alCount, size_t alVertexCount,
		std::vector<uint16_t>& avOut, size_t alCacheSize = 32)
	{
		avOut.clear();
		avOut.reserve(alCount);
		// Triangles around each vertex: vTriangles[vFirst[v] .. vFirst[v + 1]]
		std::vector<uint32_t> vFirst(alVertexCount + 1, 0), vTriangles(alCount), vLeft(alVertexCount, 0);
		for(size_t i = 0; i < alCount; ++i) ++vLeft[apIndices[i]];
		for(size_t v = 0; v < alVertexCount; ++v) vFirst[v + 1] = vFirst[v] + vLeft[v];
		std::vector<uint32_t> vNext(vFirst.begin(), vFirst.end() - 1);
		for(size_t i = 0; i < alCount; ++i) vTriangles[vNext[apIndices[i]]++] = static_cast<uint32_t>(i / 3);

		std::vector<bool> vDone(alCount / 3, false);
		std::vector<size_t> vEntered(alVertexCount, 0);
		std::vector<uint16_t> vRing, vRecent;	// around the current vertex; all emitted, the last one on top
		size_t lMisses = 0, lUnseen = 0;	// first vertex that may still have triangles
		size_t lCenter = alVertexCount;
		for(;;)
		{
			if(lCenter == alVertexCount)
			{
				while(!vRecent.empty() && lCenter == alVertexCount)
				{
					if(vLeft[vRecent.back()]) lCenter = vRecent.back();
					vRecent.pop_back();
				}
				while(lCenter == alVertexCount && lUnseen < alVertexCount)
				{
					if(vLeft[lUnseen]) lCenter = lUnseen;
					++lUnseen;
				}
				if(lCenter == alVertexCount) return;
			}
			vRing.clear();
			for(uint32_t t = vFirst[lCenter]; t < vFirst[lCenter + 1]; ++t)
			{
				const size_t lTriangle = vTriangles[t];
				if(vDone[lTriangle]) continue;
				vDone[lTriangle] = true;
				for(size_t k = 0; k < 3; ++k)
				{
					const uint16_t v = apIndices[lTriangle * 3 + k];
					avOut.push_back(v);
					vRing.push_back(v);
					vRecent.push_back(v);
					--vLeft[v];
					if(vEntered[v] == 0 || lMisses - vEntered[v] >= alCacheSize) vEntered[v] = ++lMisses;
				}
			}
			size_t lBest = alVertexCount, lBestAge = 0;
			for(uint16_t v : vRing)
			{
				if(vLeft[v] == 0) continue;
				const size_t lAge = lMisses - vEntered[v];
				// Each triangle left brings at most two new vertices.
				const size_t lKey = lAge + 2 * vLeft[v] < alCacheSize ? lAge + 1 : 0;
				if(lBest == alVertexCount || lKey > lBestAge) { lBest = v; lBestAge = lKey; }
			}
			lCenter = lBest;
		}
	}
}

#endif // HPL_TRIANGLE_ORDER_H
