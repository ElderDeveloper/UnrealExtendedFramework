// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "../Script/ESGValue.h"

namespace ESG::Page
{
	/** What the page calls SQL: an object whose Database makes a private copy of a file, as sql.js does in the browser. */
	FVal MakeSqlite();
}
