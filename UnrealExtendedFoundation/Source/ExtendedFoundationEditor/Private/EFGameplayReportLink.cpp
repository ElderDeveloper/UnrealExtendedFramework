// Copyright Moon Punch Games. All Rights Reserved.

#include "EFGameplayReportLink.h"

EFGameplayReportLink::FOpen& EFGameplayReportLink::OnOpen()
{
	static FOpen Handler;
	return Handler;
}
