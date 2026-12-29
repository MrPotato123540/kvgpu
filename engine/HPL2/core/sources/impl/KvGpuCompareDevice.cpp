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

#include <cstddef>
#include <vector>

namespace hpl {

	namespace {

		class cCompareDevice : public iKvGpuDevice
		{
		public:
			explicit cCompareDevice(const std::vector<iKvGpuDevice*>& avDevices) : mvDevices(avDevices) {}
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
			}
			void CopyTarget(uint32_t alTexture, const cKvGpuRect& a, int x, int y, bool abPresented) override
			{ for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->CopyTarget(Texture(alTexture, i), a, x, y, abPresented); }
			bool ReadPresented(unsigned char* apRgba, const cKvGpuRect& a) override { return mvDevices[0]->ReadPresented(apRgba, a); }
			void Present() override { for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->Present(); }
			void WaitIdle() override { for(size_t i = 0; i < mvDevices.size(); ++i) mvDevices[i]->WaitIdle(); }
			bool TakeCounters(cKvGpuCounters& a) override { return mvDevices[0]->TakeCounters(a); }

		private:
			// Id n stands for entry n - 1, 0 stays 0.
			typedef std::vector<std::vector<uint32_t>> tIds;
			static uint32_t Add(tIds& avIds, const std::vector<uint32_t>& avNew) { avIds.push_back(avNew); return static_cast<uint32_t>(avIds.size()); }
			static uint32_t Id(const tIds& avIds, uint32_t alId, size_t alDevice) { return alId == 0 || alId > avIds.size() ? 0 : avIds[alId - 1][alDevice]; }
			uint32_t Texture(uint32_t alId, size_t alDevice) const { return Id(mvTextures, alId, alDevice); }

			std::vector<iKvGpuDevice*> mvDevices;
			tIds mvTextures, mvMeshes;
		};
	}

	iKvGpuDevice* CreateKvGpuCompareDevice(const std::vector<iKvGpuDevice*>& avDevices) { return new cCompareDevice(avDevices); }
}
