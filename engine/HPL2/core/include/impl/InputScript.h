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


#ifndef HPL_INPUT_SCRIPT_H
#define HPL_INPUT_SCRIPT_H

namespace hpl {
	/**
	 * Replays input for tests on machines without a keyboard and mouse. The file
	 * in KVGPU_INPUT_SCRIPT holds lines of "UPDATE KEY", for example "120 Down",
	 * "UPDATE Move X Y" (pixels) and "UPDATE Click"; key names are SDL's. Events go through SDL's queue like real ones. Call
	 * once per input update, before the queue is read.
	 */
	void InputScriptUpdate();
	/// True when a script is given; the GUI then logs which widget has the focus.
	bool InputScriptIsActive();
}
#endif // HPL_INPUT_SCRIPT_H
