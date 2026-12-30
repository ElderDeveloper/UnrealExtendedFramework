// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "../Dom/ESGDocument.h"

namespace ESG::Page
{
	/** Tells the script when elements change their size. */
	struct FObserver final : FHost
	{
		struct FSeen { TRef<FElement> Of; FVector2f Size; };
		FVal Call;
		TArray<FSeen> Seen;

		explicit FObserver(const FVal& InCall);
		virtual ~FObserver() override { Drop(); }
		virtual void Visit(void (*Each_)(FBox*, void*), void* Data) const override { Each(Call, Each_, Data); for (const FSeen& S : Seen) Each_(S.Of, Data); }
		virtual void Drop() override;
		virtual bool Can(FStr* Method) const override;
		virtual FVal Send(FStr* Method, const FCall& C) override;
	};

	FTarget* MakeWindow();
	FTarget* MakeDocument();
	/** Deliver a publication between input events, never inside the publisher's callback. */
	void TickProfile(FPage& Page);
	/** What a drop event brings along. */
	FVal DroppedFile(const FString& Path);
}
