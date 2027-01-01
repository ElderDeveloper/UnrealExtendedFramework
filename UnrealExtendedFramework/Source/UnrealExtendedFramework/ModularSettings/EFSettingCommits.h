// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#include "ModularSettings/Settings/EFModularSettingsBase.h"

/** Snapshot just the rows in one explicit apply, undo or rendering confirmation.
 * Draft changes, startup, hardware refresh and cancelled previews make no announcement. */
class FEFSettingCommits
{
public:
	void Track(const UEFModularSettingsBase* Row)
	{
		if (!IsValid(Row)) return;
		auto& Entry = Before.AddDefaulted_GetRef();
		Entry.Row = Row;
		Entry.Value = Row->GetSavedValueAsString();
	}

	void Publish(const UObject* Source) const
	{
		// Take the complete change list before a listener can start another transaction.
		TArray<FGameplayTag, TInlineAllocator<8>> Changed;
		for (const auto& Entry : Before)
		{
			const auto* Row = Entry.Row.Get();
			if (Row && !Row->AreValuesEqual(Entry.Value, Row->GetSavedValueAsString()))
				Changed.AddUnique(Row->SettingTag);
		}
		for (const FGameplayTag& Tag : Changed)
		{
			auto* Bus = UEFMessageSubsystem::Get(Source);
			if (!Bus) return;
			FEFSettingCommittedMessage Message;
			Message.SettingTag = Tag;
			Bus->PublishFrom(Source, EFFrameworkMessages::SettingCommitted, Message);
		}
	}

private:
	struct FEntry { TWeakObjectPtr<const UEFModularSettingsBase> Row; FString Value; };
	TArray<FEntry, TInlineAllocator<8>> Before;
};
#endif
