// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EAReports.h"

namespace ExtendedAnalytics
{
    struct FExport
    {
        std::string Text, Error;
        std::set<std::string> Fields; // field preview, no values
        std::size_t Rows = 0, OmittedFields = 0, ExcludedLegacy = 0;
    };

    // Return bytes only. The caller owns the destination and explicit export confirmation.
    FExport ExportCsv(const FReport& Report);
    FExport ExportJsonl(const FSnapshot& Data, const FReport& Report, const FPolicy& Policy = {});
}
