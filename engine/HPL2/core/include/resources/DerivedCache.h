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

#ifndef HPL_DERIVED_CACHE_H
#define HPL_DERIVED_CACHE_H

#include "system/SystemTypes.h"

namespace hpl {

	/**
	 * Where a file that the engine derives from asSource (a prepared map, mesh
	 * or path network) is kept: on Linux in $XDG_CACHE_HOME/hpl2 or
	 * ~/.cache/hpl2, so nothing is ever written into the game's own folder. The
	 * name covers path, size and time of the source; another source file gives
	 * another name. Empty when there is no such folder or no source.
	 */
	tWString GetDerivedCacheFile(const tWString& asSource, const tString& asKind);
}
#endif // HPL_DERIVED_CACHE_H
