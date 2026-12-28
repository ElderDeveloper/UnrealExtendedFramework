// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionMemory.h"
#include "ESGActionLife.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	static const TCHAR* LocalMemory = TEXT("activation|");

	const FRow* SeeMemory(const FESGContext& C, const FString& Key)
	{
		if (!Key.StartsWith(LocalMemory)) return FindMemory(C, Key);
		const auto* Activation = FindRow(C, TEXT("activations"), Key.Mid(11));
		return Activation ? Obj(*Activation, TEXT("local_memory")) : nullptr;
	}
	FRow& EditMemory(FESGContext& C, const FString& Key)
	{
		return Key.StartsWith(LocalMemory) ? Ensure(ChangeRow(C, TEXT("activations"), Key.Mid(11)), TEXT("local_memory")) : ChangeMemory(C, Key);
	}
	int64 MemoryEpoch(const FESGContext& C, const FString& Key)
	{
		const auto* Row = SeeMemory(C, Key);
		return Row ? Int(*Row, TEXT("generation")) : 0;
	}
	int64 MemoryRevision(const FESGContext& C, const FString& Key)
	{
		const auto* Row = SeeMemory(C, Key);
		return Row ? Int(*Row, TEXT("revision")) : 0;
	}

	// Where the counters are, or why they are out of reach. Who is the player of an activation, or whoever asks.
	static FString FindScope(const FESGContext& C, const FRow& S, const FString& Other, const FString& Name, FString& Reason)
	{
		auto Refuse = [&](const TCHAR* Why) { Reason = Why; return FString(); };
		const FString Own = Str(S, TEXT("scope"), TEXT("owner")), Kind = Other.IsEmpty() ? Own : Other, Who = Str(S, TEXT("issuer"), C.Issuer);
		const FString Key = Name.IsEmpty() ? Str(S, TEXT("memory_key"), Str(S, TEXT("action"))) : Name;
		if (!Id(Key)) return Refuse(TEXT("invalid_scope"));
		if (Kind == TEXT("activation"))
		{
			const FString Activation = Str(S, TEXT("activation"));
			return Id(Activation) ? LocalMemory + Activation : Refuse(TEXT("invalid_scope"));
		}
		if (Kind == TEXT("owner")) return TEXT("owner|") + Who + TEXT("|") + Key;
		// A node with a scope of its own names its holder at the start of the action.
		const auto* Extra = Obj(S, TEXT("scopes"));
		const auto* Named = Extra ? Obj(*Extra, Kind) : nullptr;
		const FRow& Binding = Kind == Own || !Named ? S : *Named;
		if (!SharedScope(Kind) || (Kind != Own && !Named)) return Refuse(TEXT("invalid_scope"));
		const FString Scope = Kind + TEXT("|") + Str(Binding, TEXT("holder"));
		const auto* Row = FindRow(C, TEXT("scopes"), Scope);
		if (!Row) return Refuse(TEXT("invalid_scope"));
		if (Int(*Row, TEXT("generation")) != Int(Binding, TEXT("scope_generation"))) return Refuse(TEXT("scope_changed"));
		if ((Kind == TEXT("object") && Str(*Row, TEXT("owner")) != Who) ||
			(Kind == TEXT("run") && !Arr(*Row, TEXT("members")).ContainsByPredicate([&](const auto& V) { return V->AsString() == Who; }))) return Refuse(TEXT("not_owner"));
		return Scope + (Str(*Row, TEXT("transfer")) == TEXT("rebind") ? TEXT("|") + Who : FString()) + TEXT("|") + Key;
	}

	FString MemoryOf(FESGContext& C, const FRow& S, const FString& Other, const FString& Name)
	{
		FString Reason;
		const FString Key = FindScope(C, S, Other, Name, Reason);
		if (Key.IsEmpty()) C.Fail(Reason);
		return Key;
	}

	FString CutOff(const FESGContext& C, const FRow& S)
	{
		FString Reason;
		const FString Key = FindScope(C, S, {}, {}, Reason);
		return !Key.IsEmpty() && MemoryEpoch(C, Key) != Int(S, TEXT("generation")) ? FString(TEXT("scope_reset")) : Reason;
	}

	static bool Counts(const FRow& N)
	{
		const FString Type = Str(N, TEXT("type"));
		return Type == TEXT("cycle") || Type == TEXT("periodic") || Arr(N, TEXT("children")).ContainsByPredicate([](const FValue& V) { return Counts(*AsRow(V)); });
	}
	bool NeedsMemory(const FRow& Build)
	{
		return Arr(Build, TEXT("rules")).Num() || Build.HasField(TEXT("cooldown")) || Build.HasField(TEXT("charges")) || Counts(*Obj(Build, TEXT("root"))) ||
			(Obj(Build, TEXT("otherwise")) && Counts(*Obj(Build, TEXT("otherwise"))));
	}

	FReadiness ReadinessOf(const FESGContext& C, const FRow& Build, const FRow* Memory)
	{
		FReadiness Out;
		if (Memory)
		{
			Out.ReadyAt = Int(*Memory, TEXT("ready_at"));
			Out.FullAt = Int(*Memory, TEXT("full_at"));
		}
		if (const auto* Charges = Obj(Build, TEXT("charges")))
		{
			// One number holds the whole recharge: every spent charge moves the time when all are back.
			// If every start decides the time anew, the one of the last use counts.
			const int64 Each = FMath::Max<int64>(1, Int(*Charges, TEXT("recharge_ms"), Memory ? Int(*Memory, TEXT("recharge_ms"), 1) : 1));
			Out.Max = FMath::Max<int64>(1, Int(*Charges, TEXT("max"), 1));
			const int64 Left = FMath::Max<int64>(0, Out.FullAt - C.Now);
			Out.Charges = FMath::Max<int64>(0, Out.Max - (Left + Each - 1) / Each);
			if (!Out.Charges) Out.Blocked = TEXT("no_charges");
		}
		if (Build.HasField(TEXT("cooldown")) && C.Now < Out.ReadyAt) Out.Blocked = TEXT("on_cooldown");
		return Out;
	}

	void SpendReadiness(FESGContext& C, const FString& Activation, const FRow& Build, const FString& Key, const TCHAR* Phase, int64 At)
	{
		const auto* Cooldown = Obj(Build, TEXT("cooldown"));
		const auto* Charges = FCString::Strcmp(Phase, TEXT("start")) == 0 ? Obj(Build, TEXT("charges")) : nullptr;
		if (Cooldown && Str(*Cooldown, TEXT("from"), TEXT("start")) != Phase) Cooldown = nullptr;
		if (!Cooldown && !Charges) return;
		const auto& S = *FindRow(C, TEXT("activations"), Activation);
		const int64 Rest = NumberOf(S, Build, TEXT("cooldown.ms"), 0), Each = NumberOf(S, Build, TEXT("charges.recharge_ms"), 1);
		auto& Memory = EditMemory(C, Key);
		if (Charges)
		{
			Memory.SetNumberField(TEXT("full_at"), FMath::Max(At, Int(Memory, TEXT("full_at"))) + Each);
			if (!Charges->HasTypedField<EJson::Number>(TEXT("recharge_ms"))) Memory.SetNumberField(TEXT("recharge_ms"), Each);
		}
		if (Cooldown) Memory.SetNumberField(TEXT("ready_at"), At + Rest);
	}

	// Existing owner memory stays in place. Shared holders have their own
	// generation, independent of per-action reset generation and write revision.
	static bool BindScope(FESGContext& C, const FRow& A)
	{
		const FString Kind = Str(A, TEXT("scope")), Name = Str(A, TEXT("holder"));
		if (!SharedScope(Kind) || !Id(Name) || C.bResolvedIntent || C.CallingFeature != TEXT("rules")) return C.Fail(TEXT("invalid_scope"));
		const FString Key = Kind + TEXT("|") + Name;
		const auto* Prior = FindRow(C, TEXT("scopes"), Key);
		const bool bLive = Prior && !Prior->HasField(TEXT("closed_at"));
		const bool bBinding = C.Operation == TEXT("dynamic_scope_bind"), bEnding = C.Operation == TEXT("dynamic_scope_unbind");
		if (bBinding == bLive || Int(A, TEXT("scope_generation"), -1) != (Prior ? Int(*Prior, TEXT("generation")) : 0)) return C.Fail(TEXT("scope_changed"));
		if (bEnding)
		{
			if (Kind == TEXT("object") && Str(*Prior, TEXT("owner")) != C.Issuer) return C.Fail(TEXT("not_owner"));
			ForgetMemory(C, Key + TEXT("|"));
			auto& Row = ChangeRow(C, TEXT("scopes"), Key);
			const int64 Next = Int(Row, TEXT("generation")) + 1;
			// The generation stays for a while, so a late command for the old machine cannot reach a new one.
			Row.Values.Reset();
			Row.SetNumberField(TEXT("generation"), Next);
			Row.SetNumberField(TEXT("closed_at"), C.Now);
			RescheduleCutOff(C);
			C.Output->SetNumberField(TEXT("scope_generation"), Next);
			return true;
		}
		if (!OptionalFields(A, EJson::String, {TEXT("transfer")})) return C.Fail(TEXT("invalid_scope"));
		const FString Policy = bBinding ? Str(A, TEXT("transfer"), TEXT("carry")) : Str(*Prior, TEXT("transfer"));
		if ((Policy != TEXT("carry") && Policy != TEXT("clear") && Policy != TEXT("rebind")) || (Kind != TEXT("object") && Policy == TEXT("rebind")) ||
			!IdList(A, TEXT("members")) || (Kind == TEXT("run") && (Arr(A, TEXT("members")).IsEmpty() || Arr(A, TEXT("members")).Num() > 64)) ||
			(Kind == TEXT("object") && !Id(Str(A, TEXT("owner")))) || (!bBinding && A.HasField(TEXT("transfer")))) return C.Fail(TEXT("invalid_scope"));
		if (Kind == TEXT("object") && !bBinding && Str(*Prior, TEXT("owner")) != C.Issuer) return C.Fail(TEXT("not_owner"));
		AdoptScope(C, Key);
		if (Policy == TEXT("clear")) ForgetMemory(C, Key + TEXT("|"));
		auto& Row = ChangeRow(C, TEXT("scopes"), Key);
		Row.RemoveField(TEXT("closed_at"));
		if (Kind == TEXT("object")) Row.SetStringField(TEXT("owner"), Str(A, TEXT("owner")));
		if (Kind == TEXT("run")) Row.SetArrayField(TEXT("members"), Arr(A, TEXT("members")));
		Row.SetStringField(TEXT("transfer"), Policy);
		Row.SetNumberField(TEXT("generation"), Int(A, TEXT("scope_generation")) + 1);
		RescheduleCutOff(C);
		C.Output->SetNumberField(TEXT("scope_generation"), Int(A, TEXT("scope_generation")) + 1);
		return true;
	}

	// The memory that a host names by scope, holder and action.
	static FString NamedMemory(FESGContext& C, const FRow& A)
	{
		const FString Kind = Str(A, TEXT("scope"), TEXT("owner"));
		if (Kind == TEXT("activation"))
		{
			const auto* Prior = FindRow(C, TEXT("activations"), Str(A, TEXT("activation")));
			if (!Prior || Str(*Prior, TEXT("issuer")) != C.Issuer || Str(*Prior, TEXT("scope")) != Kind)
			{
				C.Fail(TEXT("activation_unavailable"));
				return {};
			}
			return MemoryOf(C, *Prior);
		}
		FRow Address;
		for (const auto* Field : {TEXT("scope"), TEXT("holder"), TEXT("scope_generation"), TEXT("action"), TEXT("memory_key")})
			if (A.HasField(Field)) Address.SetField(Field, A.TryGetField(Field));
		return MemoryOf(C, Address);
	}

	static bool ScopeInfo(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
		const FString Key = NamedMemory(C, A);
		if (Key.IsEmpty()) return false;
		const auto* Memory = SeeMemory(C, Key);
		C.Output = Memory ? Clone(*Memory) : MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("generation"), MemoryEpoch(C, Key));
		C.Output->SetNumberField(TEXT("memory_revision"), MemoryRevision(C, Key));
		return true;
	}

	static bool ResetScope(FESGContext& C, const FRow& A)
	{
		if (!Id(Str(A, TEXT("action")))) return C.Fail(TEXT("invalid_scope"));
		if (C.bResolvedIntent || C.IsProviderReentry()) return C.Fail(TEXT("access_denied"));
		const FString Key = NamedMemory(C, A);
		if (Key.IsEmpty()) return false;
		const int64 Generation = MemoryEpoch(C, Key), Next = MemoryRevision(C, Key) + 1;
		if (A.HasField(TEXT("memory_revision")) && Int(A, TEXT("memory_revision"), -1) != Next - 1) return C.Fail(TEXT("memory_changed"));
		if (Generation != Int(A, TEXT("generation"), -1)) return C.Fail(TEXT("scope_reset"));
		auto& Memory = EditMemory(C, Key);
		Memory.Values.Reset();
		Memory.SetNumberField(TEXT("generation"), Generation + 1);
		Memory.SetNumberField(TEXT("revision"), Next);
		// What began before cannot be settled any more. It ends at once and gives back what it holds.
		RescheduleCutOff(C);
		C.Output->SetNumberField(TEXT("memory_revision"), Next);
		return true;
	}
}

void RegisterESGActionMemory()
{
	using namespace ESG::Dynamic;
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_scope_bind"), &BindScope, TEXT("host scope:object|run|world holder:id scope_generation:int transfer:carry|clear|rebind? owner:id? members:ids? > scope_generation:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_transfer_scope"), &BindScope, TEXT("host scope:object|run|world holder:id scope_generation:int owner:id? members:ids? transfer:any? > scope_generation:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_scope_unbind"), &BindScope, TEXT("host scope:object|run|world holder:id scope_generation:int > scope_generation:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_scope_info"), &ScopeInfo, TEXT("host ask action:id? scope:owner|activation|object|run|world? holder:id? scope_generation:int? memory_key:id? activation:id? > generation:int memory_revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_reset"), &ResetScope, TEXT("host action:id generation:int scope:owner|activation|object|run|world? holder:id? scope_generation:int? memory_key:id? activation:id? memory_revision:int? > memory_revision:int"));
}
