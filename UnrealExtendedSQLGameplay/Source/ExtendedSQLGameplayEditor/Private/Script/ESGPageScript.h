// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESGValue.h"

namespace ESG::Page
{
	/** Runs the page's script from the top. Host gives what a browser would bring, by name. */
	void StartScript(TFunctionRef<FVal(const TCHAR*)> Host);
	void StopScript();
	/** A variable at the top of the page's script. */
	FVal GlobalOf(FStringView Name);
	/** Names the version of the page that this window was made from. */
	const TCHAR* PageStamp();
}
