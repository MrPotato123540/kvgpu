// SPDX-License-Identifier: GPL-3.0-or-later
// Compares the vector skinning kernel with the scalar one and prints how long
// both take. Run it on the board to see what the kernel is worth there.

#include "scene/SkinningKernel.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace hpl;

namespace {
	float Random(float afLow, float afHigh)
	{
		return afLow + (afHigh - afLow) * float(std::rand()) / float(RAND_MAX);
	}

	template<class T> double BestMs(T aFunc)
	{
		double fBest = 1e9;
		for(int i = 0; i < 25; ++i)
		{
			const auto start = std::chrono::steady_clock::now();
			aFunc();
			fBest = std::min(fBest, std::chrono::duration<double, std::milli>(
				std::chrono::steady_clock::now() - start).count());
		}
		return fBest;
	}
}

int main()
{
	const int kBones = 40, kVertices = 6001;
	const float kUntouched = 12345.0f;
	int lErrors = 0;

	std::vector<float> vMatrices(kBones * 16);
	for(int b = 0; b < kBones; ++b)
	{
		// Rotation around a random axis, and a translation.
		float x = Random(-1, 1), y = Random(-1, 1), z = Random(0.1f, 1);
		const float l = std::sqrt(x * x + y * y + z * z), a = Random(-3, 3);
		x /= l; y /= l; z /= l;
		const float c = std::cos(a), s = std::sin(a), t = 1 - c;
		const float m[16] = {
			t * x * x + c, t * x * y - s * z, t * x * z + s * y, Random(-2, 2),
			t * x * y + s * z, t * y * y + c, t * y * z - s * x, Random(-2, 2),
			t * x * z - s * y, t * y * z + s * x, t * z * z + c, Random(-2, 2),
			0, 0, 0, 1};
		std::copy(m, m + 16, vMatrices.begin() + b * 16);
	}

	for(int lStride = 3; lStride <= 4; ++lStride)
	for(int lBonesPerVertex = 0; lBonesPerVertex <= 4; ++lBonesPerVertex)
	{
		std::vector<float> vPos(kVertices * lStride), vNormal(kVertices * 3), vTangent(kVertices * 4);
		std::vector<float> vWeights(kVertices * 4, 0.0f);
		std::vector<unsigned char> vBones(kVertices * 4);
		for(float &f : vPos) f = Random(-2, 2);
		for(float &f : vNormal) f = Random(-1, 1);
		for(float &f : vTangent) f = Random(-1, 1);
		for(int v = 0; v < kVertices; ++v)
		{
			const int lCount = lBonesPerVertex ? lBonesPerVertex : v % 5;
			float fSum = 0;
			for(int i = 0; i < lCount; ++i) fSum += vWeights[v * 4 + i] = Random(0.1f, 1);
			for(int i = 0; i < lCount; ++i) vWeights[v * 4 + i] /= fSum;
			for(int i = 0; i < 4; ++i) vBones[v * 4 + i] = (unsigned char)(std::rand() % kBones);
		}

		std::vector<float> vOut[2][3];
		double fMs[2] = {0, 0};
		for(int k = 0; k < 2; ++k)
		{
			// One vertex more than the job has, to notice writes past the end.
			vOut[k][0].assign((kVertices + 1) * lStride, kUntouched);
			vOut[k][1].assign((kVertices + 1) * 3, kUntouched);
			vOut[k][2].assign((kVertices + 1) * 4, kUntouched);
			const cSkinningJob job = {vPos.data(), vNormal.data(), vTangent.data(), vWeights.data(),
				vBones.data(), vMatrices.data(), vOut[k][0].data(), vOut[k][1].data(), vOut[k][2].data(),
				lStride, kVertices};
			fMs[k] = BestMs([&] {
				if(k) SkinVerticesRange(job, 0, kVertices);
				else skinning::SkinRangeScalar(job, 0, kVertices);
			});
		}

		float fMax = 0;
		for(int o = 0; o < 3; ++o)
		for(size_t i = 0; i < vOut[0][o].size(); ++i)
		{
			const float a = vOut[0][o][i], b = vOut[1][o][i];
			if((a == kUntouched) != (b == kUntouched)) ++lErrors;
			fMax = std::max(fMax, std::fabs(a - b));
		}
		if(!(fMax < 1e-5f)) ++lErrors;
		if(lStride == 4)
			std::printf("%d vertices, %s bones: scalar %.3f ms, vector %.3f ms, largest difference %g\n",
				kVertices, lBonesPerVertex ? std::to_string(lBonesPerVertex).c_str() : "0-4",
				fMs[0], fMs[1], fMax);
	}

	std::printf(lErrors ? "FAILED: %d errors\n" : "passed\n", lErrors);
	return lErrors != 0;
}
