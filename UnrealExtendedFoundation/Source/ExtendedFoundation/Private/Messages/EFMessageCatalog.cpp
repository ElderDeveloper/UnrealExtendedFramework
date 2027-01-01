// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFMessageCatalog.h"
#include "ExtendedFoundationModule.h"
#include "UObject/Class.h"

bool FEFMessageContract::Accepts(const UScriptStruct* Actual) const
{
	if (!Actual) return bAllowEmpty;
	const UScriptStruct* Expected = Resolve ? Resolve() : nullptr;
	return Expected && (Actual == Expected || (bAllowDerived && Actual->IsChildOf(Expected)));
}

namespace EFMessages
{
	static TMap<FName, FEFMessageContract>& Registry()
	{
		static TMap<FName, FEFMessageContract> Contracts;
		return Contracts;
	}

	bool RegisterContract(FName Channel, const FEFMessageContract& Contract)
	{
		if (!IsInGameThread() || Channel.IsNone() || Contract.Owner.IsNone() || Contract.Version < 1 ||
			(!Contract.Resolve && (!Contract.bAllowEmpty || Contract.bAllowDerived || !Contract.AnalyticsFields.IsEmpty())))
			return false;

		if (const FEFMessageContract* Existing = Registry().Find(Channel))
		{
			if (Existing->Owner == Contract.Owner && Existing->Version == Contract.Version &&
				Existing->Resolve == Contract.Resolve && Existing->bAuthorityOnly == Contract.bAuthorityOnly &&
				Existing->bAllowEmpty == Contract.bAllowEmpty && Existing->bAllowDerived == Contract.bAllowDerived &&
				Existing->AnalyticsFields == Contract.AnalyticsFields) return true;
			UE_LOG(LogExtendedFoundation, Warning, TEXT("Conflicting message contract for %s. Keeping owner %s."),
				*Channel.ToString(), *Existing->Owner.ToString());
			return false;
		}
		Registry().Add(Channel, Contract);
		return true;
	}

	void UnregisterOwner(FName Owner)
	{
		if (!IsInGameThread() || Owner.IsNone()) return;
		for (auto It = Registry().CreateIterator(); It; ++It)
			if (It.Value().Owner == Owner) It.RemoveCurrent();
	}

	const FEFMessageContract* Find(FName Channel)
	{
		return IsInGameThread() ? Registry().Find(Channel) : nullptr;
	}

	TArray<FName> Channels()
	{
		TArray<FName> Names;
		if (IsInGameThread())
		{
			Registry().GenerateKeyArray(Names);
			Names.Sort([](FName A, FName B) { return A.LexicalLess(B); });
		}
		return Names;
	}
}
