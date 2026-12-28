// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESG { struct FWakePage; }
namespace ESG::Economy
{
	/** The first tick at which an open offer lapses, or -1. */
	int64 NextExpiry(const FJsonObject& Root);
	/** Lapse due offers in order of their deadline and give their reservations back. One that cannot
	 * be released keeps its reservation and the reason, and no longer stops the others. */
	bool ExpireDue(FWakePage& Page, int64 Through);
}
