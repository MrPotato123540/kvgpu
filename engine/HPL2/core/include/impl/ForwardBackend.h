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


#ifndef HPL_FORWARD_BACKEND_H
#define HPL_FORWARD_BACKEND_H

// Names the graphics classes behind the forward renderer. The renderer uses
// only the members both backends share:
//   cForwardLowLevelGraphics::FinalizeShaderCatalogStartup()
//   cForwardTexture::IsValidForPreview()
#if defined(HPL2_VITA)
#include "impl/LowLevelGraphicsVitaGxm.h"
#include "impl/TextureVitaGxm.h"
#include "impl/VertexBufferVitaGxm.h"
namespace hpl {
	typedef cLowLevelGraphicsVitaGxm cForwardLowLevelGraphics;
	typedef cTextureVitaGxm cForwardTexture;
}
#else
#include "impl/LowLevelGraphicsKvGpu.h"
#include "impl/ResourcesKvGpu.h"
namespace hpl {
	typedef cLowLevelGraphicsKvGpu cForwardLowLevelGraphics;
	typedef cTextureKvGpu cForwardTexture;
}
#endif

#endif // HPL_FORWARD_BACKEND_H
