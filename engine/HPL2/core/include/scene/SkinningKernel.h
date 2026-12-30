// SPDX-License-Identifier: GPL-3.0-or-later
// CPU skinning, split out of SubMeshEntity.cpp (Copyright 2009-2020 Frictional
// Games) so that it can be tested and measured alone. Changes: kvgpu, 2026.
#ifndef HPL_SKINNING_KERNEL_H
#define HPL_SKINNING_KERNEL_H

#include <cstring>

namespace hpl {

	// Raw view of one skinning job. Bone matrices are 16 floats each, row by row.
	struct cSkinningJob
	{
		const float *mpBindPos;
		const float *mpBindNormal;
		const float *mpBindTangent;
		const float *mpWeights;
		const unsigned char *mpBones;
		const float *mpBoneMatrices;

		float *mpSkinPos;
		float *mpSkinNormal;
		float *mpSkinTangent;

		int mlPositionStride;
		int mlVertexCount;
	};

	namespace skinning {

	static inline void AddRotated(float *apDest, const float *apMtx, const float *apSrc, float afWeight)
	{
		for(int i = 0; i < 3; ++i, apMtx += 4)
			apDest[i] += (apMtx[0] * apSrc[0] + apMtx[1] * apSrc[1] + apMtx[2] * apSrc[2]) * afWeight;
	}

	static inline void AddTransformed(float *apDest, const float *apMtx, const float *apSrc, float afWeight)
	{
		for(int i = 0; i < 3; ++i, apMtx += 4)
			apDest[i] += (apMtx[0] * apSrc[0] + apMtx[1] * apSrc[1] + apMtx[2] * apSrc[2] + apMtx[3]) * afWeight;
	}

	// The reference: transforms with every bone and adds the results.
	static inline void SkinRangeScalar(const cSkinningJob &aJob, int alBegin, int alEnd)
	{
		for(int vtx = alBegin; vtx < alEnd; ++vtx)
		{
			const float *pWeight = aJob.mpWeights + vtx * 4;
			if(*pWeight == 0) continue;

			const unsigned char *pBone = aJob.mpBones + vtx * 4;
			float vPos[3] = {0, 0, 0}, vNormal[3] = {0, 0, 0}, vTangent[3] = {0, 0, 0};
			for(int i = 0; i < 4 && pWeight[i] != 0; ++i)
			{
				const float *pMtx = aJob.mpBoneMatrices + pBone[i] * 16;
				AddTransformed(vPos, pMtx, aJob.mpBindPos + vtx * aJob.mlPositionStride, pWeight[i]);
				AddRotated(vNormal, pMtx, aJob.mpBindNormal + vtx * 3, pWeight[i]);
				AddRotated(vTangent, pMtx, aJob.mpBindTangent + vtx * 4, pWeight[i]);
			}
			std::memcpy(aJob.mpSkinPos + vtx * aJob.mlPositionStride, vPos, sizeof(vPos));
			std::memcpy(aJob.mpSkinNormal + vtx * 3, vNormal, sizeof(vNormal));
			std::memcpy(aJob.mpSkinTangent + vtx * 4, vTangent, sizeof(vTangent));
		}
	}

#if defined(__GNUC__) && (defined(__aarch64__) || defined(__x86_64__))
	#define HPL2_SKINNING_VECTOR_KERNEL 1

	// The compiler turns this type into NEON or SSE registers.
	typedef float tVec4 __attribute__((vector_size(16)));
	typedef int tIdx4 __attribute__((vector_size(16)));

	static inline tVec4 Load4(const float *apSrc)
	{
		tVec4 v;
		std::memcpy(&v, apSrc, sizeof(v));
		return v;
	}

	// Writes three floats: the fourth belongs to somebody else.
	static inline void Store3(float *apDest, tVec4 aV)
	{
		std::memcpy(apDest, &aV, 2 * sizeof(float));
		apDest[2] = aV[2];
	}

	#ifdef __clang__
		#define HPL2_SHUFFLE(a, b, i, j, k, l) __builtin_shufflevector(a, b, i, j, k, l)
	#else
		#define HPL2_SHUFFLE(a, b, i, j, k, l) __builtin_shuffle(a, b, (tIdx4){i, j, k, l})
	#endif

	// Blends the bone matrices of a vertex first and transforms once. That is
	// the same sum in another order, so results differ only by rounding.
	static inline void SkinRangeVector(const cSkinningJob &aJob, int alBegin, int alEnd)
	{
		for(int vtx = alBegin; vtx < alEnd; ++vtx)
		{
			const float *pWeight = aJob.mpWeights + vtx * 4;
			if(*pWeight == 0) continue;

			const unsigned char *pBone = aJob.mpBones + vtx * 4;
			const float *pMtx = aJob.mpBoneMatrices + pBone[0] * 16;
			tVec4 vRow0 = Load4(pMtx) * pWeight[0];
			tVec4 vRow1 = Load4(pMtx + 4) * pWeight[0];
			tVec4 vRow2 = Load4(pMtx + 8) * pWeight[0];
			for(int i = 1; i < 4 && pWeight[i] != 0; ++i)
			{
				pMtx = aJob.mpBoneMatrices + pBone[i] * 16;
				vRow0 += Load4(pMtx) * pWeight[i];
				vRow1 += Load4(pMtx + 4) * pWeight[i];
				vRow2 += Load4(pMtx + 8) * pWeight[i];
			}

			// Rows to columns; the fourth element of a column is not used.
			const tVec4 vLow = HPL2_SHUFFLE(vRow0, vRow1, 0, 4, 1, 5);
			const tVec4 vHigh = HPL2_SHUFFLE(vRow0, vRow1, 2, 6, 3, 7);
			const tVec4 vCol0 = HPL2_SHUFFLE(vLow, vRow2, 0, 1, 4, 4);
			const tVec4 vCol1 = HPL2_SHUFFLE(vLow, vRow2, 2, 3, 5, 5);
			const tVec4 vCol2 = HPL2_SHUFFLE(vHigh, vRow2, 0, 1, 6, 6);
			const tVec4 vCol3 = HPL2_SHUFFLE(vHigh, vRow2, 2, 3, 7, 7);

			const float *pPos = aJob.mpBindPos + vtx * aJob.mlPositionStride;
			const float *pNormal = aJob.mpBindNormal + vtx * 3;
			const float *pTangent = aJob.mpBindTangent + vtx * 4;
			Store3(aJob.mpSkinPos + vtx * aJob.mlPositionStride,
				vCol0 * pPos[0] + vCol1 * pPos[1] + vCol2 * pPos[2] + vCol3);
			Store3(aJob.mpSkinNormal + vtx * 3,
				vCol0 * pNormal[0] + vCol1 * pNormal[1] + vCol2 * pNormal[2]);
			Store3(aJob.mpSkinTangent + vtx * 4,
				vCol0 * pTangent[0] + vCol1 * pTangent[1] + vCol2 * pTangent[2]);
		}
	}

	#undef HPL2_SHUFFLE
#endif
	}

	static inline void SkinVerticesRange(const cSkinningJob &aJob, int alBegin, int alEnd)
	{
#ifdef HPL2_SKINNING_VECTOR_KERNEL
		skinning::SkinRangeVector(aJob, alBegin, alEnd);
#else
		skinning::SkinRangeScalar(aJob, alBegin, alEnd);
#endif
	}
}

#endif
