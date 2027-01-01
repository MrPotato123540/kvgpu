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

#include "impl/VitaGxmNormalMatrixPolicy.h"
#include "system/LowLevelSystem.h"

#include "kvgpu.h"
#include "kvgpu_regs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

namespace hpl {

	namespace {

		// The named parameters of the engine's shader programs.
		class cUniforms
		{
		public:
			explicit cUniforms(const tKvGpuUniformVec* apUniforms) : mvValues()
			{
				if(apUniforms)
					for(const cKvGpuUniform& u : *apUniforms) mvValues[u.mPlace] = u.mvValue;
			}
			const float* Find(eKvGpuUniform aPlace) const { return mvValues[aPlace]; }
			float Get(eKvGpuUniform aPlace, float afDefault = 0.0f, int alIndex = 0) const
			{ return mvValues[aPlace] ? mvValues[aPlace][alIndex] : afDefault; }
			bool On(eKvGpuUniform aPlace) const { return Get(aPlace) > 0.5f; }
		private:
			const float* mvValues[eKvGpuUniform_Count + 1];
		};

		// The three falloff curves of the forward programs. The curve number
		// selects the bank of the RADIAL and SPOT tables.
		double Falloff(double afX, int alCurve)
		{
			static const double vStart[3] = { 0.0549019608, 0.7568627451, 0.9607843137 };
			static const double vEnd[3] = { 1.0039215686, 0.9921568627, 0.9921568627 };
			const double p = std::max(0.0, std::min(1.0, (afX - vStart[alCurve]) / (vEnd[alCurve] - vStart[alCurve])));
			return (alCurve == 2 ? 0.9882352941 : 1.0) * (1 - p + 0.5 * p * (1 - p) * (1 - 2 * p));
		}

		// The display transfer curve of the scene composite.
		double FastGamma(double afX, double afExponent)
		{
			const double e = std::max(0.5, std::min(4.0, afExponent));
			const double x2 = afX * afX;
			if(e <= 1) return std::sqrt(afX) + (afX - std::sqrt(afX)) * (e * 2 - 1);
			if(e <= 2) return afX + (x2 - afX) * (e - 1);
			if(e <= 3) return x2 + (x2 * afX - x2) * (e - 2);
			return x2 * afX + (x2 * x2 - x2 * afX) * (e - 3);
		}

		int BlendMode(const cKvGpuPipelineState& s)
		{
			if(!s.mbBlend) return KVGPU_BLEND_NONE;
			static const struct { eBlendFunc mSrc, mDst; int mlMode; } vModes[] = {
				{ eBlendFunc_One, eBlendFunc_Zero, KVGPU_BLEND_NONE },
				{ eBlendFunc_One, eBlendFunc_One, KVGPU_BLEND_ADD },
				{ eBlendFunc_Zero, eBlendFunc_SrcColor, KVGPU_BLEND_MUL },
				{ eBlendFunc_DestColor, eBlendFunc_Zero, KVGPU_BLEND_MUL },
				{ eBlendFunc_DestColor, eBlendFunc_SrcColor, KVGPU_BLEND_MULX2 },
				{ eBlendFunc_SrcAlpha, eBlendFunc_OneMinusSrcAlpha, KVGPU_BLEND_ALPHA },
				{ eBlendFunc_One, eBlendFunc_OneMinusSrcAlpha, KVGPU_BLEND_PREMUL } };
			for(size_t i = 0; i < sizeof(vModes) / sizeof(vModes[0]); ++i)
				if(vModes[i].mSrc == s.mBlendSrcColor && vModes[i].mDst == s.mBlendDstColor) return vModes[i].mlMode;
			static std::map<int, bool> mapReported;
			bool& bReported = mapReported[s.mBlendSrcColor * 16 + s.mBlendDstColor];
			if(!bReported) Warning("[kvgpu] Unsupported blend factors %d, %d; drawing without blending.\n", s.mBlendSrcColor, s.mBlendDstColor);
			bReported = true;
			return KVGPU_BLEND_NONE;
		}

		int CompareMode(eDepthTestFunc aFunc)
		{
			switch(aFunc)
			{
			case eDepthTestFunc_Never: return KVGPU_COMPARE_NEVER;
			case eDepthTestFunc_Less: return KVGPU_COMPARE_LESS;
			case eDepthTestFunc_LessOrEqual: return KVGPU_COMPARE_LEQUAL;
			case eDepthTestFunc_Greater: return KVGPU_COMPARE_GREATER;
			case eDepthTestFunc_GreaterOrEqual: return KVGPU_COMPARE_GEQUAL;
			case eDepthTestFunc_Equal: return KVGPU_COMPARE_EQUAL;
			case eDepthTestFunc_NotEqual: return KVGPU_COMPARE_NOTEQUAL;
			default: return KVGPU_COMPARE_ALWAYS;
			}
		}

		kvgpu::Rect ToRect(const cKvGpuRect& a)
		{
			kvgpu::Rect r;
			r.x = a.x; r.y = a.y; r.w = a.w; r.h = a.h;
			return r;
		}

		class cLibraryDevice : public iKvGpuDevice
		{
		public:
			explicit cLibraryDevice(std::unique_ptr<kvgpu::Backend> apBackend, const char* apName)
				: mpBackend(std::move(apBackend)), msName(apName), mlNextId(1), mlTarget(0), mlNextFogBank(0), mlNextRadialBank(1), mfGammaExponent(1), mbGammaFast(false)
			{
				for(int i = 0; i < 4; ++i) { mvFogBanks[i][0] = mvFogBanks[i][1] = -1; mvRadialBanks[i] = -1; }
			}
			~cLibraryDevice()
			{
				if(!mpContext) return;
				for(auto& t : m_mapTextures) mpContext->destroy_texture(t.second);
				for(auto& m : m_mapMeshes) mpContext->destroy_buffer(m.second.mBuffer);
			}
			const char* GetName() const override { return msName.c_str(); }

			bool Init(uint32_t alWidth, uint32_t alHeight) override
			{
				mpContext.reset(new kvgpu::Context(*mpBackend, static_cast<int>(alWidth), static_cast<int>(alHeight)));
				for(int i = 0; i < 3; ++i) mvFalloffTables[i] = kvgpu::make_table([i](double x) { return Falloff(x, i); });
				if(mpContext->displayed().cpu == NULL) return false;
				OpenScreen();
				return true;
			}

			uint32_t CreateTexture(const cKvGpuTextureDesc& aDesc, const cKvGpuTextureLevel* apLevels) override
			{
				static const int vFormats[4] = { KVGPU_FORMAT_RGBA8, KVGPU_FORMAT_BC1, KVGPU_FORMAT_BC2, KVGPU_FORMAT_BC3 };
				kvgpu::TextureDesc desc;
				desc.format = vFormats[aDesc.mFormat];
				desc.width = static_cast<int>(aDesc.mlWidth);
				desc.height = static_cast<int>(aDesc.mlHeight);
				desc.levels = static_cast<int>(aDesc.mlLevels);
				desc.cube = aDesc.mbCube;
				std::vector<const void*> vLevels;
				for(uint32_t i = 0; apLevels && i < aDesc.mlLevels * (aDesc.mbCube ? 6 : 1); ++i) vLevels.push_back(apLevels[i].mpData);
				kvgpu::Texture* pTexture = mpContext->create_texture(desc, apLevels ? &vLevels[0] : NULL, aDesc.mbRenderTarget);
				if(pTexture == NULL) { Error("[kvgpu] Out of GPU memory for a %dx%d texture.\n", desc.width, desc.height); return 0; }
				m_mapTextures[mlNextId] = pTexture;
				return mlNextId++;
			}
			void UpdateTexture(uint32_t alTexture, uint32_t alLevel, const cKvGpuRect& aRect, const void* apPixels, uint32_t alPitch) override
			{
				if(kvgpu::Texture* p = Texture(alTexture)) mpContext->update_texture(p, static_cast<int>(alLevel), ToRect(aRect), apPixels, static_cast<int>(alPitch));
			}
			void DestroyTexture(uint32_t alTexture) override
			{
				if(kvgpu::Texture* p = Texture(alTexture)) mpContext->destroy_texture(p);
				m_mapTextures.erase(alTexture);
			}

			uint32_t CreateMesh(const cKvGpuVertex* apVertices, uint32_t alVertexCount, const uint16_t* apIndices, uint32_t alIndexCount) override
			{
				cMesh mesh;
				mesh.mlIndexOffset = (alVertexCount * sizeof(cKvGpuVertex) + 63) / 64 * 64;
				mesh.mlVertexCount = alVertexCount;
				mesh.mBuffer = mpContext->create_buffer(NULL, mesh.mlIndexOffset + alIndexCount * 2);
				if(mesh.mBuffer.cpu == NULL) { Error("[kvgpu] Out of GPU memory for a mesh.\n"); return 0; }
				memcpy(mesh.mBuffer.cpu, apVertices, alVertexCount * sizeof(cKvGpuVertex));
				memcpy(mesh.mBuffer.cpu + mesh.mlIndexOffset, apIndices, alIndexCount * 2);
				m_mapMeshes[mlNextId] = mesh;
				return mlNextId++;
			}
			void DestroyMesh(uint32_t alMesh) override
			{
				auto it = m_mapMeshes.find(alMesh);
				if(it == m_mapMeshes.end()) return;
				mpContext->destroy_buffer(it->second.mBuffer);
				m_mapMeshes.erase(it);
			}

			void SetTarget(uint32_t alTexture) override
			{
				mlTarget = alTexture;
				mpContext->set_target(Texture(alTexture));
			}
			void Clear(const cKvGpuRect& aRect, bool abColor, const float* apColor, bool abDepth, float afDepth) override
			{ mpContext->clear(ToRect(aRect), abColor ? apColor : NULL, abDepth, afDepth); }

			void Draw(const cKvGpuDrawCall& aCall) override;

			void CopyTarget(uint32_t alTexture, const cKvGpuRect& aSource, int alDestX, int alDestY, bool abPresented) override
			{
				kvgpu::Texture* pTexture = Texture(alTexture);
				if(pTexture == NULL || aSource.w <= 0 || aSource.h <= 0) return;
				std::vector<unsigned char> vPixels(static_cast<size_t>(aSource.w) * aSource.h * 4);
				if(abPresented || mlTarget == 0) ReadPresented(&vPixels[0], aSource);
				else mpContext->read_texture(Texture(mlTarget), ToRect(aSource), &vPixels[0], aSource.w * 4);
				kvgpu::Rect dest;
				dest.x = alDestX; dest.y = alDestY; dest.w = aSource.w; dest.h = aSource.h;
				mpContext->update_texture(pTexture, 0, dest, &vPixels[0], aSource.w * 4);
			}
			bool ReadPresented(unsigned char* apRgba, const cKvGpuRect& a) override
			{
				if(a.x < 0 || a.y < 0 || a.x + a.w > mpContext->width() || a.y + a.h > mpContext->height()) return false;
				const uint8_t* pPixels = mpContext->displayed_pixels();
				for(int y = 0; y < a.h; ++y)
					memcpy(apRgba + static_cast<size_t>(y) * a.w * 4, pPixels +
						static_cast<size_t>(a.y + y) * mpContext->display_stride() + a.x * 4, static_cast<size_t>(a.w) * 4);
				return true;
			}
			bool ReadTarget(unsigned char* apRgba, const cKvGpuRect& a) override
			{
				kvgpu::Texture* pTexture = Texture(mlTarget);
				if(pTexture == NULL || a.x + a.w > pTexture->desc.width || a.y + a.h > pTexture->desc.height) return false;
				mpContext->read_texture(pTexture, ToRect(a), apRgba, a.w * 4);
				return true;
			}
			void Flush() override { mpContext->flush(); }
			void Present() override
			{
				if(!mpContext->present()) Error("[kvgpu] %s\n", mpBackend->error().c_str());
			}
			void WaitIdle() override { mpContext->flush(); mpContext->wait_idle(); }
			bool TakeCounters(cKvGpuCounters& a) override
			{
				WaitIdle();
				// Differences: GetTimes() needs counters that nobody clears.
				uint32_t vNow[kvgpu::kCounters] = {};
				mpBackend->read_counters(vNow);
				auto Since = [&](uint32_t alRegister) -> uint64_t
				{
					const uint32_t i = (alRegister - KVGPU_REG_PERF_CYCLES) / 4;
					return static_cast<uint32_t>(vNow[i] - mvCounted[i]);
				};
				a.mlVertices = Since(KVGPU_REG_PERF_VERTICES);
				a.mlTrianglesIn = Since(KVGPU_REG_PERF_TRI_IN);
				a.mlTrianglesDrawn = Since(KVGPU_REG_PERF_TRI_SETUP);
				a.mlFragments = Since(KVGPU_REG_PERF_FRAGMENTS);
				a.mlShaded = Since(KVGPU_REG_PERF_SHADED);
				a.mlWritten = Since(KVGPU_REG_PERF_WRITTEN);
				a.mlTexels = Since(KVGPU_REG_PERF_TEXELS);
				a.mlCommandWords = mpContext->statistics().commands - mlCommandsCounted;
				mlCommandsCounted = mpContext->statistics().commands;
				std::copy(vNow, vNow + kvgpu::kCounters, mvCounted);
				return true;
			}
			bool GetTimes(cKvGpuTimes& a) override
			{
				static_assert(cKvGpuTimes::kCounters == kvgpu::kCounters, "counters of engine and library");
				a.mlGpuWait = mpContext->statistics().gpu_wait_us;
				a.mlScreenWait = mpContext->statistics().screen_wait_us;
				mpBackend->read_counters(a.mvCounters);
				return true;
			}

		private:
			// On the board the display controller reads the pictures straight
			// from the GPU's memory. KVGPU_SCREEN=0: draw without a monitor.
			void OpenScreen()
			{
			#ifdef __linux__
				const char* pSetting = getenv("KVGPU_SCREEN");
				if(msName != "drm" || (pSetting && strcmp(pSetting, "0") == 0)) return;
				std::string sError;
				std::unique_ptr<kvgpu::Screen> pScreen = kvgpu::Screen::open(mpContext->width(), mpContext->height(), sError);
				if(!pScreen) { Warning("[kvgpu] No picture on a monitor: %s\n", sError.c_str()); return; }
				const std::string sName = pScreen->name();
				const double fRate = pScreen->refresh_mhz() / 1000.0;
				if(mpContext->set_screen(std::move(pScreen))) Log("[kvgpu] Monitor on %s, %.2f Hz\n", sName.c_str(), fRate);
				else Warning("[kvgpu] The monitor on %s can't show the GPU's memory\n", sName.c_str());
			#endif
			}

			struct cMesh { kvgpu::Buffer mBuffer; size_t mlIndexOffset; uint32_t mlVertexCount; };
			kvgpu::Texture* Texture(uint32_t alId) const
			{
				auto it = m_mapTextures.find(alId);
				return it == m_mapTextures.end() ? NULL : it->second;
			}
			void SetFog(kvgpu::Draw& aDraw, const cUniforms& aUniforms, const float* apModelView);
			void SetGamma(kvgpu::Draw& aDraw, double afExponent, bool abFast);
			int SetRadialTable(int alMode, int alPower);

			std::unique_ptr<kvgpu::Backend> mpBackend;
			std::unique_ptr<kvgpu::Context> mpContext;
			std::string msName;
			std::map<uint32_t, kvgpu::Texture*> m_mapTextures;
			std::map<uint32_t, cMesh> m_mapMeshes;
			uint32_t mlNextId, mlTarget;
			uint64_t mlCommandsCounted = 0;
			uint32_t mvCounted[kvgpu::kCounters] = {};
			kvgpu::Table mvFalloffTables[3];
			std::map<int, kvgpu::Table> m_mapPowerTables;	// falloff curves raised to a power
			int mvRadialBanks[4];	// mode + 3 * power of each loaded curve
			int mlNextRadialBank;
			float mvFogBanks[4][2];	// exponent and opacity of each loaded curve
			kvgpu::Table mvFogTables[4];
			int mlNextFogBank;
			kvgpu::Table mGammaTable;
			double mfGammaExponent;
			bool mbGammaFast;
		};

		void cLibraryDevice::SetFog(kvgpu::Draw& aDraw, const cUniforms& aUniforms, const float* apModelView)
		{
			aDraw.fog = aUniforms.On(eKvGpuUniform_FogEnabled);
			if(!aDraw.fog) return;
			const float fStart = aUniforms.Get(eKvGpuUniform_FogStartLength, 0, 0);
			const float fInverseLength = 1.0f / std::max(aUniforms.Get(eKvGpuUniform_FogStartLength, 1, 1), 0.0001f);
			for(int i = 0; i < 4; ++i) aDraw.fog_row[i] = -apModelView[8 + i] * fInverseLength;
			aDraw.fog_row[3] -= fStart * fInverseLength;
			for(int i = 0; i < 3; ++i) aDraw.fog_color[i] = aUniforms.Get(eKvGpuUniform_FogColor, 0, i);

			const float fExponent = std::max(aUniforms.Get(eKvGpuUniform_FogFalloff, 1), 0.0001f), fOpacity = aUniforms.Get(eKvGpuUniform_FogColor, 1, 3);
			int lBank = -1;
			for(int i = 0; i < 4; ++i) if(mvFogBanks[i][0] == fExponent && mvFogBanks[i][1] == fOpacity) lBank = i;
			if(lBank < 0)
			{
				lBank = mlNextFogBank;
				mlNextFogBank = (mlNextFogBank + 1) % 4;
				mvFogBanks[lBank][0] = fExponent;
				mvFogBanks[lBank][1] = fOpacity;
				mvFogTables[lBank] = kvgpu::make_table([fExponent, fOpacity](double x) { return std::pow(x, static_cast<double>(fExponent)) * fOpacity; });
			}
			aDraw.fog_bank = lBank;
			mpContext->set_table(KVGPU_LUT_FOG, lBank, mvFogTables[lBank]);
		}

		// Loads a falloff curve, raised to alPower / 8 unless alPower is 0.
		// Returns its bank. The plain curves have fixed banks.
		int cLibraryDevice::SetRadialTable(int alMode, int alPower)
		{
			const int lKey = alMode + 3 * alPower;
			int lBank = alMode;
			if(alPower > 0)
			{
				lBank = 0;
				for(int i = 1; i < 4; ++i) if(mvRadialBanks[i] == lKey) lBank = i;
				if(lBank == 0)
				{
					lBank = mlNextRadialBank;
					mlNextRadialBank = mlNextRadialBank % 3 + 1;
				}
				if(m_mapPowerTables.find(lKey) == m_mapPowerTables.end())
					m_mapPowerTables[lKey] = kvgpu::make_table([alMode, alPower](double x) { return std::pow(Falloff(x, alMode), alPower / 8.0); });
			}
			mvRadialBanks[lBank] = lKey;
			mpContext->set_table(KVGPU_LUT_RADIAL, lBank, alPower > 0 ? m_mapPowerTables[lKey] : mvFalloffTables[alMode]);
			return lBank;
		}

		void cLibraryDevice::SetGamma(kvgpu::Draw& aDraw, double afExponent, bool abFast)
		{
			aDraw.gamma = std::fabs(afExponent - 1) > 0.0001;
			if(!aDraw.gamma) return;
			if(mGammaTable.words.empty() || mfGammaExponent != afExponent || mbGammaFast != abFast)
			{
				mfGammaExponent = afExponent;
				mbGammaFast = abFast;
				mGammaTable = kvgpu::make_table([afExponent, abFast](double x) { return abFast ? FastGamma(x, afExponent) : std::pow(x, afExponent); });
			}
			mpContext->set_table(KVGPU_LUT_GAMMA, 0, mGammaTable);
		}

		void cLibraryDevice::Draw(const cKvGpuDrawCall& aCall)
		{
			const cUniforms uniforms(aCall.mpUniforms);
			const cKvGpuPipelineState& state = aCall.mState;
			kvgpu::Draw d;

			for(int i = 0; i < 4; ++i)
				for(int j = 0; j < 4; ++j)
				{
					double v = 0;
					for(int k = 0; k < 4; ++k) v += static_cast<double>(aCall.mvProjection[i * 4 + k]) * aCall.mvModelView[k * 4 + j];
					d.clip[i * 4 + j] = static_cast<float>(v);
				}
			d.viewport = ToRect(state.mViewport);
			d.scissor = ToRect(state.mScissor);
			d.cull = !state.mbCull ? KVGPU_CULL_NONE : state.mCullMode == eCullMode_Clockwise ? KVGPU_CULL_CW : KVGPU_CULL_CCW;
			d.compare = CompareMode(state.mDepthFunc);
			d.depth_test = state.mbDepthTest;
			d.depth_write = state.mbDepthWrite;
			d.blend = BlendMode(state);
			d.color_mask = 0;
			for(int i = 0; i < 4; ++i) d.color_mask |= state.mvColorWrite[i] ? 1u << i : 0u;
			d.offset = state.mbPolygonOffset;
			d.offset_units = state.mfPolygonOffsetBias / 16777216.0f;
			d.offset_slope = state.mfPolygonOffsetSlope;

			auto SetTexture = [&](int alUnit, int alSource) {
				d.texture[alUnit] = Texture(aCall.mvTextures[alSource]);
				const cKvGpuSampler& s = aCall.mvSamplers[alSource];
				d.sampler[alUnit].clamp_u = s.mbClampS; d.sampler[alUnit].clamp_v = s.mbClampT;
				d.sampler[alUnit].nearest = s.mbNearest; d.sampler[alUnit].mipmaps = s.mbMipMaps;
			};
			auto SetCoverage = [&]() {
				d.coverage = uniforms.Get(eKvGpuUniform_Coverage, 1);
				d.dither = d.coverage < 0.999f;
			};

			switch(aCall.mProgram)
			{
			case eKvGpuProgram_Solid:
			case eKvGpuProgram_LitDecal:
			{
				d.mode = KVGPU_MODE_LIT;
				if(uniforms.On(eKvGpuUniform_HasDiffuse)) SetTexture(0, 0);
				const float fAux = uniforms.Get(eKvGpuUniform_AuxMode);
				if(fAux > 0.5f) SetTexture(1, 3);
				d.kill_tex1 = fAux > 0.5f && fAux < 1.5f;
				d.emission_on = fAux > 1.5f;
				d.emission = uniforms.Get(eKvGpuUniform_IlluminationAmount);
				d.kill_alpha = aCall.mProgram == eKvGpuProgram_LitDecal;
				SetCoverage();
				if(const float* p = uniforms.Find(eKvGpuUniform_UvMatrix)) memcpy(d.uv, p, sizeof(d.uv));
				SetFog(d, uniforms, aCall.mvModelView);
				SetGamma(d, uniforms.Get(eKvGpuUniform_InverseGamma, 1), false);
				if(uniforms.On(eKvGpuUniform_EmissionOnly))
				{
					d.opaque = true;
					for(int i = 0; i < 3; ++i) d.fog_color[i] = 0;
					break;
				}
				for(int i = 0; i < 3; ++i) d.ambient[i] = uniforms.Get(eKvGpuUniform_BoxAmbient, 0, i);
				if(!uniforms.On(eKvGpuUniform_ActiveLightCount)) break;
				d.light_on = true;
				const float fInverseRadius = uniforms.Get(eKvGpuUniform_LightPositionRadius0, 1, 3);
				for(int i = 0; i < 3; ++i)
				{
					for(int j = 0; j < 4; ++j) d.light[i * 4 + j] = aCall.mvModelView[i * 4 + j] * fInverseRadius;
					d.light[i * 4 + 3] -= uniforms.Get(eKvGpuUniform_LightPositionRadius0, 0, i) * fInverseRadius;
					d.light_color[i] = uniforms.Get(eKvGpuUniform_LightColor0, 0, i);
				}
				cMatrixf modelView, normal;
				memcpy(modelView.v, aCall.mvModelView, sizeof(aCall.mvModelView));
				(void)VitaGxmBuildAffineNormalMatrix(modelView, normal);
				for(int i = 0; i < 3; ++i) for(int j = 0; j < 3; ++j) d.normal[i * 3 + j] = normal.m[i][j];
				const int lCurves = static_cast<int>(uniforms.Get(eKvGpuUniform_LightFalloffModes) + 0.5f);
				d.radial_bank = SetRadialTable(lCurves % 3, lCurves / 9);
				d.spot_bank = lCurves / 3 % 3;
				d.spot_cos = uniforms.Get(eKvGpuUniform_LightDirectionCone0, -1, 3);
				d.spot = d.spot_cos >= 0;
				if(!d.spot) break;
				mpContext->set_table(KVGPU_LUT_SPOT, d.spot_bank, mvFalloffTables[d.spot_bank]);
				float fLength = 0;
				for(int i = 0; i < 3; ++i) { d.spot_axis[i] = uniforms.Get(eKvGpuUniform_LightDirectionCone0, 0, i); fLength += d.spot_axis[i] * d.spot_axis[i]; }
				for(int i = 0; i < 3; ++i) d.spot_axis[i] /= std::max(std::sqrt(fLength), 1e-6f);
				break;
			}
			case eKvGpuProgram_Translucent:
			{
				static const int vMix[6] = { KVGPU_MIX_SCALE, KVGPU_MIX_SCALE, KVGPU_MIX_TO_ONE, KVGPU_MIX_TO_HALF, KVGPU_MIX_ALPHA_ONLY, KVGPU_MIX_SCALE_ALL };
				d.mode = KVGPU_MODE_BLEND;
				if(uniforms.On(eKvGpuUniform_HasDiffuse)) SetTexture(0, 0);
				d.mix = vMix[std::max(0, std::min(5, static_cast<int>(uniforms.Get(eKvGpuUniform_BlendMode) + 0.5f)))];
				d.opacity = uniforms.Get(eKvGpuUniform_Alpha, 1);
				SetCoverage();
				SetFog(d, uniforms, aCall.mvModelView);
				SetGamma(d, uniforms.Get(eKvGpuUniform_InverseGamma, 1), false);
				break;
			}
			case eKvGpuProgram_SkyBox:
				d.mode = KVGPU_MODE_SKY;
				SetTexture(0, 0);
				if(d.texture[0] == NULL || !d.texture[0]->desc.cube) return;
				d.vertex_color = false;
				for(int i = 0; i < 4; ++i) d.color[i] = uniforms.Get(eKvGpuUniform_SkyBoxColor, 1, i);
				SetGamma(d, uniforms.Get(eKvGpuUniform_InverseGamma, 1), false);
				break;
			case eKvGpuProgram_SceneComposite:
			case eKvGpuProgram_SceneEffectsComposite:
			case eKvGpuProgram_ImageTrailAccum:
			{
				d.mode = KVGPU_MODE_COPY;
				d.vertex_color = false;
				SetTexture(0, 0);
				if(d.texture[0] == NULL) return;
				kvgpu::EffectParameters effects;
				effects.time = uniforms.Get(eKvGpuUniform_DistortionTimeBlend, 0, 0);
				effects.blend = uniforms.Get(eKvGpuUniform_DistortionTimeBlend, 0, 1);
				effects.wave = uniforms.Get(eKvGpuUniform_DistortionAlpha, 0, 0);
				effects.zoom = uniforms.Get(eKvGpuUniform_DistortionAlpha, 0, 1);
				effects.blur_size = uniforms.Get(eKvGpuUniform_RadialBlur, 0, 0);
				effects.blur_start = uniforms.Get(eKvGpuUniform_RadialBlur, 0, 1);
				effects.sepia = uniforms.Get(eKvGpuUniform_SepiaAmount);
				bool bGammaDone = false;
				if(aCall.mProgram != eKvGpuProgram_SceneComposite && effects.any())
				{
					if(effects.wave > 0.0001f || effects.zoom > 0.0001f)
					{
						for(int i = 0; i < 2; ++i) effects.amplitude[i] = mpContext->image(Texture(aCall.mvTextures[1 + i]));
						effects.zoom_map = mpContext->image(Texture(aCall.mvTextures[3]));
					}
					if(effects.sepia > 0.0001f) effects.sepia_map = mpContext->image(Texture(aCall.mvTextures[4]));
					if(aCall.mProgram == eKvGpuProgram_SceneEffectsComposite)
					{
						const double fExponent = uniforms.Get(eKvGpuUniform_InverseGamma, 1);
						effects.curve = [fExponent](double x) { return FastGamma(x, fExponent); };
					}
					d.texture[0] = mpContext->apply_effects(d.texture[0], effects, bGammaDone);
				}
				d.covers_target = !state.mbBlend && d.viewport.x == 0 && d.viewport.y == 0 && d.viewport.w == mpContext->width() &&
					d.viewport.h == mpContext->height() && d.scissor.w == d.viewport.w && d.scissor.h == d.viewport.h;
				if(aCall.mProgram == eKvGpuProgram_ImageTrailAccum) d.color[3] = uniforms.Get(eKvGpuUniform_SourceAlpha, 1);
				else if(!bGammaDone) SetGamma(d, uniforms.Get(eKvGpuUniform_InverseGamma, 1), true);
				break;
			}
			default:
				d.mode = KVGPU_MODE_COPY;
				if(aCall.mProgram == eKvGpuProgram_GuiTexture) SetTexture(0, 0);
				break;
			}

			d.index_count = aCall.mlIndexCount;
			if(aCall.mlMesh != 0)
			{
				const auto it = m_mapMeshes.find(aCall.mlMesh);
				if(it == m_mapMeshes.end()) return;
				d.vertices = it->second.mBuffer.gpu;
				d.indices = it->second.mBuffer.gpu + it->second.mlIndexOffset + aCall.mlFirstIndex * 2;
				d.vertex_count = it->second.mlVertexCount;
			}
			else
			{
				d.vertices = mpContext->stream(aCall.mpVertices, aCall.mlVertexCount * sizeof(cKvGpuVertex));
				d.indices = mpContext->stream(aCall.mpIndices, aCall.mlIndexCount * 2);
				d.vertex_count = aCall.mlVertexCount;
			}
			mpContext->draw(d);
		}
	}

	namespace {
		iKvGpuDevice* CreatePlainDevice(const std::string& asName)
		{
			if(asName == "null") return CreateKvGpuNullDevice();
#if defined(HPL2_KVGPU_GL_REFERENCE)
			if(asName == "gl") return CreateKvGpuGlReferenceDevice();
#endif
			// Only the models use the size, the board has its own memory.
			std::unique_ptr<kvgpu::Backend> pBackend = kvgpu::create_backend(asName, size_t(1) << 30);
			return pBackend ? new cLibraryDevice(std::move(pBackend), asName.c_str()) : NULL;
		}

		iKvGpuDevice* CreateDevices(const std::string& asNames)
		{
			if(asNames.find('+') == std::string::npos) return CreatePlainDevice(asNames);
			std::vector<iKvGpuDevice*> vDevices;
			for(size_t lStart = 0; ;)
			{
				const size_t lEnd = asNames.find('+', lStart);
				iKvGpuDevice* pDevice = CreatePlainDevice(asNames.substr(lStart, lEnd - lStart));
				if(pDevice == NULL)
				{
					for(size_t i = 0; i < vDevices.size(); ++i) delete vDevices[i];
					return NULL;
				}
				vDevices.push_back(pDevice);
				if(lEnd == std::string::npos) return CreateKvGpuCompareDevice(vDevices);
				lStart = lEnd + 1;
			}
		}
	}

	iKvGpuDevice* CreateKvGpuDevice(const char* apName)
	{
		const std::string sName = apName && *apName ? apName : "null";
		iKvGpuDevice* pDevice = CreateDevices(sName);
		if(pDevice == NULL)
		{
			Error("[kvgpu] Device '%s' is not available in this build.\n", sName.c_str());
			fprintf(stderr, "kvgpu: device '%s' is not available in this build\n", sName.c_str());
			return NULL;
		}
		const char* pReport = getenv("KVGPU_REPORT");
		return pReport && *pReport ? CreateKvGpuReportDevice(pDevice, pReport) : pDevice;
	}
}
