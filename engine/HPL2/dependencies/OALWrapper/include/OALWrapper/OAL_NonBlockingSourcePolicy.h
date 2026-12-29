/*
 * Copyright 2007-2010 (C) - Frictional Games
 *
 * This file is part of OALWrapper
 *
 * For conditions of distribution and use, see copyright notice in LICENSE
 */
#ifndef _OAL_NONBLOCKINGSOURCEPOLICY_H
#define _OAL_NONBLOCKINGSOURCEPOLICY_H

// A contended status query must defer channel teardown. Treating an unknown
// source as stopped can destroy its stream while the updater is servicing it.
inline bool OAL_ResolveNonBlockingIsPlaying(bool abStateKnown, bool abIsPlaying)
{
	return abStateKnown ? abIsPlaying : true;
}

#endif
