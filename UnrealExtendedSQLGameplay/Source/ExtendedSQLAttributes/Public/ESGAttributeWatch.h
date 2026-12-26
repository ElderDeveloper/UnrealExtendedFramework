// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGWatch.h"
#include "ESGAttributeWatch.generated.h"

/** A replacement snapshot. A missing key and a held zero are distinct. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLATTRIBUTES_API FESGAttributeSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Gameplay") TMap<FString,double> Amounts;
	/** Local publication order. Masked changes do not increment this number. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 Sequence = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESGAttributePin, const FESGAttributeSnapshot&, Snapshot, const FEFResult&, Result);

/** Host-side authorized view bound to one incarnation of an attribute owner. */
UCLASS()
class EXTENDEDSQLATTRIBUTES_API UESGAttributeWatch final : public UESGScopeWatch
{
	GENERATED_BODY()

public:
	/** Supply the generation from attribute_add and a host-authorized list of fields. An empty list grants nothing. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay|Attributes",
		meta=(WorldContext="WorldContextObject", BlueprintInternalUseOnly="true", DisplayName="Watch Gameplay Attributes"))
	static UESGAttributeWatch* WatchAttributes(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
		const FString& Owner, int64 Generation, const TArray<FString>& ApprovedAttributes);

	/** Replace the entire grant after rechecking actor, connection and area. Revocation is immediate. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay|Attributes")
	bool SetAttributeVisibility(int64 Generation, const TArray<FString>& ApprovedAttributes);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Attributes")
	bool ReadAmount(const FString& Attribute, double& Amount) const;

	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Attributes")
	const FESGAttributeSnapshot& ReadOwner() const { return Cached; }

	/** Native host diagnostics. Sum across the entire shared scope, including retries. Zero without a shared subscription. */
	int64 GetSharedReadSteps() const;

	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGAttributePin OnSnapshot;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGAttributePin OnFailure;
	DECLARE_MULTICAST_DELEGATE_OneParam(FNativeSnapshot, const FESGAttributeSnapshot&);
	FNativeSnapshot OnNativeSnapshot;

protected:
	void ExecuteAction() override;
	bool StartSharedWatch() override;
	FESQLStatement Snapshot() const override;
	void Publish(const FESQLResult& Data) override;
	void CancelWork() override;
	void BroadcastFailure(const FEFResult& Result) override;

private:
	friend struct FESGAttributeReads;
	TSharedPtr<struct FESGAttributeReads> SharedReads;
	void PublishOwner(int64 Generation, const TMap<FString,double>& Values);
	void Deliver(TMap<FString,double> Values);
	FString OwnerId;
	int64 Binding = 0;
	TSet<FString> Fields;
	FESGAttributeSnapshot Cached;
};
