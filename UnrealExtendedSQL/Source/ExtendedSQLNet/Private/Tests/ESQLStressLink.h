// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLAttachmentComponent.h"
#include "ESQLChannel.h"
#include "ESQLStressLink.generated.h"

class FStructOnScope;

/** Remote calls between two ends in one process, for the stress tests. Reliable and ordered, with a delay in ticks. */
struct FESQLStressWire
{
	struct FCall
	{
		TWeakObjectPtr<UObject> Target;
		UFunction* Function = nullptr;
		TSharedPtr<FStructOnScope> Params;
		int64 Due = 0;
	};
	TArray<FCall> Calls;
	int64 Now = 0;
	int32 Delay = 0;
	/** Sees every call before it leaves. Return false to lose it. */
	TFunction<bool(UFunction&, void*)> Inspect;

	void Send(UObject* Target, UFunction* Function, void* Params);
	/** Start the next tick and run every call that has arrived, in order. */
	void Step();
	static int32 Callspace(const UFunction& Function, bool bHost);
};

/** Not for use in games. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class AESQLStressChannel : public AESQLChannel
{
	GENERATED_BODY()
public:
	TSharedPtr<FESQLStressWire> Wire;
	TWeakObjectPtr<AESQLStressChannel> Other;
	bool bHost = false;
	virtual int32 GetFunctionCallspace(UFunction* Function, FFrame* Stack) override;
	virtual bool CallRemoteFunction(UFunction* Function, void* Params, FOutParmRec* OutParams, FFrame* Stack) override;
};

/** Not for use in games. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UESQLStressAttachment : public UESQLAttachmentComponent
{
	GENERATED_BODY()
public:
	TSharedPtr<FESQLStressWire> Wire;
	TWeakObjectPtr<UESQLStressAttachment> Other;
	bool bHost = false;
	/** Host and guest at once, like the hosting player. Every call runs inside its caller. */
	bool bInline = false;
	virtual int32 GetFunctionCallspace(UFunction* Function, FFrame* Stack) override;
	virtual bool CallRemoteFunction(UFunction* Function, void* Params, FOutParmRec* OutParams, FFrame* Stack) override;
};
