/*
 * Copyright © 2026 kvgpu contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#include "impl/KvGpuDevice.h"

#include "system/LowLevelSystem.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace hpl {

	namespace {

		class cCompareDevice : public iKvGpuDevice
		{
		public:
			explicit cCompareDevice(const std::vector<iKvGpuDevice*>& avDevices)
				: mvDevices(avDevices), mlFrame(1), mlDraw(0), mlTraceFirst(1), mlTraceLast(0), mbFound(false)
			{
				const char* pTrace = getenv("KVGPU_TRACE");
				if(pTrace) sscanf(pTrace, "%u %u", &mlTraceFirst, &mlTraceLast);
			}
			~cCompareDevice() { for(size_t i = 0; i < mvDevices.size(); ++i) delete mvDevices[i]; }
			const char* GetName() const override { return "compare"; }
			iKvGpuDevice* GetPart(size_t i) override { return i < mvDevices.size() ? mvDevices[i] : NULL; }
			bool Init(uint32_t w, uint32_t h) override
			{
				for(size_t i = 0; i < mvDevices.size(); ++i) if(!mvDevices[i]->Init(w, h)) return false;
				return true;
			}

			uint32_t CreateTexture(const cKvGpuTextureDesc& a, const cKvGpuTextureLevel* apLevels) override
			{
				std::vector<uint32_t> vIds;
				for(size_t i = 0; i < mvDevices.size(); ++i) vIds.push_back(mvDevices[i]->CreateTexture(a, apLevels));
				return Add(mvTextures, vIds);
			}
			void UpdateTexture(uint32_t alTexture, uint32_t alLevel, const cKvGpuRect& a, const void* apPixels, uint32_t alPitch) override
			{ for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->UpdateTexture(Texture(alTexture, i), alLevel, a, apPixels, alPitch); }
			void DestroyTexture(uint32_t alTexture) override
			{ for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->DestroyTexture(Texture(alTexture, i)); }
			uint32_t CreateMesh(const cKvGpuVertex* apVertices, uint32_t alVertices, const uint16_t* apIndices, uint32_t alIndices) override
			{
				std::vector<uint32_t> vIds;
				for(size_t i = 0; i < mvDevices.size(); ++i) vIds.push_back(mvDevices[i]->CreateMesh(apVertices, alVertices, apIndices, alIndices));
				return Add(mvMeshes, vIds);
			}
			void DestroyMesh(uint32_t alMesh) override
			{ for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->DestroyMesh(Id(mvMeshes, alMesh, i)); }

			void SetTarget(uint32_t alTexture) override
			{ for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->SetTarget(Texture(alTexture, i)); }
			void Clear(const cKvGpuRect& a, bool abColor, const float* apColor, bool abDepth, float afDepth) override
			{ for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->Clear(a, abColor, apColor, abDepth, afDepth); }
			void Draw(const cKvGpuDrawCall& a) override
			{
				for(size_t i = 0; i < mvDevices.size(); ++i)
				{
					cKvGpuDrawCall call = a;
					call.mlMesh = Id(mvMeshes, a.mlMesh, i);
					for(int t = 0; t < cKvGpuDrawCall::kMaxTextures; ++t) call.mvTextures[t] = Texture(a.mvTextures[t], i);
					mvDevices[i]->Draw(call);
				}
				if(mlFrame >= mlTraceFirst && mlFrame <= mlTraceLast) Trace(a);
				++mlDraw;
			}
			void CopyTarget(uint32_t alTexture, const cKvGpuRect& a, int x, int y, bool abPresented) override
			{ for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->CopyTarget(Texture(alTexture, i), a, x, y, abPresented); }
			bool ReadPresented(unsigned char* apRgba, const cKvGpuRect& a) override { return mvDevices[0]->ReadPresented(apRgba, a); }
			void Flush() override { for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->Flush(); }
			void Present() override
			{
				++mlFrame;
				mlDraw = 0;
				mbFound = false;
				for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->Present();
			}
			void WaitIdle() override { for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->WaitIdle(); }
			bool TakeCounters(cKvGpuCounters& a) override { return mvDevices[0]->TakeCounters(a); }

		private:
			// Id n stands for entry n - 1, 0 stays 0.
			typedef std::vector<std::vector<uint32_t>> tIds;
			static uint32_t Add(tIds& avIds, const std::vector<uint32_t>& avNew) { avIds.push_back(avNew); return static_cast<uint32_t>(avIds.size()); }
			static uint32_t Id(const tIds& avIds, uint32_t alId, size_t alDevice) { return alId == 0 || alId > avIds.size() ? 0 : avIds[alId - 1][alDevice]; }
			uint32_t Texture(uint32_t alId, size_t alDevice) const { return Id(mvTextures, alId, alDevice); }

			void Trace(const cKvGpuDrawCall& a)
			{
				const cKvGpuRect all(0, 0, 640, 360);
				if(mbFound) return;
				std::vector<std::vector<unsigned char> > vPixels(mvDevices.size(), std::vector<unsigned char>(all.w * all.h * 4));
				for(size_t i = 0; i < mvDevices.size(); ++i) if(!mvDevices[i]->ReadTarget(&vPixels[i][0], all)) return;
				size_t lDifferent = 0, lWhere = 0;
				for(size_t p = 0; p < vPixels[0].size(); p += 4)
				{
					int lDistance = 0;
					for(size_t i = 1; i < mvDevices.size(); ++i)
						for(size_t k = p; k < p + 3; ++k) lDistance = std::max(lDistance, abs(vPixels[i][k] - vPixels[0][k]));
					if(lDistance <= 8) continue;
					++lDifferent;
					if(lDifferent % 100 == 0) lWhere = p; // somewhere in the middle
				}
				if(lDifferent <= 200) return;
				mbFound = true;
				std::string sText;
				char vLine[256];
				for(size_t i = 0; i < mvDevices.size(); ++i)
				{
					const unsigned char* p = &vPixels[i][lWhere];
					snprintf(vLine, sizeof(vLine), " %s %u %u %u", mvDevices[i]->GetName(), p[0], p[1], p[2]);
					sText += vLine;
				}
				const cKvGpuPipelineState& s = a.mState;
				Log("[kvgpu] Frame %u, draw %u, %s: %zu pixels differ, one at %zu %zu:%s\n", mlFrame, mlDraw, KvGpuProgramName(a.mProgram), lDifferent,
					lWhere / 4 % all.w, lWhere / 4 / all.w, sText.c_str());
				Log("[kvgpu]   %u indices, test %d func %d write %d cull %d %d offset %d %g %g blend %d: %d %d\n", a.mlIndexCount, s.mbDepthTest, s.mDepthFunc,
					s.mbDepthWrite, s.mbCull, s.mCullMode, s.mbPolygonOffset, s.mfPolygonOffsetBias, s.mfPolygonOffsetSlope, s.mbBlend, s.mBlendSrcColor, s.mBlendDstColor);
				for(size_t i = 0; a.mpUniforms && i < a.mpUniforms->size(); ++i)
				{
					const cKvGpuUniform& u = (*a.mpUniforms)[i];
					sText = u.msName + ":";
					for(uint32_t k = 0; k < u.mlCount; ++k) { snprintf(vLine, sizeof(vLine), " %.9g", u.mvValue[k]); sText += vLine; }
					Log("[kvgpu]   %s\n", sText.c_str());
				}
				for(uint32_t i = 0; a.mpVertices && i < a.mlVertexCount && i < 8; ++i)
				{
					const cKvGpuVertex& v = a.mpVertices[i];
					sText = "vertex:";
					for(size_t k = 0; k < sizeof(v) / 4; ++k) { snprintf(vLine, sizeof(vLine), " %g", reinterpret_cast<const float*>(&v)[k]); sText += vLine; }
					Log("[kvgpu]   %s\n", sText.c_str());
				}
			}

			std::vector<iKvGpuDevice*> mvDevices;
			unsigned mlFrame, mlDraw, mlTraceFirst, mlTraceLast;
			bool mbFound;
			tIds mvTextures, mvMeshes;
		};
	}

	iKvGpuDevice* CreateKvGpuCompareDevice(const std::vector<iKvGpuDevice*>& avDevices) { return new cCompareDevice(avDevices); }
}
