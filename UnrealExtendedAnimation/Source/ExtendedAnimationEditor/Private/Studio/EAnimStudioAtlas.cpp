// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioAtlas.h"
#include "Misc/EngineVersionComparison.h"

#include "AssetToolsModule.h"
#include "EAnimProgram.h"
#include "EAnimRecords.h"
#include "Engine/Texture2D.h"
#include "IAssetTools.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionIf.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Misc/PackageName.h"
#include "Motion/EAnimImporter.h"
#include "ScopedTransaction.h"

namespace EAnimStudio::Atlas
{
	// Parent-first joint order. All shape and motion dimensions are centimetres.
	enum EJoint : int32
	{
		Root, Pelvis, Spine, Chest, Head, Jaw,
		ArmR, ElbowR, HandR, ArmL, ElbowL, HandL,
		HipR, KneeR, FootR, HipL, KneeL, FootL, Visor, Count
	};
	static const FName Names[] = {
		"root","pelvis","spine_01","spine_03","head","jaw",
		"upperarm_r","lowerarm_r","hand_r","upperarm_l","lowerarm_l","hand_l",
		"thigh_r","calf_r","foot_r","thigh_l","calf_l","foot_l","visor"
	};
	static constexpr int32 Parents[] = {
		INDEX_NONE,Root,Pelvis,Spine,Chest,Head,Chest,ArmR,ElbowR,Chest,ArmL,ElbowL,
		Pelvis,HipR,KneeR,Pelvis,HipL,KneeL,Head
	};
	static_assert(UE_ARRAY_COUNT(Names)==Count && UE_ARRAY_COUNT(Parents)==Count);

	static constexpr double TransferDuration=.8, TransferBeat=.45;
	static const FVector F(1,0,0), R(0,1,0), U(0,0,1);
	using FPose = TStaticArray<FVector, Count>;

	static FVector Bend(const FVector& A, const FVector& B, double L1, double L2, FVector Pole)
	{
		const auto Axis = (B-A).GetSafeNormal();
		const double D = FMath::Max(.01,(B-A).Length());
		const double Along = FMath::Clamp((L1*L1-L2*L2+D*D)/(2*D),-L1,L1);
		return A + Axis*Along + FVector::VectorPlaneProject(Pole,Axis).GetSafeNormal()*FMath::Sqrt(FMath::Max(0.,L1*L1-Along*Along));
	}

	// Solve the elbows and knees when authoring. Playback always uses the
	// editable baked takes and normal runtime sampling, even in this editor.
	static FPose Pose(int32 Clip,double Phase)
	{
		// Strike keys follow the combat cycle through contact. The shoulder
		// starts high in the windup, drops into the strike, then releases.
		const double Angle = (Clip==2 ? .3125 + .2125 * Phase : Phase) * 2*UE_DOUBLE_PI;
		const double Swing = FMath::Sin(Angle);
		// A neutral standing bind keeps plates level and the visor centred on its pivot.
		const double Breath = Clip==INDEX_NONE || Clip==8 ? .6 : Swing*1.15;
		const bool Walk = Clip==5;
		const bool Transfer = Clip==6 || Clip==7;
		const bool Idle = Clip==8 || Transfer || Clip==INDEX_NONE;
		const double Brace = Clip==8 ? FMath::SmoothStep(.0,.75,Phase) : 0.;
		const double Windup = Clip==1 ? FMath::SmoothStep(0.,1.,Phase) : Clip==2 ? 1.-FMath::SmoothStep(0.,.36,Phase) : 0.;
		const double Strike = Clip==2 ? FMath::SmoothStep(.02,.38,Phase) : Clip==3 ? 1.-FMath::SmoothStep(0.,.86,Phase) : 0.;
		const double Evade = Clip==4 ? FMath::Square(FMath::Sin(UE_DOUBLE_PI*Phase)) : 0.;
		const FVector Lean = Clip==INDEX_NONE || Clip==8 ? (U+F*(.05*Brace)).GetSafeNormal() : (U+F*(((Walk||Idle)?.025:.1)+.03*FMath::Cos(Angle)) - R*(.24*Evade)).GetSafeNormal();
		FPose Points;
		Points[Root] = FVector::ZeroVector;
		Points[Pelvis] = FVector(0,-26*Evade,(Walk||Idle?93.+2.7*FMath::Abs(Swing):86.)+.4*Breath-10*Evade);
		// Lower the centre of gravity while keeping both feet on the ground.
		if (Clip==8) Points[Pelvis] = FVector(-5*Brace,0,93.24-17*Brace);
		// Drive the lunge above the planted hip. The stance layer owns the
		// pelvis, so a translation on that joint alone never reaches the spine.
		const FVector Lunge=F*(5*Strike);
		Points[Spine] = Points[Pelvis]+Lean*19+Lunge;
		Points[Chest] = Points[Spine]+Lean*(32+Breath);
		Points[Head] = Points[Chest]+Lean*18+F*1.8;
		Points[Visor] = Points[Head]+F*11.45;
		Points[Jaw] = Points[Head]-U*7+F*8;
		for (int32 S : {-1,1})
		{
			const int32 Hip = S>0 ? HipL : HipR, Arm = S>0 ? ArmL : ArmR;
			Points[Hip] = Points[Pelvis]+R*(10*S);
			Points[Hip+2] = FVector(S*(Walk?Swing*30:Idle?6.:29.),S*(Walk?13.:Idle?13.:20.)-(S<0?36.:12.)*Evade,
				8+(Walk?FMath::Max(0.,-FMath::Cos(Angle)*S)*14:0.));
			Points[Hip+2] += R*(S*4.*Brace);
			Points[Hip+1] = Bend(Points[Hip],Points[Hip+2],44,44,F+R*(S*.22));
			Points[Arm] = Points[Chest]+R*(S*21)+F*(S*(Walk||Idle?0.:4.+2.*Strike-7.*Windup));
			FVector Reach = S>0 ? FVector(37+22*Strike-20*Windup,4-9*Strike+15*Windup,5+5*FMath::Cos(Angle)+10*Windup)
				: FVector(30,7,-5+Breath*2);
			if (Idle) Reach = FVector(6+8*Brace,S*(7+11*Brace),-57+6*Brace);
			if (Transfer && (S>0)==(Clip==6))
			{
				const double Grip=FMath::SmoothStep(.11,.33,Phase*TransferDuration)*(1.-FMath::SmoothStep(.67,.79,Phase*TransferDuration));
				Reach=FMath::Lerp(Reach,FVector(36,-S*21,-25),Grip);
			}
			if (Walk) Reach = FVector(-S*Swing*26,S*7,-53);
			Points[Arm+2] = Points[Arm]+Reach;
			Points[Arm+1] = Bend(Points[Arm],Points[Arm+2],31,30,R*(S*.39)-U-F*.6);
		}
		// The design looks along the depth axis. Unreal's camera faces +X
		// with +Y to the actor's right, so mirror the authored lateral axis.
		for (auto& Point : Points) Point.Y=-Point.Y;
		return Points;
	}

	static FQuat Rotation(const FPose& Bind,const FPose& P,int32 Bone)
	{
		int32 A=Bone, B=Bone+1;
		switch (Bone)
		{
		case Pelvis: case Spine: case Chest: case Head: case Jaw: case Visor: A=Spine; B=Chest; break;
		case HandL: case HandR: A=Bone-1; B=Bone; break;
		case Root: case FootL: case FootR: return FQuat::Identity;
		default: break;
		}
		// Orient the breastplate with the shoulder line. The neck takes up
		// some of the twist so that the helmet keeps a clear sight line.
		if (Bone==Chest || Bone==Head || Bone==Visor || Bone==Jaw)
		{
			const FQuat Upper=FRotationMatrix::MakeFromZY(P[Chest]-P[Spine],P[ArmR]-P[ArmL]).ToQuat();
			if (Bone==Chest) return Upper;
			const FQuat Axis=FQuat::FindBetweenNormals(U,(P[Chest]-P[Spine]).GetSafeNormal());
			return FQuat::Slerp(Axis,Upper,.8).GetNormalized();
		}
		// Keep the lateral axis of each sleeve and greave stable as the
		// hinge opens. A shortest-arc swing alone can roll the armor.
		if (Bone>=ArmR && Bone<=FootL)
		{
			auto Frame=[](FVector D)
			{
				D.Normalize();
				return FRotationMatrix::MakeFromZY(D,FMath::Abs(D|R)>.94 ? U : R).ToQuat();
			};
			return (Frame(P[B]-P[A])*Frame(Bind[B]-Bind[A]).Inverse()).GetNormalized();
		}
		return FQuat::FindBetweenNormals((Bind[B]-Bind[A]).GetSafeNormal(),(P[B]-P[A]).GetSafeNormal());
	}

	static void Skeleton(UEAnimRigBinding& Rig,const FPose& Bind)
	{
		for (int32 I=0; I<Count; ++I)
		{
			auto& Bone = Rig.Joints.AddDefaulted_GetRef();
			Bone.Id=Names[I];
			Bone.Parent=Parents[I];
			Bone.Rest.SetTranslation(I==Root ? Bind[I] : Bind[I]-Bind[Parents[I]]);
			if (I>=ArmR && I<=FootL) Bone.Mirror=I+(((I-ArmR)/3)%2==0?3:-3);
			if (I!=Jaw && I!=Visor)
			{
				auto& Role = Rig.Roles.AddDefaulted_GetRef();
				Role.Id = Role.Joint = Names[I];
				Role.bRequired = I<=Head || I==HandR || I==HandL;
			}
		}
		auto& Right = Rig.Sockets.AddDefaulted_GetRef();
		Right.Id="Grip_R";
		Right.Joint=Names[HandR];
		Right.Offset.SetTranslation(F*2);
		auto& Grip = Rig.Sockets.AddDefaulted_GetRef();
		Grip.Id="Grip";
		Grip.Joint=Names[HandL];
		Grip.Offset.SetTranslation(F*5);

		// The two socket frames meet at the transfer marker. Derive each one
		// from the hand at that instant, keeping both sets of feet planted.
		for (int32 Side : {-1,1})
		{
			const auto AtBeat=Pose(Side<0?6:7,TransferBeat/TransferDuration);
			const int32 Hand=Side<0 ? HandL : HandR;
			const FTransform Wrist(Rotation(Bind,AtBeat,Hand),AtBeat[Hand]);
			const FTransform Anchor(FRotator(0,-90*Side,0),FVector(0,47*Side,0));
			auto& Socket=Rig.Sockets.AddDefaulted_GetRef();
			Socket.Id=Side<0 ? "Offer" : "Receive";
			Socket.Joint=Names[Hand];
			Socket.Offset=FTransform(FVector(0,0,119)).GetRelativeTransform(Wrist*Anchor);
		}
	}

	static const FName Clips[] = {"Guard_Loop","Sword_Windup","Sword_Strike","Sword_Recover","Evade_Left","Walk_Fwd","Hand_Offer","Hand_Receive","Impact_Brace"};
	static bool Motions(UEAnimMotionBank& Bank,UEAnimRigBinding& Rig,const FPose& Bind,FString& Error)
	{
		const double Durations[] = {1.6,.2,.34,.41,.41,1.6,TransferDuration,TransferDuration,.4};
		static_assert(UE_ARRAY_COUNT(Clips)==UE_ARRAY_COUNT(Durations));
		Bank.Rig=&Rig;
		TArray<uint8> Present;
		Present.Init(FEAnimTake::Rotation|FEAnimTake::Translation,Count);
		for (int32 I=0; I<UE_ARRAY_COUNT(Clips); ++I)
		{
			auto& Take = Bank.Takes.AddDefaulted_GetRef();
			Take.Id=Clips[I];
			Take.bLoop=I==0 || I==5;
			Take.RowsPerPage=16;
			TArray<FTransform> Samples;
			const int32 Frames = FMath::CeilToInt((I>=6 ? 60. : 30.)*Durations[I]);
			for (int32 Frame=0; Frame<=Frames; ++Frame)
			{
				const auto P = Pose(I,double(Frame)/Frames);
				TStaticArray<FTransform,Count> Component;
				for (int32 J=0; J<Count; ++J)
				{
					Component[J] = FTransform(Rotation(Bind,P,J),P[J]);
					// Do not counter-animate the visor and jaw in world space.
					if (J==Jaw || J==Visor)
						Component[J]=FTransform(Bind[J]-Bind[Head])*Component[Head];
					Samples.Add(J==Root ? Component[J] : Component[J].GetRelativeTransform(Component[Parents[J]]));
				}
			}
			auto Mark = [&](FName Id,double Start,double End=-1.)
			{
				auto& Event = Take.Markers.AddDefaulted_GetRef();
				Event.Id=Id;
				Event.Kind=End<0 ? EEAnimMarkerKind::Event : EEAnimMarkerKind::Contact;
				Event.Time=Start;
				Event.End=End;
			};
			if (I==6 || I==7)
			{
				// The giver supplies shared scene phases. Each marker is an
				// editable interval on its source take, in seconds.
				if (I==6)
				{
					Mark("Approach",0,.11);
					Mark("Reach",.11,TransferBeat);
					Mark("Hold",TransferBeat,.67);
					Mark("Release",.67,TransferDuration);
				}
				else
				{
					Mark("Align",.07,TransferBeat);
					Mark("Receive",TransferBeat,.79);
				}
				for (auto& Phase : Take.Markers) Phase.Kind=EEAnimMarkerKind::Event;
				Mark("Both hands",.33,.52);
				Mark("Grab",TransferBeat);
				Take.Markers.Last().Kind=EEAnimMarkerKind::Sync;
			}
			if (I==8) Mark("Impact stance",.30);
			if (I==2) { Mark("Grip",.04,.30); Mark("Impact",.14); }
			if (I==3) { Mark("Foot R",.09,.37); Mark("Clear",.24); }
			if (I==5) { Mark("Foot L",.155,.42); Mark("Foot R",.93,1.21); }
			if (!FEAnimMotion::Bake(Rig,Samples,Present,Durations[I],Take,Error)) return false;
		}
		return true;
	}

	enum ECoat : int32 { Ivory, Pearl, Silver, Black, Metal, Rubber, Line, Glow, Cyan, Copper };
	TConstArrayView<FColor> PaletteColors()
	{
		static const FColor Colors[16] = {
			{210,220,226,0},{237,239,232,0},{146,164,182,0},{16,22,32,0},{47,60,76,0},
			{28,35,44,0},{80,93,110,0},{112,255,248,255},{16,156,171,8},{255,104,30,0},
			{255,255,255,0},{255,255,255,0},{255,255,255,0},{255,255,255,0},{255,255,255,0},{255,255,255,0}
		};
		return MakeArrayView(Colors);
	}

	static void Paint(UTexture2D& Palette,UMaterial& Material)
	{
		Palette.Source.Init(16,1,1,1,TSF_BGRA8,reinterpret_cast<const uint8*>(PaletteColors().GetData()));
		Palette.SRGB = true;
		Palette.Filter = TF_Nearest;
		Palette.CompressionSettings = TC_EditorIcon;
		Palette.MipGenSettings = TMGS_NoMipmaps;
		Palette.PostEditChange();
#if UE_VERSION_OLDER_THAN(5, 8, 0)
		Material.bUsedWithSkeletalMesh = true;
#else
		Material.SetUsageByFlag(MATUSAGE_SkeletalMesh, true);
#endif
		auto* Sample = NewObject<UMaterialExpressionTextureSampleParameter2D>(&Material);
		Sample->ParameterName=TEXT("EAnim Armor Palette");
		Sample->Texture=&Palette;
		Material.GetExpressionCollection().AddExpression(Sample);
		// The fully red swatch is reserved for the accent. Instancing keeps
		// the livery adjustable per section without rebuilding the mesh or texture.
		auto* Accent=NewObject<UMaterialExpressionVectorParameter>(&Material);
		Accent->ParameterName=TEXT("EAnim Accent");
		Accent->DefaultValue=FLinearColor::FromSRGBColor(FColor(249,104,30));
		auto* Select=NewObject<UMaterialExpressionIf>(&Material);
		Select->A.Connect(1,Sample);
		Select->ConstB=.99f;
		Select->AGreaterThanB.Connect(0,Accent);
		Select->ALessThanB.Connect(0,Sample);
		auto* Roughness=NewObject<UMaterialExpressionScalarParameter>(&Material);
		Roughness->ParameterName=TEXT("EAnim Roughness");
		Roughness->DefaultValue=.5f;
		Material.GetExpressionCollection().AddExpression(Accent);
		Material.GetExpressionCollection().AddExpression(Select);
		Material.GetExpressionCollection().AddExpression(Roughness);
		Material.GetEditorOnlyData()->BaseColor.Connect(0,Select);
		Material.GetEditorOnlyData()->Roughness.Connect(0,Roughness);
		// The palette's alpha channel controls the visor and chest emitter independently of the key light.
		auto* Tint=NewObject<UMaterialExpressionConstant3Vector>(&Material);
		Tint->Constant=FLinearColor(.004f,5.4f,5.8f);
		auto* Emitter=NewObject<UMaterialExpressionMultiply>(&Material);
		Emitter->A.Connect(4,Sample);
		Emitter->B.Connect(0,Tint);
		Material.GetExpressionCollection().AddExpression(Tint);
		Material.GetExpressionCollection().AddExpression(Emitter);
		Material.GetEditorOnlyData()->EmissiveColor.Connect(0,Emitter);
		Material.PostEditChange();
	}

	// Split hard edges at each panel and store a UV in the matching colour swatch.
	struct FRing { double Height, Width, Depth; ECoat Coat; double Shift=0; };
	struct FArmor
	{
		UEAnimPart& Part;
		UMaterial& Material;
		int32 Bone=0;

		void Section(FName Id)
		{
			auto& Slot = Part.Sections.AddDefaulted_GetRef();
			Slot.Id=Id;
			Slot.FirstIndex=Part.Indices.Num();
			Slot.Material=&Material;
		}

		void Face(FVector A,FVector B,FVector C,ECoat Coat)
		{
			const auto Normal = ((B-A)^(C-A)).GetSafeNormal();
			if (Normal.IsNearlyZero()) return;
			const int32 Base=Part.Vertices.Num();
			for (const FVector& Point : {A,B,C})
			{
				auto& V=Part.Vertices.AddDefaulted_GetRef();
				V.SourceVertex=Part.Vertices.Num()-1;
				V.Position=FVector3f(Point);
				V.Normal=FVector3f(Normal);
				V.Tangent=FVector3f((B-A).GetSafeNormal());
				V.UV=FVector2f((float(Coat)+.5f)/16.f,.5f);
				V.Joints.X=Bone;
			}
			Part.Indices.Append({Base,Base+2,Base+1});
			++Part.Sections.Last().NumTriangles;
		}

		void Shell(FVector Origin,FVector Axis,std::initializer_list<FRing> Rings,bool bSquare=false,FVector Right=R)
		{
			Axis.Normalize();
			if (FMath::Abs(Right|Axis)>.96) Right=U;
			const FVector Forward=(Right^Axis).GetSafeNormal();
			Right=Axis^Forward;
			static const FVector2D Bevel[]={{-.63,1},{.63,1},{1,.57},{1,-.57},{.63,-1},{-.63,-1},{-1,-.57},{-1,.57}};
			const int32 N = bSquare?8:10;
			FVector Previous[10];
			ECoat Coat=Metal;
			int32 Row=0;
			for (const auto& Ring : Rings)
			{
				FVector Edge[10];
				const FVector Center=Origin+Axis*Ring.Height+Forward*Ring.Shift;
				for (int32 I=0; I<N; ++I)
				{
					const double Angle=(I-.5)*2*UE_DOUBLE_PI/N;
					const auto Point=bSquare?Bevel[I]:FVector2D(FMath::Sin(Angle),FMath::Cos(Angle));
					Edge[I]=Center+Right*(Point.X*Ring.Width)+Forward*(Point.Y*Ring.Depth);
				}
				for (int32 I=0; I<N; ++I)
				{
					const int32 Next=(I+1)%N;
					if (Row)
					{
						Face(Previous[I],Previous[Next],Edge[Next],Coat);
						Face(Previous[I],Edge[Next],Edge[I],Coat);
					}
					else Face(Center,Edge[Next],Edge[I],Ring.Coat);
					if (Row+1==int32(Rings.size())) Face(Center,Edge[I],Edge[Next],Ring.Coat);
				}
				for (int32 I=0; I<N; ++I) Previous[I]=Edge[I];
				Coat=Ring.Coat;
				++Row;
			}
		}

		void Joint(FVector Center,double Radius,ECoat Finish=Metal)
		{
			Shell(Center,U,{{-.9*Radius,.4*Radius,.4*Radius,Finish},{-.36*Radius,Radius,Radius,Finish},
				{.36*Radius,Radius,Radius,Finish},{.9*Radius,.4*Radius,.4*Radius,Finish}});
		}

		void Build(const FPose& P)
		{
			for (const auto& Position : P) Part.InverseBinds.Emplace(FTransform(-Position).ToMatrixWithScale());
			const auto Lean=(P[Chest]-P[Pelvis]).GetSafeNormal();
			Section("Head");
			Bone=Head;
			const auto H=P[Head];
			Shell(H,Lean,{{-11,5,6,Metal,3},{-7,8,9,Ivory,2},{-3,9,10,Black,1},{3,9.2,10.3,Ivory,1},
				{8,8,9,Pearl},{11,5,6,Pearl},{11.6,2,3,Ivory}},true);
			// Face plates follow the helmet's local plane. The two emitter
			// panels move with the visor bone independently of the jaw.
			const FVector Forward=(R^Lean).GetSafeNormal();
			auto Panel = [&](FVector A,FVector B,FVector C,FVector D,ECoat Tint)
			{
				auto Vertex=[&](FVector V){ return H + R*V.X + Lean*V.Y + Forward*V.Z; };
				A=Vertex(A); B=Vertex(B); C=Vertex(C); D=Vertex(D);
				if ((((B-A)^(C-A))|Forward) < 0.) Swap(B,D);
				Face(A,B,C,Tint);
				Face(A,C,D,Tint);
			};
			Panel({-1,3,11.5},{1,3,11.5},{1,8,9.3},{-1,8,9.3},Copper);
			for (double Side : {-1.,1.})
			{
				Bone=Visor;
				const FVector Top(5.8*Side,1.2,11.62), Bottom(5.8*Side,-.55,11.62);
				Panel({Side,0,11.65},Top,Bottom,{Side,-1.6,11.65},Glow);
				Panel(Top,{8.7*Side,1.6,8.45},{8.7*Side,.49,8.45},Bottom,Cyan);
				Bone=Head;
				Panel({5.4*Side,-3.3,11.4},{7.8*Side,-3,8.8},{5.5*Side,-8,9},{3*Side,-9,10.2},Silver);
			}
			for (int32 S : {-1,1})
				Shell(H+R*(8.9*S)-F*2-U,R*S,{{-1,4.8,4.8,Black},{0,4.8,4.8,Metal},{.6,4,4,Copper},{1,2,2,Copper}},false,U);
			Bone=Jaw;
			const int32 Start=Part.Vertices.Num();
			Shell(P[Jaw],U,{{-2,3,2.5,Metal},{1,4,3,Silver},{3,4,2,Silver}},true);

			Part.Shape="Smile";
			for (int32 Index=Start;Index<Part.Vertices.Num();++Index)
			{
				auto& V=Part.Vertices[Index];
				const float Across=V.Position.Y/4.f;
				V.Delta=FVector3f(.3f,Across,1.6f*Across*Across);
			}

			Section("Torso");
			Bone=Pelvis;
			const auto Center=P[Pelvis];
			Shell(Center,Lean,{{-8,8,7,Rubber},{-2,14,10,Metal},{7,14,10,Black},{11,12,9,Black},{25,12,9,Metal},{45,17,10,Metal}});
			Shell(Center,Lean,{{-7,6,8,Silver,2},{1,13,10,Ivory,1},{6,13,10,Black,1},{7,13,10,Black}},true);
			Shell(Center,Lean,{{7,15,10,Metal},{11,15,10,Line},{12,13,9,Line}},true);
			Bone=Spine;
			for (int32 I=0; I<3; ++I)
			{
				const double K=I*5.7;
				Shell(Center,Lean,{{12+K,10+K*.18,9,Metal,1},{13+K,11+K*.18,10,Line,1.6},{17+K,12+K*.18,10,Rubber,1}},true);
			}
			Bone=Chest;
			Shell(Center,Lean,{{27,12,10,Silver},{32,16,12,Ivory},{42,20,13,Ivory},{48,21,11,Pearl},{53,14,8,Silver},{55,8,7,Metal}},true);
			const FVector Badge=Center+Lean*42+(R^Lean)*13.2;
			const auto Low=Badge-U*10-F*.6;
			const auto Notch=Badge-U*3+F*.3;
			Face(Badge-R*12,Low,Notch,Metal);
			Face(Notch,Low,Badge+R*12,Metal);
			Face(Badge-R*5+F*.1-U,Badge-U*7+F*.7,Badge+R*5+F*.1-U,Copper);
			Face(Badge-R*2.5+F*.6-U*2,Badge-U*5+F*.9,Badge+R*2.5+F*.6-U*2,Glow);
			Shell(P[Chest],Lean,{{-2,8,8,Metal},{4,8,8,Black},{6,6,6,Metal},{15,5,5,Metal}});

			Section("Arms");
			for (int32 S : {-1,1})
			{
				const int32 Arm=S>0?ArmR:ArmL;
				const FVector A=P[Arm], E=P[Arm+1], W=P[Arm+2];
				Bone=Arm;
				Joint(A,8);
				Shell(E,A-E,{{1,4,4,Black},{4,5,5,Silver},{6,6,6,Ivory},{17,7,7,Silver},{19,6,6,Metal},{25,6,6,Metal}});
				Shell(A,A-E,{{-11,7,8,Metal},{-9,9,9,Copper},{-6,10,10,Ivory},{2,10,10,Ivory},{7,7,7,Pearl},{8,4,5,Silver}});
				Shell(A+R*(S*9.4),R*S,{{-1,4,4,Black},{0,4,4,Metal},{.6,3.4,3.4,Copper},{1,2,2,Copper}},false,U);
				Bone=Arm+1;
				Joint(E,5.8,Rubber);
				Shell(E,W-E,{{2,4,5,Black},{5,7,7,Copper},{9,7.5,7.5,Ivory},{14,7,7,Ivory},{23,5,5,Silver},
					{25,5,5,Black},{28,4,4,Metal},{31,4,4,Metal}},true);
				Bone=Arm+2;
				Shell(W,W-E,{{-1,4,4,Rubber},{2,5,5,Metal},{6,5,5,Line},{8,4,4,Black}},true);
				const FVector Wrist=(W-E).GetSafeNormal();
				const FVector Palm=(R^Wrist).GetSafeNormal();
				const FVector Across=Wrist^Palm;
				for (int I=-1; I<=1; ++I) Joint(W+Wrist*8.5+Across*(I*2.85),1.55,Silver);
				Joint(W+Wrist*4+Across*(S*4)+Palm*2.9,2.25,Line);
			}

			Section("Legs");
			for (int32 S : {-1,1})
			{
				const int32 Hip=S>0?HipR:HipL;
				const auto A=P[Hip], K=P[Hip+1], B=P[Hip+2];
				Bone=Hip;
				Joint(A,8);
				Shell(K,A-K,{{2,5,6,Metal},{6,7,7,Silver},{10,8,8,Ivory},{28,9,10,Ivory},{32,9,10,Silver},{35,8,9,Metal},{38,7,7,Rubber}});
				Bone=Hip+1;
				Joint(K,7,Black);
				Shell(K+R*(S*6),R*S,{{-1,5,5,Black},{0,5,5,Metal},{.6,4.2,4.2,Line},{.8,2.35,2.35,Line}},false,U);
				Shell(K+F*5,U,{{-7,4,3,Metal},{-3,6,4,Ivory},{4,6,4,Ivory},{7,4,3,Silver}},true);
				Shell(B,K-B,{{0,5,5,Black},{5,5,6,Metal},{7,6,7,Copper},{10,6,7,Silver},{13,5.5,7,Ivory},
					{28,7.5,9,Ivory},{32,7.5,9,Silver},{36,6,7,Black},{39,5,6,Black}},true);
				const auto Shin=(K-B).GetSafeNormal();
				const auto Front=(R^Shin).GetSafeNormal();
				const auto Side=Shin^Front;
				const auto Top=B+Shin*28+Front*9.1;
				const auto Bottom=B+Shin*13+Front*7.1;
				Face(Bottom-Side*1.8,Bottom+Side*1.8,Top+Side*2.7,Silver);
				Face(Bottom-Side*1.8,Top+Side*2.7,Top-Side*2.7,Silver);
				Bone=Hip+2;
				Joint(B,5);
				Shell(B,U,{{-8,6.5,13,Black,5},{-5,7,14,Line,5},{-4,7,14,Metal,5},{0,7,13,Metal,4},
					{3,6,9,Ivory,2},{6,5,7,Ivory}},true,(R-F*(S*.16)).GetSafeNormal());
			}
		}
	};

	static void Actions(UEAnimMotionProgram& Program)
	{
		Program.Entry="Guard";
		for (FName Id : {FName("Armed"),FName("Alive"),FName("Can move")})
		{
			auto& Input=Program.Inputs.AddDefaulted_GetRef();
			Input.Id=Id;
			Input.Type=EEAnimInputType::Boolean;
			Input.DefaultValue=1;
		}
		auto& Upper=Program.Masks.AddDefaulted_GetRef();
		Upper.Id="Upper body";
		Upper.Weights.Add(Names[Visor],1.f);
		for (int32 I=Spine; I<=HandL; ++I)
			Upper.Weights.Add(Names[I],I==Chest?.65f:I==Head?.5f:1.f);
		Upper.Weights[Names[ArmR]]=.90f;
		Upper.Weights[Names[ElbowR]]=.95f;
		auto& Full=Program.Masks.AddDefaulted_GetRef();
		Full.Id="Full body";
		for (const auto& Name : Names) Full.Weights.Add(Name,1.f);
		auto& Arm=Program.Masks.AddDefaulted_GetRef();
		Arm.Id="Right arm";
		for (int32 I=ArmR; I<=HandR; ++I) Arm.Weights.Add(Names[I],1.f);
		auto& Base=Program.Layers.AddDefaulted_GetRef();
		Base.Id="Locomotion";
		Base.Mask="Full body";
		Base.Mode=EEAnimLayerMode::Base;
		Base.Priority=-20;
		auto& Action=Program.Layers.AddDefaulted_GetRef();
		Action.Id="Melee action";
		Action.Mask="Upper body";
		Action.Priority=10;

		// Optional parallel clips are controlled by scalar inputs. With every
		// value at zero, the authored combat pose remains unchanged.
		auto& AimInput=Program.Inputs.AddDefaulted_GetRef();
		AimInput.Id="Aim input";
		auto& SpeedInput=Program.Inputs.AddDefaulted_GetRef();
		SpeedInput.Id="Speed";
		auto& Aim=Program.Layers.AddDefaulted_GetRef();
		Aim.Id="Aim offset";
		Aim.Mask="Upper body";
		Aim.Mode=EEAnimLayerMode::Additive;
		Aim.Weight=.36f;
		Aim.ConfidenceInput="Aim input";
		Aim.Priority=20;
		auto& Stride=Program.Layers.AddDefaulted_GetRef();
		Stride.Id="Forward motion";
		Stride.Mask="Full body";
		Stride.ConfidenceInput="Speed";
		Stride.Priority=-10;
		auto& Dodge=Program.Layers.AddDefaulted_GetRef();
		Dodge.Id="Evasion";
		Dodge.Mask="Full body";
		Dodge.Priority=30;
		// Raise "Grip target" to put the right arm back on its guard after the aim
		// offset has moved it. Raise "Final hand" to hold the arm there against
		// everything else, including faces and contacts.
		for (const bool bLock : {false,true})
		{
			auto& Signal=Program.Inputs.AddDefaulted_GetRef();
			Signal.Id=bLock?"Final hand":"Grip target";
			auto& Hold=Program.Layers.AddDefaulted_GetRef();
			Hold.Id=bLock?"Socket lock":"Grip IK";
			Hold.Mask="Right arm";
			Hold.Mode=bLock?EEAnimLayerMode::Protect:EEAnimLayerMode::Correction;
			Hold.Weight=bLock?1.f:.85f;
			Hold.ConfidenceInput=Signal.Id;
			Hold.Priority=bLock?50:40;
		}

		auto AddGroup=[&](FName GroupId,FName Entry)
		{
			auto& Group=Program.Groups.AddDefaulted_GetRef();
			Group.Id=GroupId;
			Group.Entry=Entry;
		};
		AddGroup("Combat","Guard");
		AddGroup("Stance","Guard stance");
		AddGroup("Locomotion","Forward loop");
		AddGroup("Aim","Aim offset");
		AddGroup("Grip","Grip pose");
		AddGroup("Lock","Locked pose");
		AddGroup("Handoff",NAME_None);
		for (FName Id : {FName("Guard"),FName("Windup"),FName("Strike"),FName("Recover"),FName("Evade")})
		{
			const int32 Index=Program.States.Num();
			auto& State=Program.States.AddDefaulted_GetRef();
			State.Id=Id;
			State.Clip=Clips[Index];
			State.bLoop=Index==0;
			State.Group="Combat";
			State.Layer=Index==4 ? "Evasion":"Melee action";
			constexpr double Hold[]={0.,.08,.12,.09,.06};
			State.HoldSeconds=Hold[Index];
		}
		// Keep feet in the planted combat stance while masked actions change.
		auto& Stance=Program.States.AddDefaulted_GetRef();
		Stance.Id="Guard stance";
		Stance.Group="Stance";
		Stance.Layer="Locomotion";
		Stance.Clip=Clips[0];
		Stance.bLoop=true;
		auto& Walk=Program.States.AddDefaulted_GetRef();
		Walk.Id="Forward loop";
		Walk.Group="Locomotion";
		Walk.Layer="Forward motion";
		Walk.Clip=Clips[5];
		Walk.bLoop=true;
		auto& Offset=Program.States.AddDefaulted_GetRef();
		Offset.Id="Aim offset";
		Offset.Group="Aim";
		Offset.Layer="Aim offset";
		Offset.Clip=Clips[0];
		Offset.Rate=0.f;
		for (const bool bLock : {false,true})
		{
			auto& Guard=Program.States.AddDefaulted_GetRef();
			Guard.Id=bLock?"Locked pose":"Grip pose";
			Guard.Group=bLock?"Lock":"Grip";
			Guard.Layer=bLock?"Socket lock":"Grip IK";
			Guard.Clip=Clips[0];
			Guard.bLoop=true;
		}
		auto Rule=[&](FName From,FName To,FName Trigger,FName Guard,int32 Priority,double At)
		{
			auto& Link=Program.Rules.AddDefaulted_GetRef();
			Link.Id=Link.Trigger=Trigger;
			Link.From=From;
			Link.To=To;
			Link.Guard=Guard;
			Link.Threshold=.5;
			Link.Priority=Priority;
			Link.QueueSeconds=.18;
			Link.BlendSeconds=To=="Evade"?.12:.09;
			if (At>=0)
			{
				auto& Event=Program.Cues.AddDefaulted_GetRef();
				Event.Id=Event.Trigger=Trigger;
				// The opening command belongs to the full loop. Re-entering
				// Guard during recovery must not restart its attack timer.
				Event.State=Trigger=="Attack" ? FName("Forward loop") : From;
				Event.Time=At;
			}
		};
		Rule("Guard","Windup","Attack","Armed",60,.3);
		Rule("Windup","Strike","Ready","Alive",80,.2);
		Rule("Strike","Recover","Complete","Alive",40,.34);
		Rule("Strike","Evade","Evade","Can move",95,-1);
		// An evade can only break the strike before its last 80 ms.
		Program.Rules.Last().Close=.26;
		Rule("Recover","Guard","End",NAME_None,10,.41);
		Rule("Evade","Guard","Land",NAME_None,10,.41);
		auto Claim=[&](FName Id,FName State,FName Owner,double At,double End)
		{
			auto& Window=Program.Cues.AddDefaulted_GetRef();
			Window.Id=Id;
			Window.State=State;
			Window.Time=At;
			Window.End=End;
			Window.bWindow=true;
			Window.Claim=Owner;
		};
		Claim("Raise","Windup","Arm",0.,.2);
		Claim("Grip","Strike","Upper body",.02,.34);
		Claim("Lower","Recover","Release",0.,.29);
		auto& Reach=Program.Constraints.AddDefaulted_GetRef();
		Reach.Id="Grip target";
		Reach.Joint="hand_l";
		Reach.Pole=FVector(-.6,-.39,-1);
		// Bake the goal from the hand at impact. A target beyond the arm
		// span would lock the elbow and pull the grip above the strike.
		Reach.Target=Pose(2,.14/.34)[HandL];
		Reach.Iterations=6;
		Reach.Priority=90;
		Reach.Weight=.85f;
		Reach.WarpStart=.52;
		Reach.WarpEnd=.76;
		auto& Plant=Program.Constraints.AddDefaulted_GetRef();
		Plant.Id="Plant left";
		Plant.Joint=Names[FootL];
		Plant.Target=Pose(0,0)[FootL];
		Plant.Priority=80;
		Plant.bPlant=true;
		Plant.WarpStart=.3;
		Plant.WarpEnd=.74;
		Plant.MaxDistance=12;
		Plant.Pole=F;
		Plant.Weight=.85f;
		Plant.Iterations=4;
		for (int I=0; I<2; ++I)
		{
			// Scene roles are sampled on the shared scene clock, outside the locomotion tracks.
			auto& Transfer=Program.States.AddDefaulted_GetRef();
			Transfer.Id=I?"Receive":"Offer";
			Transfer.Group="Handoff";
			Transfer.Clip=Clips[6+I];
			auto& Role=Program.Roles.AddDefaulted_GetRef();
			Role.Id=I?"Receiver":"Giver";
			Role.State=Transfer.Id;
			Role.Beat=TransferBeat;
			Role.Marker="Grab";
			Role.Anchor=FTransform(FVector(0,0,119));
			Role.Socket=I?"Receive":"Offer";
			Role.bAlignSocket=true;
			Role.Claim=Role.Id;
		}
		const auto Bind=Pose(INDEX_NONE,0);
		auto Solid=[&](int32 Joint,int32 Parent,EEAnimShape Shape,FVector Extent,double Mass,double Limit) -> FEAnimBody&
		{
			auto& Body=Program.Bodies.AddDefaulted_GetRef();
			Body.Id=Body.Joint=Names[Joint];
			Body.bRoot=Parent==INDEX_NONE;
			if (!Body.bRoot) Body.Parent=Names[Parent];
			Body.Shape=Shape;
			Body.Extent=Extent;
			Body.Mass=Mass;
			Body.LimitDegrees=Limit;
			return Body;
		};
		Solid(Pelvis,INDEX_NONE,EEAnimShape::Box,FVector(9,14,9),12,0);
		// The torso hangs below the shoulder joint and bends at the waist.
		auto& Torso=Solid(Chest,Pelvis,EEAnimShape::Capsule,FVector(12,12,21),8,25);
		Torso.Offset.SetTranslation((Bind[Spine]-Bind[Chest])*.4);
		Torso.Pivot=(Bind[Spine]-Bind[Chest])*.6;
		Solid(Head,Chest,EEAnimShape::Sphere,FVector(10),4,35).Pivot=-U*10;
		// Limb capsules run from their joint to the next one, along local X.
		auto Limb=[&](int32 Joint,int32 Parent,double Radius,double Mass,double Limit)
		{
			const FVector Bone=Bind[Joint+1]-Bind[Joint];
			const double Length=Bone.Length();
			auto& Body=Solid(Joint,Parent,EEAnimShape::Capsule,FVector(Length*.5,Radius,Radius),Mass,Limit);
			Body.Offset=FTransform(FQuat::FindBetweenNormals(F,Bone/Length),Bone*.5);
			Body.Pivot=-F*(Length*.5);
		};
		for (const int32 Shoulder : {int32(ArmR),int32(ArmL)})
		{
			Limb(Shoulder,Chest,6,2,75);
			Limb(Shoulder+1,Shoulder,5,1.5,125);
		}
		for (const int32 Hip : {int32(HipR),int32(HipL)})
		{
			Limb(Hip,Pelvis,8,6,85);
			Limb(Hip+1,Hip,6,4,130);
		}
		auto& Voice=Program.Channels.AddDefaulted_GetRef();
		Voice.Id="Jaw open";
		Voice.Head="Atlas";
		Voice.Joint="jaw";
		Voice.Type=EEAnimFaceType::Jaw;
		Voice.Degrees=18;
		auto* Curve=Voice.Curve.GetRichCurve();
		// Three voiced intervals with closed-jaw boundaries for scrubbing.
		Curve->AddKey(.08f,0);
		Curve->AddKey(.14f,.41f);
		Curve->AddKey(.22f,.32f);
		Curve->AddKey(.37f,.17f);
		Curve->AddKey(.49f,.53f);
		Curve->AddKey(.62f,0);
		Curve->AddKey(.64f,.36f);
		Curve->AddKey(.8f,.5f);
		Curve->AddKey(.92f,.22f);
		Curve->AddKey(1.09f,.49f);
		Curve->AddKey(1.17f,0);
		Curve->AddKey(1.18f,0);
		Curve->AddKey(1.25f,.28f);
		Curve->AddKey(1.43f,.45f);
		Curve->AddKey(1.52f,0);

		auto& Smile=Program.Channels.AddDefaulted_GetRef();
		Smile.Id=Smile.Shape="Smile";
		Smile.Head="Atlas";
		auto* Corners=Smile.Curve.GetRichCurve();
		Corners->AddKey(0.f,.05f);
		Corners->AddKey(.22f,.78f);
		Corners->AddKey(.38f,.33f);
		Corners->AddKey(.64f,.62f);
		Corners->AddKey(1.f,.12f);
		Corners->AddKey(1.28f,.73f);
		Corners->AddKey(1.6f,.05f);

		auto& Blink=Program.Channels.AddDefaulted_GetRef();
		Blink.Id="Blink";
		Blink.Head="Atlas";
		Blink.Type=EEAnimFaceType::Blink;
		Blink.Joint=Names[Visor];
		Blink.Degrees=82.f;
		auto* Shutter=Blink.Curve.GetRichCurve();
		Blink.Semantic="Lids";
		Shutter->AddKey(.72f,0);
		Shutter->AddKey(.765f,1.f);
		Shutter->AddKey(.83f,0);

		auto& Gaze=Program.Channels.AddDefaulted_GetRef();
		Gaze.Id="Gaze";
		Gaze.Head="Atlas";
		Gaze.Type=EEAnimFaceType::Gaze;
		Gaze.Joint=Names[Head];
		Gaze.Axis=U;
		Gaze.Degrees=12.f;
		auto* Look=Gaze.Curve.GetRichCurve();
		Gaze.Semantic="Look at focus";
		Look->AddKey(.32f,0);
		Look->AddKey(.45f,.6f);
		Look->AddKey(.64f,.45f);
		Look->AddKey(.98f,0);

		// Simulation controls in chest space. The top edge follows the
		// shoulders and the free rows are integrated by FEAnimFabric.
		auto& Cape=Program.Garments.AddDefaulted_GetRef();
		Cape.Id="Cape";
		Cape.Driver=Names[Chest];
		Cape.Stiffness=.9f;
		Cape.Colliders.Emplace(0.,0.,-20.,14.);
		Cape.Colliders.Emplace(-3.,0.,-49.,14.);
		constexpr int32 Width=8, Height=6;
		for (int32 Y=0; Y<Height; ++Y)
		{
			for (int32 X=0; X<Width; ++X)
			{
				const double S=double(X)/(Width-1), T=double(Y)/(Height-1);
				const int32 V=Cape.Rest.Add(FVector(-14.-29.*T+FMath::Cos(S*6*UE_DOUBLE_PI)*2.7,
					(S-.5)*(34.+24.*T),-T*106.));
				if (Y==0 && (X==0 || X==2 || X==5 || X==Width-1))
				{
					auto& Pin=Cape.Pins.AddDefaulted_GetRef();
					Pin.Driver=Cape.Driver;
					Pin.Vertex=V;
					Pin.Offset=Cape.Rest[V];
				}
				if (X>0) Cape.Seams.Emplace(V-1,V);
				if (Y>0) Cape.Seams.Emplace(V-Width,V);
				if (X>0 && Y>0)
				{
					Cape.Seams.Emplace(V-Width-1,V);
					Cape.Triangles.Emplace(V-Width-1,V-Width,V);
					Cape.Triangles.Emplace(V-Width-1,V,V-1);
				}
			}
		}
	}

	template<class T> static T* Sibling(const UEAnimMotionProgram& Program,const TCHAR* Suffix)
	{
		if (Program.GetOutermost()==GetTransientPackage())
		{
			const FName Label(Suffix+1);
			const FName Unique=FindObject<UObject>(GetTransientPackage(),Suffix+1)
				? MakeUniqueObjectName(GetTransientPackage(),T::StaticClass(),Label) : Label;
			return NewObject<T>(GetTransientPackage(),Unique,RF_Transient);
		}
		FString Package,Name;
		FAssetToolsModule::GetModule().Get().CreateUniqueAssetName(Program.GetOutermost()->GetName(),Suffix,Package,Name);
		return NewObject<T>(CreatePackage(*Package),*Name,RF_Transactional);
	}
}

bool EAnimStudio::CreateAtlas(UEAnimMotionProgram& Program,FString& Message,TArray<TWeakObjectPtr<UPackage>>* Linked)
{
	using namespace Atlas;
	const bool bTransient=Program.GetOutermost()==GetTransientPackage();
	if (!bTransient && (!Program.IsAsset() || !FPackageName::IsValidLongPackageName(Program.GetOutermost()->GetName(),false)))
	{
		Message=TEXT("Create the program in a writable content folder.");
		return false;
	}
	if (Program.Bank || Program.Quality || !Program.Entry.IsNone() || !Program.States.IsEmpty())
	{
		Message=TEXT("Create a new blank Motion Program for Atlas.");
		return false;
	}
	for (FName List : EAnimEditor::Lists(&Program))
		if (!EAnimEditor::Ids(&Program,List).IsEmpty()) { Message=TEXT("The program already contains records."); return false; }

	TStrongObjectPtr<UEAnimRigBinding> Rig(Sibling<UEAnimRigBinding>(Program,TEXT("_Atlas")));
	TStrongObjectPtr<UEAnimMotionBank> Bank(Sibling<UEAnimMotionBank>(Program,TEXT("_Combat")));
	TStrongObjectPtr<UEAnimPart> Part(Sibling<UEAnimPart>(Program,TEXT("_Armor")));
	TStrongObjectPtr<UEAnimQualityProfile> Profile(Sibling<UEAnimQualityProfile>(Program,TEXT("_Desktop")));
	TStrongObjectPtr<UMaterial> Material(Sibling<UMaterial>(Program,TEXT("_Finish")));
	TStrongObjectPtr<UTexture2D> Palette(Sibling<UTexture2D>(Program,TEXT("_Coatings")));
	TStrongObjectPtr<UEAnimMotionProgram> Draft(NewObject<UEAnimMotionProgram>());
	const auto Bind=Pose(INDEX_NONE,0);
	Skeleton(*Rig,Bind);
	if (!Motions(*Bank,*Rig,Bind,Message)) return false;
	Part->Rig=Rig.Get();
	Part->RigSignature=Rig->Signature();
	FArmor{*Part,*Material}.Build(Bind);
	if (!Part->Validate(*Rig,Message)) return false;
	auto& Slot=Bank->Parts.AddDefaulted_GetRef();
	Slot.Id="Armor";
	Slot.Part=Part.Get();
	Draft->Bank=Bank.Get();
	Draft->Quality=Profile.Get();
	Profile->GpuMs=3.6;
	Profile->ResidentMiB=256;
	Profile->MaxAgeMs=33;
	Actions(*Draft);
	if (!EAnimEditor::Validate(Draft.Get(),Message)) return false;
	Paint(*Palette,*Material);
	if (!bTransient)
	{
		for (UObject* Asset : TArray<UObject*>{Palette.Get(),Material.Get(),Rig.Get(),Part.Get(),Bank.Get(),Profile.Get()})
		{
			FEAnimImporter::Publish(Asset);
			if (Linked) Linked->Add(Asset->GetOutermost());
		}
	}
	const FScopedTransaction Tx(NSLOCTEXT("EAnimStudio","Atlas","Create Atlas motion program"),!bTransient);
	Program.Modify();
	Program.Bank=Bank.Get();
	Program.Quality=Profile.Get();
	Program.Entry=Draft->Entry;
	Program.Inputs=MoveTemp(Draft->Inputs);
	Program.Groups=MoveTemp(Draft->Groups);
	Program.States=MoveTemp(Draft->States);
	Program.Layers=MoveTemp(Draft->Layers);
	Program.Masks=MoveTemp(Draft->Masks);
	Program.Rules=MoveTemp(Draft->Rules);
	Program.Cues=MoveTemp(Draft->Cues);
	Program.Constraints=MoveTemp(Draft->Constraints);
	Program.Roles=MoveTemp(Draft->Roles);
	Program.Bodies=MoveTemp(Draft->Bodies);
	Program.Channels=MoveTemp(Draft->Channels);
	Program.Garments=MoveTemp(Draft->Garments);
	Program.PostEditChange();
	Message=TEXT("Atlas created. Press Ctrl S to save the program and linked assets.");
	return true;
}
