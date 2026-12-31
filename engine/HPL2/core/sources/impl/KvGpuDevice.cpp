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

#include <string>

#include <cstring>

namespace hpl {

	cKvGpuPipelineState::cKvGpuPipelineState()
		: mbDepthTest(false), mbDepthWrite(true), mbCull(false), mbBlend(false),
		  mbPolygonOffset(false), mDepthFunc(eDepthTestFunc_LessOrEqual),
		  mCullMode(eCullMode_CounterClockwise),
		  mBlendSrcColor(eBlendFunc_One), mBlendDstColor(eBlendFunc_Zero),
		  mBlendSrcAlpha(eBlendFunc_One), mBlendDstAlpha(eBlendFunc_Zero),
		  mfPolygonOffsetBias(0), mfPolygonOffsetSlope(0)
	{
		for(int i = 0; i < 4; ++i) mvColorWrite[i] = true;
	}

	bool cKvGpuPipelineState::operator==(const cKvGpuPipelineState& a) const
	{
		return mbDepthTest == a.mbDepthTest && mbDepthWrite == a.mbDepthWrite &&
			mbCull == a.mbCull && mbBlend == a.mbBlend &&
			mbPolygonOffset == a.mbPolygonOffset &&
			memcmp(mvColorWrite, a.mvColorWrite, sizeof(mvColorWrite)) == 0 &&
			mDepthFunc == a.mDepthFunc && mCullMode == a.mCullMode &&
			mBlendSrcColor == a.mBlendSrcColor && mBlendDstColor == a.mBlendDstColor &&
			mBlendSrcAlpha == a.mBlendSrcAlpha && mBlendDstAlpha == a.mBlendDstAlpha &&
			mfPolygonOffsetBias == a.mfPolygonOffsetBias &&
			mfPolygonOffsetSlope == a.mfPolygonOffsetSlope &&
			mViewport == a.mViewport && mScissor == a.mScissor;
	}

	void cKvGpuFrameStats::Reset() { memset(this, 0, sizeof(*this)); }

	eKvGpuUniform KvGpuFindUniform(const std::string& asName)
	{
		static const char* const vNames[eKvGpuUniform_Count] = {
			"uActiveLightCount", "uAlpha", "uAuxMode", "uBlendMode", "uBoxAmbient",
			"uCoverage", "uDistortionAlpha", "uDistortionTimeBlend", "uEmissionOnly", "uFogColor",
			"uFogEnabled", "uFogFalloff", "uFogStartLength", "uHasDiffuse", "uIlluminationAmount",
			"uInverseGamma", "uLightColor0", "uLightDirectionCone0", "uLightFalloffModes", "uLightPositionRadius0",
			"uRadialBlur", "uSepiaAmount", "uSkyBoxColor", "uSourceAlpha", "uUvMatrix"
		};
		int i = 0;
		while(i < eKvGpuUniform_Count && asName != vNames[i]) ++i;
		return static_cast<eKvGpuUniform>(i);
	}

	const char* KvGpuProgramName(eKvGpuProgram aProgram)
	{
		static const char* names[eKvGpuProgram_Count] = {
			"unsupported", "solid", "lit_decal", "translucent", "sky_box",
			"scene_composite", "scene_effects_composite", "image_trail_accum",
			"gui_color", "gui_texture" };
		return aProgram < eKvGpuProgram_Count ? names[aProgram] : "invalid";
	}

	namespace {
		// Accepts everything, draws nothing.
		class cNullDevice : public iKvGpuDevice
		{
		public:
			cNullDevice() : mlNextId(1) {}
			const char* GetName() const override { return "null"; }
			bool Init(uint32_t, uint32_t) override { return true; }
			uint32_t CreateTexture(const cKvGpuTextureDesc&,
				const cKvGpuTextureLevel*) override { return mlNextId++; }
			void UpdateTexture(uint32_t, uint32_t, const cKvGpuRect&,
				const void*, uint32_t) override {}
			void DestroyTexture(uint32_t) override {}
			uint32_t CreateMesh(const cKvGpuVertex*, uint32_t, const uint16_t*,
				uint32_t) override { return mlNextId++; }
			void DestroyMesh(uint32_t) override {}
			void SetTarget(uint32_t) override {}
			void Clear(const cKvGpuRect&, bool, const float*, bool, float) override {}
			void Draw(const cKvGpuDrawCall&) override {}
			void CopyTarget(uint32_t, const cKvGpuRect&, int, int, bool) override {}
			bool ReadPresented(unsigned char* apRgba, const cKvGpuRect& aSource) override
			{
				memset(apRgba, 0, static_cast<size_t>(aSource.w) * aSource.h * 4u);
				return true;
			}
			void Present() override {}
			void WaitIdle() override {}
		private:
			uint32_t mlNextId;
		};
	}

	const char* KvGpuFrameStatsCsvHeader()
	{
		static std::string sHeader;
		if(sHeader.empty())
		{
			sHeader = "draws,triangles,gui_draws,gui_triangles,state_changes,"
				"program_changes,texture_changes,target_changes,clears,copies,texture_uploads,"
				"texture_upload_bytes,mesh_uploads,mesh_upload_bytes,transient_vertices";
			for(int i = eKvGpuProgram_Solid; i < eKvGpuProgram_Count; ++i)
				sHeader += std::string(",draws_") + KvGpuProgramName(static_cast<eKvGpuProgram>(i));
			sHeader += ",frame_us,gpu_wait_us,screen_wait_us,gpu_cycles,gpu_busy,gpu_vertices,gpu_tri_in,"
				"gpu_tri_setup,gpu_raster,gpu_fragments,gpu_shaded,gpu_written,gpu_texels,gpu_tex_miss,"
				"gpu_stall_tex,gpu_stall_geom,gpu_axi_read,gpu_axi_write";
		}
		return sHeader.c_str();
	}

	void KvGpuWriteFrameStatsCsv(FILE* apFile, const cKvGpuFrameStats& s)
	{
		fprintf(apFile, "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%llu,%u,%llu,%u",
			s.mlDraws, s.mlTriangles, s.mlGuiDraws, s.mlGuiTriangles,
			s.mlStateChanges, s.mlProgramChanges, s.mlTextureChanges, s.mlTargetChanges, s.mlClears,
			s.mlCopies, s.mlTextureUploads, (unsigned long long)s.mlTextureUploadBytes,
			s.mlMeshUploads, (unsigned long long)s.mlMeshUploadBytes, s.mlTransientVertices);
		for(int i = eKvGpuProgram_Solid; i < eKvGpuProgram_Count; ++i)
			fprintf(apFile, ",%u", s.mvProgramDraws[i]);
		fprintf(apFile, ",%u,%u,%u", s.mlFrameTime, s.mlGpuWait, s.mlScreenWait);
		for(int i = 0; i < cKvGpuTimes::kCounters; ++i) fprintf(apFile, ",%u", s.mvCounters[i]);
	}

	iKvGpuDevice* CreateKvGpuNullDevice() { return new cNullDevice(); }
}
