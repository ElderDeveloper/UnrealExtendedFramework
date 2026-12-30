// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EASessionTypes.h"

namespace ExtendedAnalytics
{
    bool ValidMapping(const FPolicy& Policy);
    // One physical UTF-8 line, without LF. No source text survives a rejected row.
    // IgnoredFields counts excluded members on successful rows only.
    EReadError ReadEvent(std::string_view Line, const FPolicy& Policy, FEvent& Out, std::size_t& IgnoredFields);
}
