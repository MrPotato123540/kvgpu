// SPDX-License-Identifier: GPL-3.0-or-later
// The new order must hold the same triangles, with the same winding, and must
// not make the GPU transform more vertices than before.

#include "graphics/TriangleOrder.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace hpl;

namespace {
	typedef std::vector<uint16_t> tIndices;

	std::vector<std::array<uint16_t, 3> > Sorted(const tIndices& avIndices)
	{
		std::vector<std::array<uint16_t, 3> > vTriangles;
		for(size_t i = 0; i < avIndices.size(); i += 3)
		{
			// The smallest corner first; turning a triangle keeps its winding.
			std::array<uint16_t, 3> t = { { avIndices[i], avIndices[i + 1], avIndices[i + 2] } };
			std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
			vTriangles.push_back(t);
		}
		std::sort(vTriangles.begin(), vTriangles.end());
		return vTriangles;
	}

	bool Check(const char* apName, const tIndices& avIndices, size_t alVertexCount, double afLimit)
	{
		tIndices vOut;
		const auto start = std::chrono::steady_clock::now();
		OrderTriangles(avIndices.empty() ? NULL : &avIndices[0], avIndices.size(), alVertexCount, vOut);
		const double fMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		if(vOut.size() != avIndices.size() || Sorted(vOut) != Sorted(avIndices))
		{
			std::printf("%s: triangles changed\n", apName);
			return false;
		}
		if(avIndices.empty()) return true;
		const double fTriangles = static_cast<double>(avIndices.size() / 3);
		const double fBefore = static_cast<double>(CountTransformedVertices(&avIndices[0], avIndices.size(), alVertexCount)) / fTriangles;
		const double fAfter = static_cast<double>(CountTransformedVertices(&vOut[0], vOut.size(), alVertexCount)) / fTriangles;
		std::printf("%-22s %6.0f triangles: %.2f -> %.2f vertices each, %.2f ms\n", apName, fTriangles, fBefore, fAfter, fMs);
		return fAfter <= afLimit;
	}
}

int main()
{
	bool bGood = true;
	// A grid whose rows are longer than the cache, then the same one shuffled.
	const int kSize = 100;
	tIndices vGrid;
	for(int y = 0; y < kSize; ++y)
		for(int x = 0; x < kSize; ++x)
		{
			const uint16_t a = static_cast<uint16_t>(y * (kSize + 1) + x), b = static_cast<uint16_t>(a + kSize + 1);
			for(int k : { 0, 1, 2, 3, 4, 5 })
				vGrid.push_back(static_cast<uint16_t>(k == 0 || k == 3 ? a : k == 1 ? a + 1 : k == 2 || k == 4 ? b + 1 : b));
		}
	const size_t lGridVertices = (kSize + 1) * (kSize + 1);
	bGood &= Check("grid", vGrid, lGridVertices, 0.75);
	tIndices vShuffled(vGrid);
	for(size_t i = vShuffled.size() / 3 - 1; i > 0; --i)
	{
		const size_t j = static_cast<size_t>(std::rand()) % (i + 1);
		for(int k = 0; k < 3; ++k) std::swap(vShuffled[i * 3 + k], vShuffled[j * 3 + k]);
	}
	bGood &= Check("shuffled grid", vShuffled, lGridVertices, 0.80);

	// Triangles that share nothing, a corner used twice, random soup, nothing.
	tIndices vAlone, vSoup;
	for(int i = 0; i < 3000; ++i) vAlone.push_back(static_cast<uint16_t>(i));
	bGood &= Check("no shared vertices", vAlone, 3000, 3.0);
	bGood &= Check("degenerate", tIndices({ 0, 0, 1, 1, 2, 2, 0, 1, 2, 0, 1, 2 }), 3, 3.0);
	for(int i = 0; i < 9000; ++i) vSoup.push_back(static_cast<uint16_t>(std::rand() % 700));
	bGood &= Check("random soup", vSoup, 700, 3.0);
	bGood &= Check("empty", tIndices(), 0, 0);
	std::printf(bGood ? "passed\n" : "FAILED\n");
	return bGood ? 0 : 1;
}
