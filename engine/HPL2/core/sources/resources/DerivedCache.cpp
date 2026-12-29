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

#include "resources/DerivedCache.h"

#if defined(__linux__) && !defined(__ANDROID__) && !defined(HPL2_VITA)
#include "system/String.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#endif

namespace hpl {

#if defined(__linux__) && !defined(__ANDROID__) && !defined(HPL2_VITA)
	namespace {
		// Existing or new folder with a slash at the end, empty if impossible.
		tString CacheFolder()
		{
			tString sFolder;
			const char* pCache = getenv("XDG_CACHE_HOME");
			const char* pHome = getenv("HOME");
			if(pCache && pCache[0] == '/') sFolder = pCache;
			else if(pHome && pHome[0] == '/')
			{
				sFolder = tString(pHome) + "/.cache";
			}
			else return "";
			mkdir(sFolder.c_str(), 0700);
			sFolder += "/hpl2";
			mkdir(sFolder.c_str(), 0700);
			struct stat info;
			if(stat(sFolder.c_str(), &info) != 0 || !S_ISDIR(info.st_mode)) return "";
			return sFolder + "/";
		}
	}

	tWString GetDerivedCacheFile(const tWString& asSource, const tString& asKind)
	{
		static const tString sFolder = CacheFolder();
		struct stat info;
		const tString sSource = cString::To8Char(asSource);
		if(sFolder.empty() || stat(sSource.c_str(), &info) != 0) return _W("");
		char vPath[PATH_MAX];
		const tString sPath = realpath(sSource.c_str(), vPath) ? vPath : sSource;

		// FNV-1a
		unsigned long long lHash = 14695981039346656037ull;
		for(size_t i = 0; i < sPath.size(); ++i) lHash = (lHash ^ static_cast<unsigned char>(sPath[i])) * 1099511628211ull;
		char vName[96];
		snprintf(vName, sizeof(vName), "%016llx-%llx-%llx%09lx.", lHash, static_cast<unsigned long long>(info.st_size),
			static_cast<unsigned long long>(info.st_mtim.tv_sec), static_cast<unsigned long>(info.st_mtim.tv_nsec));
		return cString::To16Char(sFolder + vName + asKind);
	}
#else
	tWString GetDerivedCacheFile(const tWString&, const tString&) { return _W(""); }
#endif
}
