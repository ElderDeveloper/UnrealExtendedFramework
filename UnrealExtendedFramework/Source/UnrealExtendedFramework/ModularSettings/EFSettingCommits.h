// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"

/** Snapshot just the rows in one instant edit, explicit apply, undo or rendering confirmation.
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

	/** Include the children when an instant quality preset applies them directly. */
	void TrackInstant(const UEFModularSettingsBase* Row);

	void Publish(UEFModularSettingsSubsystem* Source) const
	{
		// Take the complete change list before a listener can start another transaction.
		TArray<FGameplayTag, TInlineAllocator<8>> Changed;
		for (const auto& Entry : Before)
		{
			const auto* Row = Entry.Row.Get();
			if (Row && !Row->AreValuesEqual(Entry.Value, Row->GetSavedValueAsString()))
				Changed.AddUnique(Row->SettingTag);
		}
		if (Changed.IsEmpty() || !IsValid(Source) || Source->bStopping || Source->bApplyingStoredValues) return;
		const int64 Serial = ++Source->ChangeSerial;
		for (const FGameplayTag& Tag : Changed) Source->LastChanges.Add(Tag, Serial);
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
