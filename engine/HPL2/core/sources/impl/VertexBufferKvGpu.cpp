/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "impl/VertexBufferKvGpu.h"

#if defined(HPL2_FORWARD_RENDERER)

#include "impl/LowLevelGraphicsKvGpu.h"
#include "impl/VitaGxmForwardMeshPolicy.h"
#include "impl/VitaGxmPrimitivePolicy.h"
#include "resources/VitaMapCachePolicy.h"

#include "math/Math.h"
#include "system/LowLevelSystem.h"

#include <algorithm>
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>

namespace hpl {

	namespace {
		const char* GetElementName(eVertexBufferElement aElement)
		{
			switch(aElement)
			{
			case eVertexBufferElement_Position: return "Position";
			case eVertexBufferElement_Normal: return "Normal";
			case eVertexBufferElement_Color0: return "Color0";
			case eVertexBufferElement_Texture0: return "Texture0";
			case eVertexBufferElement_Texture1Tangent: return "Tangent";
			default: return "unsupported";
			}
		}

		bool GetForwardElementDescription(eVertexBufferElement aElement,
			eVitaGxmForwardMeshSemantic& aSemantic, int& alComponentCount,
			bool& abRequired)
		{
			switch(aElement)
			{
			case eVertexBufferElement_Position:
				aSemantic = eVitaGxmForwardMeshSemantic_Position;
				alComponentCount = 4;
				abRequired = true;
				return true;
			case eVertexBufferElement_Normal:
				aSemantic = eVitaGxmForwardMeshSemantic_Normal;
				alComponentCount = 3;
				abRequired = false;
				return true;
			case eVertexBufferElement_Color0:
				aSemantic = eVitaGxmForwardMeshSemantic_Color;
				alComponentCount = 4;
				abRequired = false;
				return true;
			case eVertexBufferElement_Texture0:
				aSemantic = eVitaGxmForwardMeshSemantic_TexCoord;
				alComponentCount = 3;
				abRequired = false;
				return true;
			case eVertexBufferElement_Texture1Tangent:
				aSemantic = eVitaGxmForwardMeshSemantic_Tangent;
				alComponentCount = 4;
				abRequired = false;
				return true;
			default:
				return false;
			}
		}

		bool GetPrimitiveTopology(eVertexBufferDrawType aDrawType,
			eVitaGxmPrimitiveTopology& aTopology)
		{
			if(aDrawType == eVertexBufferDrawType_Tri)
			{
				aTopology = eVitaGxmPrimitiveTopology_TriangleList;
				return true;
			}
			if(aDrawType == eVertexBufferDrawType_Quad)
			{
				aTopology = eVitaGxmPrimitiveTopology_QuadList;
				return true;
			}
			return false;
		}

		class cVitaStaticCacheStaging
		{
		public:
			cVitaStaticCacheStaging(uint32_t alVertexByteSize,
				uint32_t alIndexByteSize)
				: mpVertices(static_cast<cVitaGxmForwardVertex*>(
					malloc(alVertexByteSize))),
				  mpIndices(static_cast<uint16_t*>(malloc(alIndexByteSize)))
			{
			}

			~cVitaStaticCacheStaging()
			{
				free(mpIndices);
				free(mpVertices);
			}

			bool IsValid() const
			{
				return mpVertices != NULL && mpIndices != NULL;
			}

			cVitaGxmForwardVertex* mpVertices;
			uint16_t* mpIndices;

		private:
			cVitaStaticCacheStaging(const cVitaStaticCacheStaging&);
			cVitaStaticCacheStaging& operator=(
				const cVitaStaticCacheStaging&);
		};
	}

	//-----------------------------------------------------------------------

	cVertexBufferKvGpu::cElementArray::cElementArray()
		: mbPresent(false), mType(eVertexBufferElement_LastEnum),
		  mFormat(eVertexBufferElementFormat_LastEnum), mlElementNum(0),
		  mlProgramVarIndex(0)
	{
	}

	cVertexBufferKvGpu::cVertexBufferKvGpu(
		cLowLevelGraphicsKvGpu* apLowLevelGraphics,
		eVertexBufferType aType, eVertexBufferDrawType aDrawType,
		eVertexBufferUsageType aUsageType, int alReserveVtxSize,
		int alReserveIdxSize)
		: iVertexBuffer(apLowLevelGraphics, aType, aDrawType, aUsageType,
			alReserveVtxSize, alReserveIdxSize),
		  mpGraphics(apLowLevelGraphics),
		  mpContext(apLowLevelGraphics != NULL ?
			apLowLevelGraphics : NULL),
			  mbCompiled(false), mbRejectedInput(false),
			  mbHasShadowDouble(false), mbUseTransientUpload(false),
			  mbCpuVertexSourceReleased(false),
			  mlSourceRevision(1), mlPackedRevision(0)
	{
		mbTangents = false;
		if(alReserveIdxSize > 0 &&
			static_cast<unsigned int>(alReserveIdxSize) <=
				kVitaGxmMaximumStaticMeshIndices)
			mvIndexArray.reserve(static_cast<size_t>(alReserveIdxSize));
	}

	cVertexBufferKvGpu::~cVertexBufferKvGpu()
	{
		if(!HasNativeAllocation()) return;
		if(mpContext == NULL)
		{
			Error("[kvgpu-vb] Native mesh outlived its GXM context; "
				"mapped storage could not be retired.\n");
			return;
		}
		if(!mpContext->RetireForwardMesh(mNativeMesh))
		{
			Error("[kvgpu-vb] RetireForwardMesh failed for buffer %p: "
				"%s (0x%08X).\n", static_cast<void*>(this),
				mpContext->GetLastError(),
				static_cast<unsigned int>(mpContext->GetLastErrorCode()));
		}
	}

	//-----------------------------------------------------------------------

	bool cVertexBufferKvGpu::CanMutate(const char* apOperation)
	{
		if(mbCpuVertexSourceReleased)
		{
			Error("[kvgpu-vb] %s rejected for immutable combined mesh %p; "
				"its CPU vertex source has been released.\n", apOperation,
				static_cast<void*>(this));
			return false;
		}
		// CPU arrays remain the source of truth for every usage class. A later
		// Compile/UpdateData repacks them and mutable buffers are renamed through
		// the current frame's upload arena instead of overwriting in-flight data.
		AdvanceSourceRevision();
		mbCompiled = false;
		return true;
	}

	void cVertexBufferKvGpu::AdvanceSourceRevision()
	{
		++mlSourceRevision;
		if(mlSourceRevision == 0)
		{
			// Revision zero is the unbuilt sentinel. Reset the packed revision too
			// so unsigned wrap can never make stale packed data look current.
			mlSourceRevision = 1;
			mlPackedRevision = 0;
		}
	}

	void cVertexBufferKvGpu::CreateElementArray(
		eVertexBufferElement aType, eVertexBufferElementFormat aFormat,
		int alElementNum, int alProgramVarIndex)
	{
		if(!CanMutate("CreateElementArray")) return;
		const int element = static_cast<int>(aType);
		if(element < 0 || element >= eVertexBufferElement_LastEnum)
		{
			Error("[kvgpu-vb] CreateElementArray rejected invalid "
				"element %d.\n", element);
			mbRejectedInput = true;
			return;
		}

		eVitaGxmForwardMeshSemantic semantic;
		int expectedComponents = 0;
		bool required = false;
		if(!GetForwardElementDescription(aType, semantic,
			expectedComponents, required))
		{
			(void)semantic;
			(void)required;
			Error("[kvgpu-vb] CreateElementArray rejected %s element "
				"%d; the bounded forward path accepts only Position Float4, "
				"Normal Float3, optional Color0 Float4, Texture0 Float3, "
				"and Tangent Float4.\n",
				GetElementName(aType), element);
			mbRejectedInput = true;
			return;
		}
		if(aFormat != eVertexBufferElementFormat_Float ||
			alElementNum != expectedComponents)
		{
			Error("[kvgpu-vb] CreateElementArray rejected %s: "
				"expected Float%d, received format %d with %d "
				"components.\n", GetElementName(aType), expectedComponents,
				static_cast<int>(aFormat), alElementNum);
			mbRejectedInput = true;
			return;
		}
		cElementArray& array = mvElements[element];
		if(array.mbPresent)
		{
			Error("[kvgpu-vb] CreateElementArray rejected duplicate "
				"%s stream.\n", GetElementName(aType));
			mbRejectedInput = true;
			return;
		}

		array.mbPresent = true;
		array.mType = aType;
		array.mFormat = aFormat;
		array.mlElementNum = alElementNum;
		array.mlProgramVarIndex = alProgramVarIndex;
		if(mlReservedVtxSize > 0 &&
			static_cast<unsigned int>(mlReservedVtxSize) <=
				kVitaGxmMaximumStaticMeshVertices)
		{
			array.mvValues.reserve(static_cast<size_t>(mlReservedVtxSize) *
				static_cast<size_t>(alElementNum));
		}
		mVertexFlags |= GetVertexElementFlagFromEnum(aType);
		if(aType == eVertexBufferElement_Texture1Tangent)
			mbTangents = true;
	}

	cVertexBufferKvGpu::cElementArray*
	cVertexBufferKvGpu::GetElementArray(eVertexBufferElement aElement)
	{
		const int element = static_cast<int>(aElement);
		if(element < 0 || element >= eVertexBufferElement_LastEnum ||
			!mvElements[element].mbPresent)
			return NULL;
		return &mvElements[element];
	}

	const cVertexBufferKvGpu::cElementArray*
	cVertexBufferKvGpu::GetElementArray(
		eVertexBufferElement aElement) const
	{
		const int element = static_cast<int>(aElement);
		if(element < 0 || element >= eVertexBufferElement_LastEnum ||
			!mvElements[element].mbPresent)
			return NULL;
		return &mvElements[element];
	}

	void cVertexBufferKvGpu::AddComponents(
		eVertexBufferElement aElement, const float* apValues,
		unsigned int alValueCount)
	{
		if(!CanMutate("AddVertex")) return;
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL)
		{
			Error("[kvgpu-vb] AddVertex rejected: %s stream has not "
				"been declared.\n", GetElementName(aElement));
			mbRejectedInput = true;
			return;
		}
		if(apValues == NULL || alValueCount <
			static_cast<unsigned int>(pElement->mlElementNum))
		{
			Error("[kvgpu-vb] AddVertex rejected invalid %s source.\n",
				GetElementName(aElement));
			mbRejectedInput = true;
			return;
		}
		const size_t maximumValues =
			static_cast<size_t>(kVitaGxmMaximumStaticMeshVertices) *
			static_cast<size_t>(pElement->mlElementNum);
		if(pElement->mvValues.size() > maximumValues -
			static_cast<size_t>(pElement->mlElementNum))
		{
			Error("[kvgpu-vb] AddVertex rejected %s vertex beyond "
				"the %u-vertex native limit.\n", GetElementName(aElement),
				kVitaGxmMaximumStaticMeshVertices);
			mbRejectedInput = true;
			return;
		}
		for(int component = 0; component < pElement->mlElementNum;
			++component)
			pElement->mvValues.push_back(apValues[component]);
	}

	void cVertexBufferKvGpu::AddVertexVec3f(
		eVertexBufferElement aElement, const cVector3f& avVtx)
	{
		const float values[4] = { avVtx.x, avVtx.y, avVtx.z, 1.0f };
		AddComponents(aElement, values, 4);
	}

	void cVertexBufferKvGpu::AddVertexVec4f(
		eVertexBufferElement aElement, const cVector3f& avVtx, float afW)
	{
		const float values[4] = { avVtx.x, avVtx.y, avVtx.z, afW };
		AddComponents(aElement, values, 4);
	}

	void cVertexBufferKvGpu::AddVertexColor(
		eVertexBufferElement aElement, const cColor& aColor)
	{
		const float values[4] = { aColor.r, aColor.g, aColor.b, aColor.a };
		AddComponents(aElement, values, 4);
	}

	void cVertexBufferKvGpu::AddIndex(unsigned int alIndex)
	{
		if(!CanMutate("AddIndex")) return;
		if(mvIndexArray.size() >= kVitaGxmMaximumStaticMeshIndices)
		{
			Error("[kvgpu-vb] AddIndex rejected index beyond the %u "
				"entry native limit.\n", kVitaGxmMaximumStaticMeshIndices);
			mbRejectedInput = true;
			return;
		}
		mvIndexArray.push_back(alIndex);
	}

	//-----------------------------------------------------------------------

	bool cVertexBufferKvGpu::BuildForwardSources(
		cVitaGxmForwardMeshElementSource* apSources,
		unsigned int alSourceCapacity,
		unsigned int& alSourceCount) const
	{
		alSourceCount = 0;
		if(apSources == NULL || alSourceCapacity == 0) return false;
		const eVertexBufferElement elements[] = {
			eVertexBufferElement_Position,
			eVertexBufferElement_Normal,
			eVertexBufferElement_Color0,
			eVertexBufferElement_Texture0,
			eVertexBufferElement_Texture1Tangent
		};
		for(unsigned int i = 0;
			i < static_cast<unsigned int>(sizeof(elements) / sizeof(elements[0]));
			++i)
		{
			const cElementArray* pElement = GetElementArray(elements[i]);
			if(pElement == NULL) continue;
			eVitaGxmForwardMeshSemantic semantic;
			int expectedComponents = 0;
			bool required = false;
			if(!GetForwardElementDescription(elements[i], semantic,
				expectedComponents, required) ||
				pElement->mFormat != eVertexBufferElementFormat_Float ||
				pElement->mlElementNum != expectedComponents)
			{
				Error("[kvgpu-vb] Compile rejected corrupt %s stream "
					"metadata.\n", GetElementName(elements[i]));
				return false;
			}
			(void)required;
			if(pElement->mvValues.empty() ||
				(pElement->mvValues.size() %
					static_cast<size_t>(expectedComponents)) != 0 ||
				pElement->mvValues.size() > UINT32_MAX)
			{
				Error("[kvgpu-vb] Compile rejected %s stream with %lu "
					"values; Float%d vertices must be complete and "
					"non-empty.\n", GetElementName(elements[i]),
					static_cast<unsigned long>(pElement->mvValues.size()),
					expectedComponents);
				return false;
			}
			if(alSourceCount >= alSourceCapacity)
			{
				Error("[kvgpu-vb] Compile rejected more forward streams "
					"than the fixed native ABI can represent.\n");
				return false;
			}
			cVitaGxmForwardMeshElementSource& source =
				apSources[alSourceCount];
			source.mSemantic = semantic;
			source.mpValues = &pElement->mvValues[0];
			size_t valueCount = pElement->mvValues.size();
			if(elements[i] == eVertexBufferElement_Position &&
				mbHasShadowDouble)
				valueCount /= 2;
			source.mlValueCount = static_cast<uint32_t>(valueCount);
			source.mlComponentCount =
				static_cast<uint32_t>(expectedComponents);
			++alSourceCount;
		}
		return true;
	}

	bool cVertexBufferKvGpu::ReportCompileFailure(
		const char* apReason) const
	{
		Error("[kvgpu-vb] Compile rejected buffer %p: %s\n",
			static_cast<const void*>(this), apReason);
		return false;
	}

	bool cVertexBufferKvGpu::HasNativeAllocation() const
	{
		return mNativeMesh.NeedsRetirement();
	}

	bool cVertexBufferKvGpu::CreateTangents()
	{
		if(GetElementArray(eVertexBufferElement_Texture1Tangent) != NULL)
		{
			mbTangents = true;
			return true;
		}
		if(mDrawType != eVertexBufferDrawType_Tri)
			return ReportCompileFailure(
				"tangent generation requires a triangle list.");
		const cElementArray* pPosition =
			GetElementArray(eVertexBufferElement_Position);
		const cElementArray* pNormal =
			GetElementArray(eVertexBufferElement_Normal);
		const cElementArray* pTexture =
			GetElementArray(eVertexBufferElement_Texture0);
		const int vertexCount = GetVertexNum();
		if(pPosition == NULL || pNormal == NULL || pTexture == NULL ||
			pPosition->mFormat != eVertexBufferElementFormat_Float ||
			pNormal->mFormat != eVertexBufferElementFormat_Float ||
			pTexture->mFormat != eVertexBufferElementFormat_Float ||
			pPosition->mlElementNum != 4 || pNormal->mlElementNum != 3 ||
			pTexture->mlElementNum != 3 || vertexCount <= 0 ||
			pNormal->mvValues.size() != static_cast<size_t>(vertexCount) * 3u ||
			pTexture->mvValues.size() != static_cast<size_t>(vertexCount) * 3u ||
			mvIndexArray.empty() || (mvIndexArray.size() % 3u) != 0u)
		{
			return ReportCompileFailure(
				"tangent generation needs Float4 positions, Float3 normals, "
				"Float3 texture coordinates, and triangle indices.");
		}
		for(size_t i = 0; i < mvIndexArray.size(); ++i)
		{
			if(mvIndexArray[i] >= static_cast<unsigned int>(vertexCount))
				return ReportCompileFailure(
					"tangent generation found an out-of-range index.");
		}

		CreateElementArray(eVertexBufferElement_Texture1Tangent,
			eVertexBufferElementFormat_Float, 4);
		cElementArray* pTangent =
			GetElementArray(eVertexBufferElement_Texture1Tangent);
		if(pTangent == NULL) return false;
		pTangent->mvValues.resize(static_cast<size_t>(vertexCount) * 4u);
		if(!cMath::CreateTriTangentVectors(&pTangent->mvValues[0],
			&mvIndexArray[0], static_cast<int>(mvIndexArray.size()),
			&pPosition->mvValues[0], pPosition->mlElementNum,
			&pTexture->mvValues[0], &pNormal->mvValues[0], vertexCount))
		{
			return ReportCompileFailure("tangent generation failed.");
		}
		mbTangents = true;
		return true;
	}

	bool cVertexBufferKvGpu::RebuildPackedData(
		tVertexElementFlag aTypes, bool abIndices, bool abFullRebuild)
	{
		if(mlPackedRevision == mlSourceRevision &&
			!mvPackedVertices.empty() && !mvPackedIndices.empty())
			return true;

		cVitaGxmForwardMeshElementSource
			sources[eVitaGxmForwardMeshSemantic_Count];
		unsigned int sourceCount = 0;
		if(!BuildForwardSources(sources,
			static_cast<unsigned int>(eVitaGxmForwardMeshSemantic_Count),
			sourceCount) || sourceCount == 0)
			return ReportCompileFailure("no valid position stream is available.");
		cVitaGxmForwardMeshLayout layout;
		if(!VitaGxmTryBuildForwardMeshLayout(sources,
			static_cast<uint32_t>(sourceCount), layout))
		{
			return ReportCompileFailure(
				"forward streams disagree in count, width, or required semantics.");
		}

		if(mvIndexArray.empty() || mvIndexArray.size() > UINT32_MAX)
			return ReportCompileFailure("an indexed primitive list is required.");
		eVitaGxmPrimitiveTopology topology;
		if(!GetPrimitiveTopology(mDrawType, topology))
			return ReportCompileFailure(
				"only triangle and quad lists are supported.");
		uint32_t canonicalCount = 0;
		if(!VitaGxmTryCanonicalPrimitiveIndexCount(topology,
			static_cast<uint32_t>(mvIndexArray.size()), canonicalCount) ||
			canonicalCount == 0 ||
			canonicalCount > kVitaGxmMaximumStaticMeshIndices)
			return ReportCompileFailure("the canonical index list is too large.");

		const bool vertexLayoutChanged =
			mvPackedVertices.size() != layout.mlVertexCount;
		const bool rebuildAllVertices = abFullRebuild || vertexLayoutChanged;
		if(vertexLayoutChanged)
			mvPackedVertices.resize(layout.mlVertexCount);
		if(rebuildAllVertices)
		{
			if(!VitaGxmTryPackForwardMeshVertices(sources,
				static_cast<uint32_t>(sourceCount), layout,
				&mvPackedVertices[0],
				static_cast<uint32_t>(mvPackedVertices.size())))
				return ReportCompileFailure("forward vertex packing failed.");
		}
		else
		{
			// The packed ABI is interleaved, but UpdateData identifies exactly
			// which source streams changed. Update only those fields in place so
			// animation does not rebuild or reallocate unchanged attributes.
			for(unsigned int semantic = 0;
				semantic < static_cast<unsigned int>(
					eVitaGxmForwardMeshSemantic_Count); ++semantic)
			{
				cVitaGxmForwardMeshSemanticPolicy policy;
				const eVitaGxmForwardMeshSemantic semanticType =
					static_cast<eVitaGxmForwardMeshSemantic>(semantic);
				if(!VitaGxmGetForwardMeshSemanticPolicy(semanticType, policy))
					return ReportCompileFailure(
						"a forward semantic has no native ABI policy.");
				tVertexElementFlag semanticFlag = 0;
				switch(semanticType)
				{
				case eVitaGxmForwardMeshSemantic_Position:
					semanticFlag = eVertexElementFlag_Position; break;
				case eVitaGxmForwardMeshSemantic_Normal:
					semanticFlag = eVertexElementFlag_Normal; break;
				case eVitaGxmForwardMeshSemantic_Color:
					semanticFlag = eVertexElementFlag_Color0; break;
				case eVitaGxmForwardMeshSemantic_TexCoord:
					semanticFlag = eVertexElementFlag_Texture0; break;
				case eVitaGxmForwardMeshSemantic_Tangent:
					semanticFlag = eVertexElementFlag_Texture1; break;
				default: break;
				}
				if((aTypes & semanticFlag) == 0) continue;

				const int32_t sourceIndex =
					layout.mlSourceElement[semantic];
				for(uint32_t vertex = 0; vertex < layout.mlVertexCount;
					++vertex)
				{
					float* pDestination = reinterpret_cast<float*>(
						reinterpret_cast<unsigned char*>(
							&mvPackedVertices[vertex]) + policy.mlOffset);
					if(sourceIndex >= 0)
					{
						const cVitaGxmForwardMeshElementSource& source =
							sources[sourceIndex];
						for(uint32_t component = 0;
							component < policy.mlComponentCount; ++component)
							pDestination[component] = source.mpValues[
								vertex * policy.mlComponentCount + component];
					}
					else
					{
						for(uint32_t component = 0;
							component < policy.mlComponentCount; ++component)
							pDestination[component] = 0.0f;
						if(semanticType == eVitaGxmForwardMeshSemantic_Normal)
							pDestination[2] = 1.0f;
						else if(semanticType ==
							eVitaGxmForwardMeshSemantic_Color)
						{
							for(uint32_t component = 0; component < 4;
								++component) pDestination[component] = 1.0f;
						}
						else if(semanticType ==
							eVitaGxmForwardMeshSemantic_Tangent)
						{
							pDestination[0] = 1.0f;
							pDestination[3] = 1.0f;
						}
					}
				}
			}
		}

		const bool rebuildIndices = abFullRebuild || abIndices ||
			vertexLayoutChanged || mvPackedIndices.size() != canonicalCount;
		if(rebuildIndices)
		{
			mvPackedIndices.resize(canonicalCount);
			if(!VitaGxmTryConvertPrimitiveIndicesToU16(topology,
				&mvIndexArray[0], static_cast<uint32_t>(mvIndexArray.size()),
				layout.mlVertexCount, &mvPackedIndices[0], canonicalCount))
				return ReportCompileFailure(
					"a source index or primitive is outside the native range.");
		}
		mlPackedRevision = mlSourceRevision;
		return true;
	}

	void cVertexBufferKvGpu::ReleaseStaticPackedStaging()
	{
		// CreateForwardMesh copies both packed streams into owned, mapped GXM
		// storage. While the persistent mesh is selected, Draw and every native
		// preview getter read mNativeMesh rather than these staging vectors.
		// Keep the semantic arrays and mvIndexArray as the source of truth: a later
		// mutation advances the revision and RebuildPackedData recreates both
		// staging streams before the buffer switches to transient upload.
		std::vector<cVitaGxmForwardVertex>().swap(mvPackedVertices);
		std::vector<uint16_t>().swap(mvPackedIndices);
	}

	bool cVertexBufferKvGpu::UploadStaticData()
	{
		if(mType != eVertexBufferType_Hardware ||
			mUsageType != eVertexBufferUsageType_Static)
		{
			mbUseTransientUpload = true;
			return true;
		}
		// A previously submitted persistent allocation cannot be overwritten or
		// retired without a GPU wait. Keep it alive and rename this revision from
		// the per-frame transient arena instead.
		if(HasNativeAllocation())
		{
			mbUseTransientUpload = true;
			return true;
		}
		if(mpContext->IsFrameActive())
		{
			mbUseTransientUpload = true;
			return true;
		}
		if(!mpContext->CreateForwardMesh(mNativeMesh, &mvPackedVertices[0],
			static_cast<unsigned int>(mvPackedVertices.size()),
			&mvPackedIndices[0],
			static_cast<unsigned int>(mvPackedIndices.size())))
		{
			Error("[kvgpu-vb] CreateForwardMesh failed for buffer %p: "
				"%s (0x%08X); CPU data remains available for retry.\n",
				static_cast<void*>(this), mpContext->GetLastError(),
				static_cast<unsigned int>(mpContext->GetLastErrorCode()));
			return false;
		}
		mbUseTransientUpload = false;
		ReleaseStaticPackedStaging();
		return true;
	}

	bool cVertexBufferKvGpu::Compile(tVertexCompileFlag aFlags)
	{
		if(mbCpuVertexSourceReleased)
			return ReportCompileFailure(
				"an immutable combined mesh cannot be recompiled after releasing its CPU vertices.");
		if((aFlags & ~static_cast<tVertexCompileFlag>(
			eVertexCompileFlag_CreateTangents)) != 0)
			return ReportCompileFailure("unknown compile flags were requested.");
		if(mbRejectedInput)
			return ReportCompileFailure("an earlier CPU input operation was rejected.");
		if((mType != eVertexBufferType_Hardware &&
			mType != eVertexBufferType_Software) ||
			(mUsageType != eVertexBufferUsageType_Static &&
			 mUsageType != eVertexBufferUsageType_Dynamic &&
			 mUsageType != eVertexBufferUsageType_Stream) ||
			(mDrawType != eVertexBufferDrawType_Tri &&
			 mDrawType != eVertexBufferDrawType_Quad))
			return ReportCompileFailure("unsupported buffer type, usage, or topology.");
		if(mpGraphics == NULL || mpContext == NULL ||
			!mpContext->IsInitialized())
			return ReportCompileFailure("no initialized native GXM owner is available.");
		if((aFlags & eVertexCompileFlag_CreateTangents) != 0 &&
			!CreateTangents())
			return false;
		if(!RebuildPackedData(mVertexFlags, true, true)) return false;
		if(!UploadStaticData()) return false;
		mbCompiled = true;
		return true;
	}

	bool cVertexBufferKvGpu::CompileStaticCacheData(
		const unsigned char* apPackedVertices, uint32_t alVertexCount,
		uint32_t alVertexByteSize, const unsigned char* apPackedIndices,
		uint32_t alIndexCount, uint32_t alIndexByteSize)
	{
		if(mType != eVertexBufferType_Hardware ||
			mUsageType != eVertexBufferUsageType_Static ||
			mDrawType != eVertexBufferDrawType_Tri)
			return ReportCompileFailure(
				"packed cache import requires a static hardware triangle mesh.");
		if(mpGraphics == NULL || mpContext == NULL ||
			!mpContext->IsInitialized())
			return ReportCompileFailure(
				"no initialized native GXM owner is available for cache import.");
		if(mbCompiled || mbRejectedInput || mbHasShadowDouble ||
			mbUseTransientUpload || mbCpuVertexSourceReleased ||
			HasNativeAllocation() || mVertexFlags != 0 ||
			!mvIndexArray.empty() || !mvPackedVertices.empty() ||
			!mvPackedIndices.empty())
			return ReportCompileFailure(
				"packed cache import requires a fresh vertex buffer.");
		for(int element = 0; element < eVertexBufferElement_LastEnum; ++element)
		{
			if(mvElements[element].mbPresent ||
				!mvElements[element].mvValues.empty())
				return ReportCompileFailure(
					"packed cache import found an existing CPU stream.");
		}

		uint32_t expectedVertexBytes = 0;
		uint32_t expectedIndexBytes = 0;
		if(!VitaGxmTryStaticMeshLayout(alVertexCount, alIndexCount,
			kVitaGxmForwardVertexStride, expectedVertexBytes,
			expectedIndexBytes) || expectedVertexBytes != alVertexByteSize ||
			expectedIndexBytes != alIndexByteSize)
			return ReportCompileFailure("packed cache layout is invalid.");

		// Every allocation and all source validation happen in local staging.
		// The vertex-buffer object is untouched unless the persistent native copy
		// succeeds, so a rejected/corrupt cache remains a clean delete-and-fallback.
		tFloatVec positions(static_cast<size_t>(alVertexCount) * 4u);
		tUIntVec cpuIndices(static_cast<size_t>(alIndexCount));
		cVitaStaticCacheStaging staging(alVertexByteSize, alIndexByteSize);
		if(!staging.IsValid())
			return ReportCompileFailure("packed cache staging allocation failed.");
		if(!VitaMapCacheCopyPackedStaticMeshCpuData(apPackedVertices,
			alVertexByteSize, alVertexCount, kVitaGxmForwardVertexStride,
			apPackedIndices, alIndexByteSize, alIndexCount, &positions[0],
			positions.size(), staging.mpIndices, alIndexCount, &cpuIndices[0],
			cpuIndices.size()))
			return ReportCompileFailure("packed cache streams are invalid.");
		memcpy(staging.mpVertices, apPackedVertices, alVertexByteSize);

		if(!mpContext->CreateForwardMesh(mNativeMesh, staging.mpVertices,
			alVertexCount, staging.mpIndices, alIndexCount))
		{
			Error("[kvgpu-vb] CreateForwardMesh failed for packed cache "
				"buffer %p: %s (0x%08X); no CPU state was committed.\n",
				static_cast<void*>(this), mpContext->GetLastError(),
				static_cast<unsigned int>(mpContext->GetLastErrorCode()));
			return false;
		}

		const eVertexBufferElement elements[5] = {
			eVertexBufferElement_Position,
			eVertexBufferElement_Normal,
			eVertexBufferElement_Color0,
			eVertexBufferElement_Texture0,
			eVertexBufferElement_Texture1Tangent
		};
		const int components[5] = { 4, 3, 4, 3, 4 };
		for(int element = 0; element < 5; ++element)
		{
			cElementArray& array = mvElements[elements[element]];
			array.mbPresent = true;
			array.mType = elements[element];
			array.mFormat = eVertexBufferElementFormat_Float;
			array.mlElementNum = components[element];
			array.mlProgramVarIndex = 0;
			mVertexFlags |= GetVertexElementFlagFromEnum(elements[element]);
		}
		mvElements[eVertexBufferElement_Position].mvValues.swap(positions);
		mvIndexArray.swap(cpuIndices);
		mbTangents = true;
		mbUseTransientUpload = false;
		mlPackedRevision = mlSourceRevision;
		mbCompiled = true;
		return true;
	}

	//-----------------------------------------------------------------------

	void cVertexBufferKvGpu::ReportUnsupported(
		const char* apOperation) const
	{
		Warning("[kvgpu-vb] %s is not supported by the native-GXM "
			"vertex-buffer bridge.\n", apOperation);
	}

	void cVertexBufferKvGpu::UpdateData(
		tVertexElementFlag aTypes, bool abIndices)
	{
		if(aTypes == 0 && !abIndices) return;
		if(mbCpuVertexSourceReleased)
		{
			Error("[kvgpu-vb] UpdateData rejected for immutable combined "
				"mesh %p.\n", static_cast<void*>(this));
			return;
		}
		AdvanceSourceRevision();
		if(!RebuildPackedData(aTypes, abIndices, false))
		{
			mbCompiled = false;
			Error("[kvgpu-vb] UpdateData could not repack buffer %p.\n",
				static_cast<void*>(this));
			return;
		}
		// Never overwrite a persistent allocation that a prior scene may still
		// reference. Updated data is renamed when Draw() allocates its current
		// display-slot slice.
		mbUseTransientUpload = true;
		mbCompiled = true;
	}

	void cVertexBufferKvGpu::CreateShadowDouble(bool abUpdateData)
	{
		if(mbHasShadowDouble) return;
		cElementArray* pPosition =
			GetElementArray(eVertexBufferElement_Position);
		if(pPosition == NULL || pPosition->mFormat !=
			eVertexBufferElementFormat_Float ||
			pPosition->mlElementNum != 4 || pPosition->mvValues.empty())
		{
			Error("[kvgpu-vb] CreateShadowDouble needs Float4 positions.\n");
			return;
		}
		const size_t originalSize = pPosition->mvValues.size();
		if(originalSize > static_cast<size_t>(
			kVitaGxmMaximumStaticMeshVertices) * 4u)
		{
			Error("[kvgpu-vb] CreateShadowDouble exceeds the native limit.\n");
			return;
		}
		pPosition->mvValues.resize(originalSize * 2u);
		std::copy(pPosition->mvValues.begin(),
			pPosition->mvValues.begin() + originalSize,
			pPosition->mvValues.begin() + originalSize);
		const size_t vertexCount = originalSize / 4u;
		for(size_t i = 0; i < vertexCount; ++i)
			pPosition->mvValues[originalSize + i * 4u + 3u] = 0.0f;
		mbHasShadowDouble = true;
		mbCompiled = false;
		if(abUpdateData)
			UpdateData(eVertexElementFlag_Position, false);
	}

	void cVertexBufferKvGpu::Transform(const cMatrixf& a_mtxTransform)
	{
		cElementArray* pPosition =
			GetElementArray(eVertexBufferElement_Position);
		if(pPosition == NULL || pPosition->mFormat !=
			eVertexBufferElementFormat_Float ||
			pPosition->mlElementNum < 3 || pPosition->mvValues.empty())
		{
			Warning("[kvgpu-vb] Transform needs Float3/Float4 positions.\n");
			return;
		}
		cElementArray* pNormal =
			GetElementArray(eVertexBufferElement_Normal);
		cElementArray* pTangent =
			GetElementArray(eVertexBufferElement_Texture1Tangent);
		const int vertexCount = GetVertexNum();
		const cMatrixf rotation = a_mtxTransform.GetRotation();
		const cMatrixf normalRotation =
			cMath::MatrixInverse(rotation).GetTranspose();
		for(int i = 0; i < vertexCount; ++i)
		{
			float* pValue = &pPosition->mvValues[
				static_cast<size_t>(i) * pPosition->mlElementNum];
			const cVector3f position = cMath::MatrixMul(a_mtxTransform,
				cVector3f(pValue[0], pValue[1], pValue[2]));
			pValue[0] = position.x;
			pValue[1] = position.y;
			pValue[2] = position.z;
			if(mbHasShadowDouble)
			{
				float* pShadow = &pPosition->mvValues[
					static_cast<size_t>(vertexCount + i) *
					pPosition->mlElementNum];
				pShadow[0] = position.x;
				pShadow[1] = position.y;
				pShadow[2] = position.z;
			}
			if(pNormal != NULL && pNormal->mvValues.size() >=
				static_cast<size_t>(i + 1) * pNormal->mlElementNum)
			{
				float* pNormalValue = &pNormal->mvValues[
					static_cast<size_t>(i) * pNormal->mlElementNum];
				cVector3f normal = cMath::MatrixMul3x3(normalRotation,
					cVector3f(pNormalValue[0], pNormalValue[1],
						pNormalValue[2]));
				normal.Normalize();
				pNormalValue[0] = normal.x;
				pNormalValue[1] = normal.y;
				pNormalValue[2] = normal.z;
			}
			if(pTangent != NULL && pTangent->mvValues.size() >=
				static_cast<size_t>(i + 1) * pTangent->mlElementNum)
			{
				float* pTangentValue = &pTangent->mvValues[
					static_cast<size_t>(i) * pTangent->mlElementNum];
				cVector3f tangent = cMath::MatrixMul3x3(rotation,
					cVector3f(pTangentValue[0], pTangentValue[1],
						pTangentValue[2]));
				tangent.Normalize();
				pTangentValue[0] = tangent.x;
				pTangentValue[1] = tangent.y;
				pTangentValue[2] = tangent.z;
			}
		}
		tVertexElementFlag updated = eVertexElementFlag_Position;
		if(pNormal != NULL) updated |= eVertexElementFlag_Normal;
		if(pTangent != NULL) updated |= eVertexElementFlag_Texture1;
		UpdateData(updated, false);
	}

	unsigned int cVertexBufferKvGpu::GetDrawIndexCount() const
	{
		eVitaGxmPrimitiveTopology topology;
		if(!GetPrimitiveTopology(mDrawType, topology)) return 0;
		const uint32_t sourceCount = mlElementNum < 0
			? static_cast<uint32_t>(mvIndexArray.size())
			: static_cast<uint32_t>(mlElementNum);
		if(!VitaGxmPrimitiveSourcePrefixIsValid(topology, sourceCount,
			static_cast<uint32_t>(mvIndexArray.size())))
			return 0;
		uint32_t canonicalCount = 0;
		return VitaGxmTryCanonicalPrimitiveIndexCount(topology, sourceCount,
			canonicalCount) ? canonicalCount : 0;
	}

	void cVertexBufferKvGpu::Draw(eVertexBufferDrawType aDrawType)
	{
		if(!IsCompiled() || mpGraphics == NULL)
		{
			ReportUnsupported("Draw before successful Compile");
			return;
		}
		const eVertexBufferDrawType drawType =
			aDrawType == eVertexBufferDrawType_LastEnum ? mDrawType : aDrawType;
		if(drawType != mDrawType)
		{
			ReportUnsupported("Draw topology override");
			return;
		}
		const unsigned int indexCount = GetDrawIndexCount();
		if(indexCount == 0)
		{
			if(mlElementNum != 0)
				ReportUnsupported("Draw with an invalid element prefix");
			return;
		}
		if(!mbUseTransientUpload && mNativeMesh.IsValid())
		{
			(void)mpGraphics->DrawForwardMesh(mNativeMesh, indexCount,
				eVertexBufferDrawType_Tri);
			return;
		}
		eVitaGxmPrimitiveTopology topology;
		const uint32_t sourceCount = mlElementNum < 0
			? static_cast<uint32_t>(mvIndexArray.size())
			: static_cast<uint32_t>(mlElementNum);
		uint32_t referencedVertexCount = 0;
		if(!GetPrimitiveTopology(mDrawType, topology) ||
			!VitaGxmTryGetPrimitiveReferencedVertexCount(topology,
				&mvIndexArray[0], sourceCount,
				static_cast<uint32_t>(mvPackedVertices.size()),
				referencedVertexCount) || referencedVertexCount == 0)
		{
			ReportUnsupported("Draw with invalid vertex references");
			return;
		}
		// A transient pointer may be reused only with a unique logical-frame
		// identity. IsFrameActive/scene count cannot distinguish consecutive
		// frames when a clear opened the next scene before this draw, so keep the
		// current per-draw upload until the context exposes such a token.
		(void)mpGraphics->DrawForwardMeshTransient(
			&mvPackedVertices[0],
			referencedVertexCount,
			&mvPackedIndices[0], indexCount, eVertexBufferDrawType_Tri);
	}

	void cVertexBufferKvGpu::DrawIndices(unsigned int* apIndices,
		int alCount, eVertexBufferDrawType aDrawType)
	{
		(void)apIndices;
		(void)alCount;
		(void)aDrawType;
		ReportUnsupported("DrawIndices subset");
	}

	void cVertexBufferKvGpu::Bind()
	{
		// GXM vertex stream state is submitted atomically by Draw().
	}

	void cVertexBufferKvGpu::UnBind()
	{
		// GXM vertex stream state is submitted atomically by Draw().
	}

	iVertexBuffer* cVertexBufferKvGpu::CreateCopy(
		eVertexBufferType aType, eVertexBufferUsageType aUsageType,
		tVertexElementFlag alVtxToCopy)
	{
		if(mbCpuVertexSourceReleased)
		{
			Error("[kvgpu-vb] CreateCopy rejected for immutable combined "
				"mesh %p.\n", static_cast<void*>(this));
			return NULL;
		}
		if(alVtxToCopy == eFlagBit_All) alVtxToCopy = mVertexFlags;
		cVertexBufferKvGpu* pCopy = new cVertexBufferKvGpu(
			mpGraphics, aType, mDrawType, aUsageType,
			GetVertexNum(), GetIndexNum());
		for(int element = 0; element < eVertexBufferElement_LastEnum;
			++element)
		{
			const cElementArray& source = mvElements[element];
			if(!source.mbPresent ||
				(GetVertexElementFlagFromEnum(source.mType) & alVtxToCopy) == 0)
				continue;
			pCopy->CreateElementArray(source.mType, source.mFormat,
				source.mlElementNum, source.mlProgramVarIndex);
			cElementArray* pDestination =
				pCopy->GetElementArray(source.mType);
			if(pDestination != NULL)
				pDestination->mvValues = source.mvValues;
		}
		pCopy->mvIndexArray = mvIndexArray;
		pCopy->mbTangents = mbTangents &&
			pCopy->GetElementArray(
				eVertexBufferElement_Texture1Tangent) != NULL;
		pCopy->mbHasShadowDouble = mbHasShadowDouble &&
			pCopy->GetElementArray(eVertexBufferElement_Position) != NULL;
		pCopy->mlElementNum = mlElementNum;
		if(!pCopy->Compile(0))
		{
			delete pCopy;
			return NULL;
		}
		return pCopy;
	}

	cBoundingVolume cVertexBufferKvGpu::CreateBoundingVolume()
	{
		cBoundingVolume volume;
		cElementArray* pPosition =
			GetElementArray(eVertexBufferElement_Position);
		if(pPosition == NULL || pPosition->mFormat !=
			eVertexBufferElementFormat_Float ||
			pPosition->mlElementNum < 3 || pPosition->mvValues.empty())
		{
			Warning("[kvgpu-vb] Cannot create a bounding volume without "
				"Float3/Float4 positions.\n");
			return volume;
		}
		volume.AddArrayPoints(&pPosition->mvValues[0], GetVertexNum());
		volume.CreateFromPoints(pPosition->mlElementNum);
		return volume;
	}

	//-----------------------------------------------------------------------

	int cVertexBufferKvGpu::GetElementNum(
		eVertexBufferElement aElement)
	{
		const cElementArray* pElement = GetElementArray(aElement);
		return pElement != NULL ? pElement->mlElementNum : 0;
	}

	eVertexBufferElementFormat cVertexBufferKvGpu::GetElementFormat(
		eVertexBufferElement aElement)
	{
		const cElementArray* pElement = GetElementArray(aElement);
		return pElement != NULL ? pElement->mFormat :
			eVertexBufferElementFormat_LastEnum;
	}

	int cVertexBufferKvGpu::GetElementProgramVarIndex(
		eVertexBufferElement aElement)
	{
		const cElementArray* pElement = GetElementArray(aElement);
		return pElement != NULL ? pElement->mlProgramVarIndex : 0;
	}

	float* cVertexBufferKvGpu::GetFloatArray(
		eVertexBufferElement aElement)
	{
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL || pElement->mvValues.empty()) return NULL;
		return &pElement->mvValues[0];
	}

	int* cVertexBufferKvGpu::GetIntArray(eVertexBufferElement aElement)
	{
		(void)aElement;
		return NULL;
	}

	unsigned char* cVertexBufferKvGpu::GetByteArray(
		eVertexBufferElement aElement)
	{
		(void)aElement;
		return NULL;
	}

	unsigned int* cVertexBufferKvGpu::GetIndices()
	{
		return mvIndexArray.empty() ? NULL : &mvIndexArray[0];
	}

	int cVertexBufferKvGpu::GetVertexNum()
	{
		if(mbCpuVertexSourceReleased && mNativeMesh.IsValid())
			return static_cast<int>(mNativeMesh.GetVertexCount());
		const cElementArray* pPosition =
			GetElementArray(eVertexBufferElement_Position);
		if(pPosition == NULL || pPosition->mlElementNum <= 0) return 0;
		int vertexCount = static_cast<int>(pPosition->mvValues.size() /
			static_cast<size_t>(pPosition->mlElementNum));
		return mbHasShadowDouble ? vertexCount / 2 : vertexCount;
	}

	int cVertexBufferKvGpu::GetIndexNum()
	{
		return static_cast<int>(mvIndexArray.size());
	}

	void cVertexBufferKvGpu::ResizeArray(
		eVertexBufferElement aElement, int alSize)
	{
		if(!CanMutate("ResizeArray")) return;
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL || alSize < 0)
		{
			Error("[kvgpu-vb] ResizeArray rejected %s size %d.\n",
				GetElementName(aElement), alSize);
			mbRejectedInput = true;
			return;
		}
		const size_t maximumValues =
			static_cast<size_t>(kVitaGxmMaximumStaticMeshVertices) *
			static_cast<size_t>(pElement->mlElementNum);
		if(static_cast<size_t>(alSize) > maximumValues)
		{
			Error("[kvgpu-vb] ResizeArray rejected %s size %d beyond "
				"the native vertex limit.\n", GetElementName(aElement), alSize);
			mbRejectedInput = true;
			return;
		}
		pElement->mvValues.resize(static_cast<size_t>(alSize));
	}

	void cVertexBufferKvGpu::ResizeIndices(int alSize)
	{
		if(!CanMutate("ResizeIndices")) return;
		if(alSize < 0 || static_cast<unsigned int>(alSize) >
			kVitaGxmMaximumStaticMeshIndices)
		{
			Error("[kvgpu-vb] ResizeIndices rejected size %d.\n",
				alSize);
			mbRejectedInput = true;
			return;
		}
		mvIndexArray.resize(static_cast<size_t>(alSize));
	}

	//-----------------------------------------------------------------------

	const cKvGpuMesh*
	cVertexBufferKvGpu::GetNativeMesh() const
	{
		return IsCompiled() && !mbUseTransientUpload &&
			mNativeMesh.IsValid()
			? &mNativeMesh : NULL;
	}

	const cVitaGxmForwardVertex*
	cVertexBufferKvGpu::GetNativeVertices() const
	{
		if(!IsCompiled()) return NULL;
		return !mbUseTransientUpload && mNativeMesh.IsValid()
			? mNativeMesh.GetVertices() :
			(mvPackedVertices.empty() ? NULL : &mvPackedVertices[0]);
	}

	const uint16_t* cVertexBufferKvGpu::GetNativeIndices() const
	{
		if(!IsCompiled()) return NULL;
		return !mbUseTransientUpload && mNativeMesh.IsValid()
			? mNativeMesh.GetIndices() :
			(mvPackedIndices.empty() ? NULL : &mvPackedIndices[0]);
	}

	unsigned int
	cVertexBufferKvGpu::GetNativeVertexCount() const
	{
		if(!IsCompiled()) return 0;
		return !mbUseTransientUpload && mNativeMesh.IsValid()
			? mNativeMesh.GetVertexCount() :
			static_cast<unsigned int>(mvPackedVertices.size());
	}

	unsigned int
	cVertexBufferKvGpu::GetNativeIndexCount() const
	{
		if(!IsCompiled()) return 0;
		return !mbUseTransientUpload && mNativeMesh.IsValid()
			? mNativeMesh.GetIndexCount() :
			static_cast<unsigned int>(mvPackedIndices.size());
	}

	bool cVertexBufferKvGpu::IsCompiled() const
	{
		return mbCompiled && mlPackedRevision == mlSourceRevision &&
			(mNativeMesh.IsValid() ||
			 (!mvPackedVertices.empty() && !mvPackedIndices.empty()));
	}

	bool cVertexBufferKvGpu::ReleaseStaticCpuVertexData()
	{
		if(mbCpuVertexSourceReleased) return true;
		if(mType != eVertexBufferType_Hardware ||
			mUsageType != eVertexBufferUsageType_Static ||
			!IsCompiled() || mbUseTransientUpload ||
			!mNativeMesh.IsValid())
		{
			return false;
		}

		for(int element = 0; element < eVertexBufferElement_LastEnum;
			++element)
		{
			tFloatVec empty;
			mvElements[element].mvValues.swap(empty);
		}
		mbCpuVertexSourceReleased = true;
		return true;
	}
}

#endif // HPL2_FORWARD_RENDERER
