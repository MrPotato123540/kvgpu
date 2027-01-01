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
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace hpl {

	namespace {

		// What is kept of every frame. "scene" is everything drawn into
		// render targets, "display" the scaled scene and the interface.
		enum eMetric
		{
			eMetric_Draws, eMetric_DisplayDraws, eMetric_Vertices, eMetric_TrianglesIn, eMetric_TrianglesDrawn, eMetric_SceneFragments,
			eMetric_SceneShaded, eMetric_SceneWritten, eMetric_SceneTexels, eMetric_DisplayFragments, eMetric_Overdraw, eMetric_ShadedOverdraw,
			eMetric_CommandWords, eMetric_Textures, eMetric_TextureBytes, eMetric_MeshBytes, eMetric_TransientVertices, eMetric_UploadBytes, eMetric_Count
		};
		const char* const kMetricNames[eMetric_Count] = { "scene_draws", "display_draws", "vertices", "triangles_in", "triangles_drawn", "scene_fragments",
			"scene_shaded", "scene_written", "scene_texels", "display_fragments", "overdraw", "shaded_overdraw",
			"command_words", "textures_used", "texture_bytes_used", "mesh_bytes_used", "transient_vertices", "upload_bytes" };
		const char* const kFormatNames[4] = { "rgba8", "bc1", "bc2", "bc3" };

		class cReportDevice : public iKvGpuDevice
		{
		public:
			cReportDevice(iKvGpuDevice* apDevice, const char* apPath) : mpDevice(apDevice), msPath(apPath), mlTarget(0), mlTargetPixels(0),
				mlTextureBytes(0), mlMeshBytes(0), mlPeakTextureBytes(0), mlPeakMeshBytes(0), mlFrames(0)
			{
				std::fill(mvFrame, mvFrame + eMetric_Count, 0.0);
				std::fill(mvPrograms, mvPrograms + eKvGpuProgram_Count, 0);
				for(auto& row : mvSizes) std::fill(row, row + kSizes, 0);
				std::fill(mvBlend, mvBlend + kBlends, 0);
			}
			~cReportDevice() { Write(); }
			const char* GetName() const override { return mpDevice->GetName(); }
			bool Init(uint32_t w, uint32_t h) override { return mpDevice->Init(w, h); }

			uint32_t CreateTexture(const cKvGpuTextureDesc& a, const cKvGpuTextureLevel* apLevels) override
			{
				const uint32_t lId = mpDevice->CreateTexture(a, apLevels);
				uint64_t lBytes = 0;
				for(uint32_t i = 0; i < a.mlLevels; ++i)
				{
					const uint64_t lBlocks = static_cast<uint64_t>((std::max(1u, a.mlWidth >> i) + 3) / 4) * ((std::max(1u, a.mlHeight >> i) + 3) / 4);
					lBytes += lBlocks * (a.mFormat == eKvGpuTextureFormat_RGBA8 ? 64 : a.mFormat == eKvGpuTextureFormat_BC1 ? 8 : 16);
				}
				lBytes *= a.mbCube ? 6 : a.mbRenderTarget ? 2 : 1;
				cTexture& texture = m_mapTextures[lId];
				texture.mDesc = a;
				texture.mlBytes = lBytes;
				mlTextureBytes += lBytes;
				mlPeakTextureBytes = std::max(mlPeakTextureBytes, mlTextureBytes);
				int lSize = 0;
				while(lSize < kSizes - 1 && (1u << lSize) < std::max(a.mlWidth, a.mlHeight)) ++lSize;
				if(!a.mbRenderTarget) ++mvSizes[a.mFormat][lSize];
				mvFrame[eMetric_UploadBytes] += static_cast<double>(lBytes);
				return lId;
			}
			void UpdateTexture(uint32_t alTexture, uint32_t alLevel, const cKvGpuRect& a, const void* apPixels, uint32_t alPitch) override
			{
				mvFrame[eMetric_UploadBytes] += static_cast<double>(a.w) * a.h * 4;
				mpDevice->UpdateTexture(alTexture, alLevel, a, apPixels, alPitch);
			}
			void DestroyTexture(uint32_t alTexture) override
			{
				auto it = m_mapTextures.find(alTexture);
				if(it != m_mapTextures.end()) { mlTextureBytes -= it->second.mlBytes; m_mapTextures.erase(it); }
				mpDevice->DestroyTexture(alTexture);
			}
			uint32_t CreateMesh(const cKvGpuVertex* apVertices, uint32_t alVertexCount, const uint16_t* apIndices, uint32_t alIndexCount) override
			{
				const uint32_t lId = mpDevice->CreateMesh(apVertices, alVertexCount, apIndices, alIndexCount);
				const uint64_t lBytes = alVertexCount * sizeof(cKvGpuVertex) + alIndexCount * 2;
				m_mapMeshes[lId] = lBytes;
				mlMeshBytes += lBytes;
				mlPeakMeshBytes = std::max(mlPeakMeshBytes, mlMeshBytes);
				mvFrame[eMetric_UploadBytes] += static_cast<double>(lBytes);
				return lId;
			}
			void DestroyMesh(uint32_t alMesh) override
			{
				auto it = m_mapMeshes.find(alMesh);
				if(it != m_mapMeshes.end()) { mlMeshBytes -= it->second; m_mapMeshes.erase(it); }
				mpDevice->DestroyMesh(alMesh);
			}

			void SetTarget(uint32_t alTexture) override
			{
				if(alTexture != mlTarget) Count();
				mlTarget = alTexture;
				mpDevice->SetTarget(alTexture);
			}
			void Clear(const cKvGpuRect& a, bool abColor, const float* apColor, bool abDepth, float afDepth) override
			{ mpDevice->Clear(a, abColor, apColor, abDepth, afDepth); }
			void Draw(const cKvGpuDrawCall& a) override
			{
				++mvFrame[mlTarget ? eMetric_Draws : eMetric_DisplayDraws];
				++mvPrograms[a.mProgram];
				const auto target = m_mapTextures.find(mlTarget);
				if(mlTarget && target != m_mapTextures.end()) mlTargetPixels = std::max(mlTargetPixels, static_cast<uint64_t>(target->second.mDesc.mlWidth) * target->second.mDesc.mlHeight);
				if(a.mState.mbBlend) ++mvBlend[static_cast<int>(a.mState.mBlendSrcColor) * kFactors + static_cast<int>(a.mState.mBlendDstColor)];
				for(int i = 0; i < cKvGpuDrawCall::kMaxTextures; ++i) if(a.mvTextures[i]) m_setTextures.insert(a.mvTextures[i]);
				if(a.mlMesh) m_setMeshes.insert(a.mlMesh);
				else mvFrame[eMetric_TransientVertices] += a.mlVertexCount;
				mpDevice->Draw(a);
			}
			void CopyTarget(uint32_t alTexture, const cKvGpuRect& a, int x, int y, bool abPresented) override { mpDevice->CopyTarget(alTexture, a, x, y, abPresented); }
			bool ReadPresented(unsigned char* apRgba, const cKvGpuRect& a) override { return mpDevice->ReadPresented(apRgba, a); }
			void Flush() override { mpDevice->Flush(); }
			void Present() override
			{
				mpDevice->Present();
				Count();
				if(mlTargetPixels)
				{
					mvFrame[eMetric_Overdraw] = mvFrame[eMetric_SceneFragments] / static_cast<double>(mlTargetPixels);
					mvFrame[eMetric_ShadedOverdraw] = mvFrame[eMetric_SceneShaded] / static_cast<double>(mlTargetPixels);
				}
				for(uint32_t t : m_setTextures) { const auto it = m_mapTextures.find(t); if(it != m_mapTextures.end()) { ++mvFrame[eMetric_Textures]; mvFrame[eMetric_TextureBytes] += static_cast<double>(it->second.mlBytes); } }
				for(uint32_t m : m_setMeshes) { const auto it = m_mapMeshes.find(m); if(it != m_mapMeshes.end()) mvFrame[eMetric_MeshBytes] += static_cast<double>(it->second); }
				m_setTextures.clear();
				m_setMeshes.clear();
				// Loading screens and menus say nothing about the 3D work.
				if(mvFrame[eMetric_Draws] > 0)
				{
					for(int i = 0; i < eMetric_Count; ++i) mvHistory[i].push_back(static_cast<float>(mvFrame[i]));
					if(++mlFrames % 50 == 0) Write();
				}
				std::fill(mvFrame, mvFrame + eMetric_Count, 0.0);
			}
			void WaitIdle() override { mpDevice->WaitIdle(); }
			bool GetTimes(cKvGpuTimes& a) override { return mpDevice->GetTimes(a); }

		private:
			struct cTexture { cKvGpuTextureDesc mDesc; uint64_t mlBytes; };

			void Count()
			{
				cKvGpuCounters c;
				if(!mpDevice->TakeCounters(c)) return;
				mvFrame[eMetric_Vertices] += static_cast<double>(c.mlVertices);
				mvFrame[eMetric_TrianglesIn] += static_cast<double>(c.mlTrianglesIn);
				mvFrame[eMetric_TrianglesDrawn] += static_cast<double>(c.mlTrianglesDrawn);
				mvFrame[eMetric_CommandWords] += static_cast<double>(c.mlCommandWords);
				if(mlTarget == 0) { mvFrame[eMetric_DisplayFragments] += static_cast<double>(c.mlFragments); return; }
				mvFrame[eMetric_SceneFragments] += static_cast<double>(c.mlFragments);
				mvFrame[eMetric_SceneShaded] += static_cast<double>(c.mlShaded);
				mvFrame[eMetric_SceneWritten] += static_cast<double>(c.mlWritten);
				mvFrame[eMetric_SceneTexels] += static_cast<double>(c.mlTexels);
			}

			// One number for each frame: the sum of two values, or one value alone.
			void WriteList(FILE* f, const char* apName, int alA, int alB, bool abLast)
			{
				fprintf(f, "\n    \"%s\": [", apName);
				for(size_t i = 0; i < mvHistory[alA].size(); ++i) fprintf(f, "%s%.0f", i ? "," : "", mvHistory[alA][i] + (alA == alB ? 0.0f : mvHistory[alB][i]));
				fprintf(f, "]%s", abLast ? "" : ",");
			}

			void Write()
			{
				FILE* f = fopen(msPath.c_str(), "w");
				if(f == NULL) { Error("[kvgpu] Cannot write the report.\n"); return; }
				fprintf(f, "{\n  \"report\": 1,\n  \"device\": \"%s\",\n  \"frames\": %llu,\n  \"scene_pixels\": %llu,\n  \"per_frame\": {", mpDevice->GetName(),
					static_cast<unsigned long long>(mlFrames), static_cast<unsigned long long>(mlTargetPixels));
				for(int i = 0; i < eMetric_Count; ++i)
				{
					std::vector<float> v = mvHistory[i];
					std::sort(v.begin(), v.end());
					double fSum = 0;
					for(float x : v) fSum += x;
					auto At = [&](double p) { return v.empty() ? 0.0 : static_cast<double>(v[static_cast<size_t>(p * static_cast<double>(v.size() - 1) + 0.5)]); };
					fprintf(f, "%s\n    \"%s\": { \"mean\": %.6g, \"p50\": %.6g, \"p95\": %.6g, \"p99\": %.6g, \"max\": %.6g }", i ? "," : "", kMetricNames[i],
						v.empty() ? 0.0 : fSum / static_cast<double>(v.size()), At(0.5), At(0.95), At(0.99), At(1));
				}
				fprintf(f, "\n  },\n  \"each_frame\": {");
				WriteList(f, "draws", eMetric_Draws, eMetric_DisplayDraws, false);
				WriteList(f, "triangles", eMetric_TrianglesIn, eMetric_TrianglesIn, false);
				WriteList(f, "pixels", eMetric_SceneWritten, eMetric_DisplayFragments, true);
				fprintf(f, "\n  },\n  \"draws_by_program\": {");
				for(int i = 0; i < eKvGpuProgram_Count; ++i) fprintf(f, "%s \"%s\": %llu", i ? "," : "", KvGpuProgramName(static_cast<eKvGpuProgram>(i)), static_cast<unsigned long long>(mvPrograms[i]));
				fprintf(f, " },\n  \"draws_by_blend_factors\": {");
				bool bFirst = true;
				for(int i = 0; i < kBlends; ++i)
				{
					if(mvBlend[i] == 0) continue;
					fprintf(f, "%s \"%d,%d\": %llu", bFirst ? "" : ",", i / kFactors, i % kFactors, static_cast<unsigned long long>(mvBlend[i]));
					bFirst = false;
				}
				fprintf(f, " },\n  \"textures_created_by_size\": {");
				for(int i = 0; i < 4; ++i)
				{
					fprintf(f, "%s\n    \"%s\": {", i ? "," : "", kFormatNames[i]);
					bFirst = true;
					for(int k = 0; k < kSizes; ++k)
					{
						if(mvSizes[i][k] == 0) continue;
						fprintf(f, "%s \"%d\": %llu", bFirst ? "" : ",", 1 << k, static_cast<unsigned long long>(mvSizes[i][k]));
						bFirst = false;
					}
					fprintf(f, " }");
				}
				fprintf(f, "\n  },\n  \"peak_texture_bytes\": %llu,\n  \"peak_mesh_bytes\": %llu\n}\n", static_cast<unsigned long long>(mlPeakTextureBytes), static_cast<unsigned long long>(mlPeakMeshBytes));
				fclose(f);
			}

			static const int kSizes = 14, kFactors = 16, kBlends = kFactors * kFactors;
			std::unique_ptr<iKvGpuDevice> mpDevice;
			std::string msPath;
			uint32_t mlTarget;
			uint64_t mlTargetPixels, mlTextureBytes, mlMeshBytes, mlPeakTextureBytes, mlPeakMeshBytes, mlFrames;
			double mvFrame[eMetric_Count];
			std::vector<float> mvHistory[eMetric_Count];
			uint64_t mvPrograms[eKvGpuProgram_Count], mvSizes[4][kSizes], mvBlend[kBlends];
			std::map<uint32_t, cTexture> m_mapTextures;
			std::map<uint32_t, uint64_t> m_mapMeshes;
			std::set<uint32_t> m_setTextures, m_setMeshes;
		};
	}

	iKvGpuDevice* CreateKvGpuReportDevice(iKvGpuDevice* apDevice, const char* apPath) { return new cReportDevice(apDevice, apPath); }
}
