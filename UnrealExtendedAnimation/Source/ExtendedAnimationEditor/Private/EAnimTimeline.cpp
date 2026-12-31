// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPreview.h"

#include "InputCoreTypes.h"
#include "Rendering/DrawElements.h"
#include "ScopedTransaction.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

namespace EAnimEditor
{
	// Source-time lanes, edited against the original asset. A drag never mutates host data or a compiled snapshot.
	class SEAnimTimeline final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SEAnimTimeline) {}
		SLATE_END_ARGS()
		void Construct(const FArguments& Args, UObject* Object, TSharedRef<FEAnimPreview> InPreview, TFunction<void(FName)> Commit)
		{
			Preview = InPreview;
			Draft = Object;
			OnCommit = MoveTemp(Commit);
			SetClipping(EWidgetClipping::ClipToBounds);
			SetToolTipText(NSLOCTEXT("EAnim", "Lanes", "Drag a cue or window edge. The ruler scrubs world time. Colored rows show source times, claims and contacts."));
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(200,94); }
		virtual int32 OnPaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& CullingRect,
			FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override
		{
			const FLinearColor Aqua(.08f,.7f,.58f), Amber(.9f,.46f,.12f), Purple(.48f,.31f,.85f);
			const float Width = Geometry.GetLocalSize().X;
			const auto Label = [&](float X,float Y,const FString& Text)
			{
				FSlateDrawElement::MakeText(Out,Layer+2,Geometry.ToPaintGeometry(FVector2f(120,17),FSlateLayoutTransform(FVector2f(X,Y))),
					Text,FCoreStyle::GetDefaultFontStyle("Regular",9));
			};
			const auto Bar = [&](float X,float Y,float W,float H,FLinearColor Tint)
			{
				FSlateDrawElement::MakeBox(Out,Layer+1,Geometry.ToPaintGeometry(FVector2f(W,H),FSlateLayoutTransform(FVector2f(X,Y))),
					FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None,Tint);
			};
			const double Scale = Width / Preview->Span;
			for (int32 i = 0; i < 10; ++i)
			{
				const float X = Width * i / 10.f;
				Label(X+4,1,FString::Printf(TEXT("%.2f"), Preview->Span * i / 10));
				Bar(X,14,1,78,FLinearColor(.11f,.13f,.16f));
			}
			Visit([&](FName Id, double At, double End, int32 Lane)
			{
				const float Y = 20 + Lane*18;
				if (Id == Drag && Lane == DragLane)
				{
					if (bEnd) End = Pending;
					else At = Pending;
				}
				const auto Color = Lane == 0 ? Aqua : (Lane == 1 ? Purple : Amber);
				Bar(At*Scale,Y,4,15,Color);
				if (End > At)
				{
					Bar(At*Scale,Y+6,(End-At)*Scale,3,Color);
					Bar(End*Scale-3,Y,3,15,Color);
				}
				Label(At*Scale+6,Y,Id.ToString());
			});
			const double Source = Preview->Program && !Preview->Pinned.IsSet() ? Preview->Player.Time() : Preview->Seconds;
			Bar(FMath::Fmod(Source,Preview->Span)*Scale,17,2,74,Aqua);
			Bar(FMath::Min(Preview->Seconds,Preview->Span)*Scale,0,2,17,FLinearColor::White);
			return Layer+2;
		}

		virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() != EKeys::LeftMouseButton || Preview->Pinned.IsSet()) return FReply::Unhandled();
			bDragging = true;
			const auto Local = G.AbsoluteToLocal(Event.GetScreenSpacePosition());
			double Best = 8;
			Drag = NAME_None;
			Visit([&](FName Id,double At,double End,int32 Lane)
			{
				if (Lane == 3 || FMath::Abs(Local.Y - 27 - Lane*18) > 9) return;
				const double Scale = G.GetLocalSize().X / Preview->Span;
				const double StartGap = FMath::Abs(Local.X - At*Scale);
				const double EndGap = End > At ? FMath::Abs(Local.X - End*Scale) : DBL_MAX;
				if (FMath::Min(StartGap,EndGap) <= Best)
				{
					Best = FMath::Min(StartGap,EndGap);
					Drag = Id;
					DragLane = Lane;
					bEnd = EndGap < StartGap;
					Pending = bEnd ? End : At;
					Min = bEnd ? At+.0001 : 0.;
					Max = (!bEnd && End > At) ? End-.0001 : Duration(Id);
				}
			});
			Preview->bPlaying = false;
			if (Drag.IsNone()) Move(G,Event);
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}

		virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& Event) override
		{
			if (!bDragging || !Event.IsMouseButtonDown(EKeys::LeftMouseButton)) return FReply::Unhandled();
			Move(G,Event);
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& Event) override
		{
			if (!bDragging || Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			bDragging = false;
			if (!Drag.IsNone() && Draft.IsValid() && !Preview->Pinned.IsSet())
			{
				const auto Apply = [this](auto& Row)
				{
					if ((bEnd ? Row.End : Row.Time) == Pending || Max < Min) return;
					const FScopedTransaction Tx(NSLOCTEXT("EAnim","MoveCue","Move timeline marker"));
					Draft->Modify();
					(bEnd ? Row.End : Row.Time) = Pending;
					Draft->PostEditChange();
					OnCommit(Drag);
				};
				if (auto* P = Cast<UEAnimMotionProgram>(Draft.Get()))
				{
					if (auto* C = P->Cues.FindByPredicate([this](const auto& Cue){return Cue.Id == Drag;})) Apply(*C);
				}
				if (auto* B = Cast<UEAnimMotionBank>(Draft.Get()))
				{
					if (auto* T = B->Takes.FindByPredicate([this](const auto& Take){ return Take.Id == Preview->Take; }))
						if (auto* M = T->Markers.FindByPredicate([this](const auto& Marker){ return Marker.Id == Drag; })) Apply(*M);
				}
			}
			Drag = NAME_None;
			return FReply::Handled().ReleaseMouseCapture();
		}

		virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override { bDragging = false; Drag = NAME_None; }

	private:
		double Duration(FName Id) const
		{
			if (const auto* P = Cast<UEAnimMotionProgram>(Draft.Get()); P && P->Bank)
			{
				const auto* C = P->Cues.FindByPredicate([Id](const auto& Cue){return Cue.Id == Id;});
				const auto* S = C ? P->States.FindByPredicate([C](const auto& State){return State.Id == C->State;}) : nullptr;
				if (const auto* T = S ? P->Bank->FindTake(S->Clip) : nullptr) return T->Duration;
			}
			if (const auto* B = Cast<UEAnimMotionBank>(Draft.Get()))
				if (const auto* T = B->FindTake(Preview->Take)) return T->Duration;
			return Preview->Span;
		}

		void Visit(TFunctionRef<void(FName,double,double,int32)> Row) const
		{
			if (auto* P = Cast<UEAnimMotionProgram>(Draft.Get()))
			{
				for (const auto& C : P->Cues) if (C.bEnabled) Row(C.Id,C.Time,C.bWindow ? C.End : -1.,C.Claim.IsNone() ? 0 : 1);
				for (const auto& C : P->Constraints) Row(C.Id,C.WarpStart,C.WarpEnd,3);
				for (const auto& Role : P->Roles) Row(Role.Id,Role.Beat,-1,3);
			}
			if (auto* B = Cast<UEAnimMotionBank>(Draft.Get()))
			{
				if (const auto* T = B->FindTake(Preview->Take))
					for (const auto& M : T->Markers) Row(M.Id,M.Time,M.End,M.Kind == EEAnimMarkerKind::Contact ? 2 : 0);
			}
		}

		void Move(const FGeometry& G,const FPointerEvent& Event)
		{
			const double At = G.AbsoluteToLocal(Event.GetScreenSpacePosition()).X * Preview->Span / FMath::Max(1.f,G.GetLocalSize().X);
			if (Drag.IsNone()) Preview->Scrub(At);
			else Pending = FMath::Clamp(At,Min,Max);
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		TWeakObjectPtr<UObject> Draft;
		TSharedPtr<FEAnimPreview> Preview;
		TFunction<void(FName)> OnCommit;
		FName Drag;
		int32 DragLane = 0;
		double Pending = 0, Min = 0, Max = 0;
		bool bEnd = false, bDragging = false;
	};

	TSharedRef<SWidget> MakeTimeline(UObject* Asset,TSharedRef<FEAnimPreview> Preview,TFunction<void(FName)> OnCommit)
	{
		return SNew(SEAnimTimeline, Asset,Preview,MoveTemp(OnCommit));
	}
}
