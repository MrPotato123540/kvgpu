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


// Reference pictures for the models: draws with the engine's own shader
// equations on OpenGL (Mesa llvmpipe). Only in test builds. KVGPU_GLSL_DIR
// names the directory written by tools/shaders/write_glsl.py.

#include "impl/KvGpuDevice.h"

#include "impl/VitaGxmNormalMatrixPolicy.h"
#include "system/LowLevelSystem.h"

#define GL_GLEXT_PROTOTYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdlib.h>

namespace hpl {

	namespace {

		std::string ReadText(const std::string& asPath)
		{
			std::ifstream file(asPath.c_str());
			std::ostringstream text;
			text << file.rdbuf();
			return text.str();
		}

		class cGlDevice : public iKvGpuDevice
		{
		public:
			cGlDevice() : mlWidth(0), mlHeight(0), mlNextId(1), mlTarget(0), mlShown(0) {}
			const char* GetName() const override { return "gl"; }

			bool Init(uint32_t alWidth, uint32_t alHeight) override
			{
				mlWidth = static_cast<int>(alWidth); mlHeight = static_cast<int>(alHeight);
				EGLDisplay display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
				if(!eglInitialize(display, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API)) return false;
				const EGLint vConfig[] = { EGL_SURFACE_TYPE, 0, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE };
				EGLConfig config;
				EGLint lCount = 0;
				if(!eglChooseConfig(display, vConfig, &config, 1, &lCount) || lCount < 1) return false;
				const EGLint vContext[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_NONE };
				EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, vContext);
				if(context == EGL_NO_CONTEXT || !eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) return false;
				Log("[kvgpu] Reference renderer: %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));

				static const char* vNames[eKvGpuProgram_Count] = { NULL, "Solid", "LitDecal", "Translucent", "SkyBox", "SceneComposite",
					"SceneEffectsComposite", "ImageTrailAccum", "GuiColor", "GuiTexture" };
				const char* pDirectory = getenv("KVGPU_GLSL_DIR");
				for(int i = 1; i < eKvGpuProgram_Count; ++i)
					if(!Compile(static_cast<eKvGpuProgram>(i), std::string(pDirectory ? pDirectory : ".") + "/" + vNames[i])) return false;
				GLuint lArray;
				glGenVertexArrays(1, &lArray);
				glBindVertexArray(lArray);
				glGenBuffers(1, &mlVertexBuffer);
				glGenBuffers(1, &mlIndexBuffer);
				glEnable(GL_SCISSOR_TEST);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
				glPixelStorei(GL_PACK_ALIGNMENT, 1);
				for(int i = 0; i < 2; ++i) mvDisplay[i] = NewTarget(mlWidth, mlHeight);
				SetTarget(0);
				return glGetError() == GL_NO_ERROR;
			}

			uint32_t CreateTexture(const cKvGpuTextureDesc& aDesc, const cKvGpuTextureLevel* apLevels) override
			{
				cImage image = {};
				if(aDesc.mbRenderTarget)
				{
					image = NewTarget(static_cast<int>(aDesc.mlWidth), static_cast<int>(aDesc.mlHeight));
					SetTarget(mlTarget);
				}
				else glGenTextures(1, &image.mlTexture);
				image.mlKind = aDesc.mbCube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
				image.mlLevels = static_cast<int>(aDesc.mlLevels);
				glBindTexture(image.mlKind, image.mlTexture);
				static const GLenum vFormats[4] = { GL_RGBA8, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT };
				for(uint32_t lFace = 0; lFace < (aDesc.mbCube ? 6u : 1u) && !aDesc.mbRenderTarget; ++lFace)
					for(uint32_t i = 0; i < aDesc.mlLevels; ++i)
					{
						const GLenum lPlace = aDesc.mbCube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + lFace : GL_TEXTURE_2D;
						const int w = std::max(1u, aDesc.mlWidth >> i), h = std::max(1u, aDesc.mlHeight >> i);
						const cKvGpuTextureLevel level = apLevels ? apLevels[lFace * aDesc.mlLevels + i] : cKvGpuTextureLevel();
						if(aDesc.mFormat == eKvGpuTextureFormat_RGBA8)
							glTexImage2D(lPlace, static_cast<int>(i), GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, level.mpData);
						else glCompressedTexImage2D(lPlace, static_cast<int>(i), vFormats[aDesc.mFormat], w, h, 0, static_cast<int>(level.mlBytes), level.mpData);
					}
				glTexParameteri(image.mlKind, GL_TEXTURE_MAX_LEVEL, image.mlLevels - 1);
				m_mapImages[mlNextId] = image;
				return mlNextId++;
			}
			void UpdateTexture(uint32_t alTexture, uint32_t alLevel, const cKvGpuRect& a, const void* apPixels, uint32_t alPitch) override
			{
				glBindTexture(GL_TEXTURE_2D, m_mapImages[alTexture].mlTexture);
				glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<int>(alPitch / 4));
				glTexSubImage2D(GL_TEXTURE_2D, static_cast<int>(alLevel), a.x, a.y, a.w, a.h, GL_RGBA, GL_UNSIGNED_BYTE, apPixels);
				glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
			}
			void DestroyTexture(uint32_t alTexture) override
			{
				glDeleteTextures(1, &m_mapImages[alTexture].mlTexture);
				m_mapImages.erase(alTexture);
			}
			uint32_t CreateMesh(const cKvGpuVertex* apVertices, uint32_t alVertexCount, const uint16_t* apIndices, uint32_t alIndexCount) override
			{
				cMesh& mesh = m_mapMeshes[mlNextId];
				mesh.mvVertices.assign(apVertices, apVertices + alVertexCount);
				mesh.mvIndices.assign(apIndices, apIndices + alIndexCount);
				return mlNextId++;
			}
			void DestroyMesh(uint32_t alMesh) override { m_mapMeshes.erase(alMesh); }

			void SetTarget(uint32_t alTexture) override
			{
				mlTarget = alTexture;
				glBindFramebuffer(GL_FRAMEBUFFER, alTexture ? m_mapImages[alTexture].mlFrameBuffer : mvDisplay[1 - mlShown].mlFrameBuffer);
			}
			void Clear(const cKvGpuRect& a, bool abColor, const float* apColor, bool abDepth, float afDepth) override
			{
				glScissor(a.x, a.y, a.w, a.h);
				glColorMask(1, 1, 1, 1);
				glDepthMask(1);
				if(abColor) glClearColor(apColor[0], apColor[1], apColor[2], apColor[3]);
				glClearDepth(afDepth);
				glClear((abColor ? GL_COLOR_BUFFER_BIT : 0) | (abDepth ? GL_DEPTH_BUFFER_BIT : 0));
			}
			void Draw(const cKvGpuDrawCall& aCall) override;
			void CopyTarget(uint32_t alTexture, const cKvGpuRect& a, int alDestX, int alDestY, bool abPresented) override
			{
				const GLuint lSource = abPresented ? mvDisplay[mlShown].mlFrameBuffer : mlTarget ? m_mapImages[mlTarget].mlFrameBuffer : mvDisplay[1 - mlShown].mlFrameBuffer;
				glBindFramebuffer(GL_FRAMEBUFFER, lSource);
				glBindTexture(GL_TEXTURE_2D, m_mapImages[alTexture].mlTexture);
				glCopyTexSubImage2D(GL_TEXTURE_2D, 0, alDestX, alDestY, a.x, a.y, a.w, a.h);
				SetTarget(mlTarget);
			}
			bool ReadPresented(unsigned char* apRgba, const cKvGpuRect& a) override
			{
				glBindFramebuffer(GL_FRAMEBUFFER, mvDisplay[mlShown].mlFrameBuffer);
				glReadPixels(a.x, a.y, a.w, a.h, GL_RGBA, GL_UNSIGNED_BYTE, apRgba);
				SetTarget(mlTarget);
				return true;
			}
			bool ReadTarget(unsigned char* apRgba, const cKvGpuRect& a) override
			{ glReadPixels(a.x, a.y, a.w, a.h, GL_RGBA, GL_UNSIGNED_BYTE, apRgba); return mlTarget != 0; }
			void Present() override
			{
				const GLenum lError = glGetError();
				if(lError != GL_NO_ERROR) Error("[kvgpu] OpenGL error 0x%x\n", lError);
				mlShown = 1 - mlShown;
				SetTarget(0);
			}
			void WaitIdle() override { glFinish(); }

		private:
			struct cImage { GLuint mlTexture, mlFrameBuffer; GLenum mlKind; int mlLevels; };
			struct cMesh { std::vector<cKvGpuVertex> mvVertices; std::vector<uint16_t> mvIndices; };

			cImage NewTarget(int alWidth, int alHeight)
			{
				cImage image = {};
				image.mlKind = GL_TEXTURE_2D;
				image.mlLevels = 1;
				glGenTextures(1, &image.mlTexture);
				glBindTexture(GL_TEXTURE_2D, image.mlTexture);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, alWidth, alHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
				GLuint lDepth;
				glGenRenderbuffers(1, &lDepth);
				glBindRenderbuffer(GL_RENDERBUFFER, lDepth);
				glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, alWidth, alHeight);
				glGenFramebuffers(1, &image.mlFrameBuffer);
				glBindFramebuffer(GL_FRAMEBUFFER, image.mlFrameBuffer);
				glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, image.mlTexture, 0);
				glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, lDepth);
				return image;
			}

			bool Compile(eKvGpuProgram aProgram, const std::string& asPath)
			{
				const GLuint lProgram = glCreateProgram();
				for(int i = 0; i < 2; ++i)
				{
					const std::string sText = ReadText(asPath + (i ? ".frag" : ".vert"));
					const char* pText = sText.c_str();
					const GLuint lShader = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
					glShaderSource(lShader, 1, &pText, NULL);
					glCompileShader(lShader);
					GLint lOk;
					glGetShaderiv(lShader, GL_COMPILE_STATUS, &lOk);
					if(!lOk)
					{
						char sLog[1024];
						glGetShaderInfoLog(lShader, sizeof(sLog), NULL, sLog);
						Error("[kvgpu] %s: %s\n", asPath.c_str(), sLog);
						return false;
					}
					glAttachShader(lProgram, lShader);
				}
				static const char* vAttributes[5] = { "aPosition", "aNormal", "aColor", "aTexCoord0", "aTangent" };
				for(GLuint i = 0; i < 5; ++i) glBindAttribLocation(lProgram, i, vAttributes[i]);
				glLinkProgram(lProgram);
				GLint lOk;
				glGetProgramiv(lProgram, GL_LINK_STATUS, &lOk);
				if(!lOk) { Error("[kvgpu] %s does not link.\n", asPath.c_str()); return false; }
				glUseProgram(lProgram);
				static const struct { const char* mpName; int mlUnit; } vSamplers[] = { { "uDiffuseMap", 0 }, { "uAuxMap", 3 }, { "uSkyBoxMap", 0 },
					{ "uSceneMap", 0 }, { "uAmpMap0", 1 }, { "uAmpMap1", 2 }, { "uZoomMap", 3 }, { "uSepiaMap", 4 }, { "uTexture", 0 } };
				for(size_t i = 0; i < sizeof(vSamplers) / sizeof(vSamplers[0]); ++i)
					glUniform1i(glGetUniformLocation(lProgram, vSamplers[i].mpName), vSamplers[i].mlUnit);
				GLint lUniforms = 0;
				glGetProgramiv(lProgram, GL_ACTIVE_UNIFORMS, &lUniforms);
				for(GLint i = 0; i < lUniforms; ++i)
				{
					char sName[128];
					GLint lSize;
					GLenum lType;
					glGetActiveUniform(lProgram, static_cast<GLuint>(i), sizeof(sName), NULL, &lSize, &lType, sName);
					mvUniforms[aProgram].push_back(std::make_pair(glGetUniformLocation(lProgram, sName), lType));
				}
				mvPrograms[aProgram] = lProgram;
				return true;
			}

			int mlWidth, mlHeight;
			uint32_t mlNextId, mlTarget;
			int mlShown;
			cImage mvDisplay[2];
			std::vector<std::pair<GLint, GLenum> > mvUniforms[eKvGpuProgram_Count]; // place and type
			GLuint mvPrograms[eKvGpuProgram_Count], mlVertexBuffer, mlIndexBuffer;
			std::map<uint32_t, cImage> m_mapImages;
			std::map<uint32_t, cMesh> m_mapMeshes;
		};

		GLenum BlendFactor(eBlendFunc a)
		{
			static const GLenum v[] = { GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA,
				GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_SRC_ALPHA_SATURATE };
			return v[a];
		}

		void cGlDevice::Draw(const cKvGpuDrawCall& aCall)
		{
			const cKvGpuPipelineState& s = aCall.mState;
			const GLuint lProgram = mvPrograms[aCall.mProgram];
			glUseProgram(lProgram);
			glViewport(s.mViewport.x, s.mViewport.y, s.mViewport.w, s.mViewport.h);
			glScissor(s.mScissor.x, s.mScissor.y, s.mScissor.w, s.mScissor.h);
			auto Switch = [](GLenum aCap, bool abOn) { if(abOn) glEnable(aCap); else glDisable(aCap); };
			static const GLenum vCompare[] = { GL_NEVER, GL_LESS, GL_LEQUAL, GL_GREATER, GL_GEQUAL, GL_EQUAL, GL_NOTEQUAL, GL_ALWAYS };
			Switch(GL_DEPTH_TEST, s.mbDepthTest);
			glDepthFunc(vCompare[s.mDepthFunc]);
			glDepthMask(s.mbDepthWrite);
			glColorMask(s.mvColorWrite[0], s.mvColorWrite[1], s.mvColorWrite[2], s.mvColorWrite[3]);
			// Rows are stored top first, so window orientation is what is seen
			// upside down: clockwise on the screen is counter-clockwise here.
			Switch(GL_CULL_FACE, s.mbCull);
			glCullFace(GL_BACK);
			glFrontFace(s.mCullMode == eCullMode_Clockwise ? GL_CW : GL_CCW);
			Switch(GL_BLEND, s.mbBlend);
			glBlendFuncSeparate(BlendFactor(s.mBlendSrcColor), BlendFactor(s.mBlendDstColor), BlendFactor(s.mBlendSrcAlpha), BlendFactor(s.mBlendDstAlpha));
			Switch(GL_POLYGON_OFFSET_FILL, s.mbPolygonOffset);
			glPolygonOffset(s.mfPolygonOffsetSlope, s.mfPolygonOffsetBias);

			cMatrixf modelView, normal;
			memcpy(modelView.v, aCall.mvModelView, sizeof(aCall.mvModelView));
			(void)VitaGxmBuildAffineNormalMatrix(modelView, normal);
			float vClip[16], vNormal[9];
			for(int i = 0; i < 4; ++i)
				for(int j = 0; j < 4; ++j)
				{
					double v = 0;
					for(int k = 0; k < 4; ++k) v += static_cast<double>(aCall.mvProjection[i * 4 + k]) * aCall.mvModelView[k * 4 + j];
					vClip[i * 4 + j] = static_cast<float>(v);
				}
			for(int i = 0; i < 3; ++i) for(int j = 0; j < 3; ++j) vNormal[i * 3 + j] = normal.m[i][j];
			// Several programs of the engine share one here. What a draw does not
			// set must be zero and not the value of the program before.
			static const float vZero[16] = {};
			for(size_t i = 0; i < mvUniforms[aCall.mProgram].size(); ++i)
			{
				const GLint lPlace = mvUniforms[aCall.mProgram][i].first;
				switch(mvUniforms[aCall.mProgram][i].second)
				{
				case GL_FLOAT: glUniform1fv(lPlace, 1, vZero); break;
				case GL_FLOAT_VEC2: glUniform2fv(lPlace, 1, vZero); break;
				case GL_FLOAT_VEC3: glUniform3fv(lPlace, 1, vZero); break;
				case GL_FLOAT_VEC4: glUniform4fv(lPlace, 1, vZero); break;
				case GL_FLOAT_MAT4: glUniformMatrix4fv(lPlace, 1, GL_TRUE, vZero); break;
				default: break; // textures
				}
			}
			glUniformMatrix4fv(glGetUniformLocation(lProgram, "uModelViewProjectionMatrix"), 1, GL_TRUE, vClip);
			glUniformMatrix4fv(glGetUniformLocation(lProgram, "uModelViewMatrix"), 1, GL_TRUE, aCall.mvModelView);
			glUniformMatrix3fv(glGetUniformLocation(lProgram, "uNormalMatrix"), 1, GL_TRUE, vNormal);
			for(size_t i = 0; aCall.mpUniforms && i < aCall.mpUniforms->size(); ++i)
			{
				const cKvGpuUniform& u = (*aCall.mpUniforms)[i];
				const GLint lPlace = glGetUniformLocation(lProgram, u.msName.c_str());
				if(lPlace < 0) continue;
				switch(u.mlCount)
				{
				case 1: glUniform1fv(lPlace, 1, u.mvValue); break;
				case 2: glUniform2fv(lPlace, 1, u.mvValue); break;
				case 3: glUniform3fv(lPlace, 1, u.mvValue); break;
				case 4: glUniform4fv(lPlace, 1, u.mvValue); break;
				default: glUniformMatrix4fv(lPlace, 1, GL_TRUE, u.mvValue); break;
				}
			}
			for(int i = 0; i < cKvGpuDrawCall::kMaxTextures; ++i)
			{
				glActiveTexture(GL_TEXTURE0 + i);
				glBindTexture(GL_TEXTURE_2D, 0);
				glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
				const auto it = m_mapImages.find(aCall.mvTextures[i]);
				if(it == m_mapImages.end()) continue;
				const cImage& image = it->second;
				const cKvGpuSampler& sampler = aCall.mvSamplers[i];
				glBindTexture(image.mlKind, image.mlTexture);
				glTexParameteri(image.mlKind, GL_TEXTURE_WRAP_S, sampler.mbClampS ? GL_CLAMP_TO_EDGE : GL_REPEAT);
				glTexParameteri(image.mlKind, GL_TEXTURE_WRAP_T, sampler.mbClampT ? GL_CLAMP_TO_EDGE : GL_REPEAT);
				glTexParameteri(image.mlKind, GL_TEXTURE_MAG_FILTER, sampler.mbNearest ? GL_NEAREST : GL_LINEAR);
				glTexParameteri(image.mlKind, GL_TEXTURE_MIN_FILTER, sampler.mbMipMaps ? (sampler.mbNearest ? GL_NEAREST_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_NEAREST)
					: (sampler.mbNearest ? GL_NEAREST : GL_LINEAR));
			}
			glActiveTexture(GL_TEXTURE0);

			const cKvGpuVertex* pVertices = aCall.mpVertices;
			const uint16_t* pIndices = aCall.mpIndices;
			size_t lVertices = aCall.mlVertexCount;
			if(aCall.mlMesh)
			{
				const cMesh& mesh = m_mapMeshes[aCall.mlMesh];
				pVertices = &mesh.mvVertices[0]; pIndices = &mesh.mvIndices[aCall.mlFirstIndex]; lVertices = mesh.mvVertices.size();
			}
			glBindBuffer(GL_ARRAY_BUFFER, mlVertexBuffer);
			glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(lVertices * sizeof(cKvGpuVertex)), pVertices, GL_STREAM_DRAW);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mlIndexBuffer);
			glBufferData(GL_ELEMENT_ARRAY_BUFFER, aCall.mlIndexCount * 2, pIndices, GL_STREAM_DRAW);
			static const struct { int mlSize; size_t mlOffset; } vLayout[5] = { { 4, 0 }, { 3, 16 }, { 4, 28 }, { 3, 44 }, { 4, 56 } };
			for(GLuint i = 0; i < 5; ++i)
			{
				glEnableVertexAttribArray(i);
				glVertexAttribPointer(i, vLayout[i].mlSize, GL_FLOAT, GL_FALSE, sizeof(cKvGpuVertex), reinterpret_cast<const void*>(vLayout[i].mlOffset));
			}
			glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(aCall.mlIndexCount), GL_UNSIGNED_SHORT, NULL);
		}
	}

	iKvGpuDevice* CreateKvGpuGlReferenceDevice() { return new cGlDevice(); }
}
