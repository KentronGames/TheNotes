// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotePath.h"

#include "DynamicMeshBuilder.h"
#include "Materials/MaterialRenderProxy.h"
#include "MeshElementCollector.h"
#include "PrimitiveSceneProxy.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "Components/BillboardComponent.h"
#include "Engine/Engine.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialDomain.h"
#include "Engine/World.h"

#include "TheNotesModule.h"
#include "TheNotesSettings.h"

namespace TheNotePathLocal
{
// How far apart the points the arrow is drawn through are. Fine enough that a curve reads as a curve.
static constexpr double SampleStep = 25.0;

// The band is a quarter metre wide: a line to follow, not a lane (owner, 2026-12-01: half the first width).
static constexpr double BodyWidth = 25.0;

// The head at the end: wider than the band and long enough to read the direction from across a room.
static constexpr double HeadWidth = 65.0;
static constexpr double HeadLength = 70.0;

// How much of a short path the head may take, so a short arrow is still mostly band.
static constexpr double HeadShareOfShortPath = 0.45;

// The arrow floats this far over its corners, so a path drawn on the floor is not lost in the floor.
static constexpr double Lift = 3.0;

// Dashes of the other way, along the band.
static constexpr double DashLength = 80.0;

/**
 * Draws the path as a flat arrow: a band a quarter metre wide through its corners and a triangular head at its end, lying
 * in the plane of the walk (tilted along a slope, never turned towards the camera), a few centimetres over the corners.
 * Drawn in the path's look (#Notes -> Path Looks: M_NotePath and its instances - a colour, chevrons running along the
 * walk, a pulse); U of the mesh runs along the walk in metres, V across the band. With no look, one debug colour.
 * Both faces. Clicking the arrow selects the path - it is the path, there is no separate mark.
 */
class FTheNotePathSceneProxy final : public FPrimitiveSceneProxy
{
public:
    FTheNotePathSceneProxy(const UTheNotePathSpline* Component)
        : FPrimitiveSceneProxy(Component)
        , Points(Component->SampleWorld())
        , Colour(Component->Colour)
        , bDashed(Component->bDashed)
        , bTintLook(Component->bTintLook)
    {
        bWillEverBeLit = false;
        if(Component->Look)
        {
            LookProxy = Component->Look->GetRenderProxy();
            LookRelevance = Component->Look->GetRelevance_Concurrent(GetScene().GetShaderPlatform());
        }
    }

    virtual SIZE_T GetTypeHash() const override
    {
        static size_t UniquePointer;
        return reinterpret_cast<size_t>(&UniquePointer);
    }

    virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

    uint32 GetAllocatedSize() const { return FPrimitiveSceneProxy::GetAllocatedSize() + Points.GetAllocatedSize(); }

    virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
    {
        FPrimitiveViewRelevance Result;
        Result.bDrawRelevance = IsShown(View);
        Result.bDynamicRelevance = true;
        Result.bShadowRelevance = false;
        if(LookProxy)
        {
            LookRelevance.SetPrimitiveViewRelevance(Result);
            Result.bRenderInMainPass = true;
            return Result;
        }
        // Without these the mesh reaches only the selection outline, never the colour (2026-12-01): the debug material's
        // blend mode is not read here, so both passes are asked for, as the engine's line batcher does.
        Result.bRenderInMainPass = true;
        Result.bOpaque = true;
        Result.bSeparateTranslucency = true;
        Result.bNormalTranslucency = true;
        Result.bEditorPrimitiveRelevance = UseEditorCompositing(View);
        return Result;
    }

    virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override
    {
        if(Points.Num() < 2 || (LookProxy == nullptr && (GEngine == nullptr || GEngine->DebugMeshMaterial == nullptr)))
        {
            return;
        }

        for(int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
        {
            if(!(VisibilityMap & (1 << ViewIndex)))
            {
                continue;
            }

            FDynamicMeshBuilder Builder(Views[ViewIndex]->GetFeatureLevel());
            BuildArrow(Builder);

            // The look draws itself; the note's own colour, when set, is laid over its Color. Without a look, the
            // engine's debug-mesh material in the path's colour (it glows white in a dark room - the reason for looks).
            const FMaterialRenderProxy* Material = LookProxy;
            if(Material == nullptr || bTintLook)
            {
                FMaterialRenderProxy* const Coloured = Material ? new FColoredMaterialRenderProxy(Material, FLinearColor(Colour), FName(TEXT("Color"))) : new FColoredMaterialRenderProxy(GEngine->DebugMeshMaterial->GetRenderProxy(), FLinearColor(Colour));
                Collector.RegisterOneFrameMaterialProxy(Coloured);
                Material = Coloured;
            }
            Builder.GetMesh(FMatrix::Identity, Material, SDPG_World, true, false, ViewIndex, Collector);
        }
    }

private:
    /** Sideways across the walk at this direction, level: the band lies flat whatever the slope. */
    static FVector Across(const FVector& Direction)
    {
        const FVector Side = FVector::CrossProduct(FVector::UpVector, Direction).GetSafeNormal();
        return Side.IsNearlyZero() ? FVector::RightVector : Side;
    }

    /** A stretch of band from A to B, HalfA and HalfB wide; U along the walk in metres (UA at A, UB at B), V across. */
    static void AddQuad(FDynamicMeshBuilder& Builder, const FVector& A, const FVector& B, const FVector& SideA, const FVector& SideB, const double HalfA, const double HalfB, const double UA, const double UB)
    {
        const FVector Up = FVector::UpVector * Lift;
        const auto Vertex = [&Builder](const FVector& At, const double U, const double V) { return Builder.AddVertex(FVector3f(At), FVector2f(static_cast<float>(U), static_cast<float>(V)), FVector3f(1, 0, 0), FVector3f(0, 1, 0), FVector3f(0, 0, 1), FColor::White); };
        const int32 V0 = Vertex(A + Up - SideA * HalfA, UA, 0.0);
        const int32 V1 = Vertex(A + Up + SideA * HalfA, UA, 1.0);
        const int32 V2 = Vertex(B + Up + SideB * HalfB, UB, HalfB > 0.0 ? 1.0 : 0.5);
        const int32 V3 = Vertex(B + Up - SideB * HalfB, UB, HalfB > 0.0 ? 0.0 : 0.5);
        Builder.AddTriangle(V0, V1, V2);
        Builder.AddTriangle(V0, V2, V3);
    }

    void BuildArrow(FDynamicMeshBuilder& Builder) const
    {
        // Where along the walk each sample stands.
        TArray<double> Along;
        Along.Reserve(Points.Num());
        Along.Add(0.0);
        for(int32 Index = 1; Index < Points.Num(); ++Index)
        {
            Along.Add(Along.Last() + FVector::Dist(Points[Index - 1], Points[Index]));
        }
        const double Total = Along.Last();
        const double Head = FMath::Min(HeadLength, Total * HeadShareOfShortPath);
        const double BodyEnd = Total - Head;

        // The band, stretch by stretch up to the head's base; each joint shares the mean of its two stretches' sides,
        // so a curve has no gaps. A dashed band leaves every other dash out.
        const auto SideAt = [this](const int32 Index)
        {
            const FVector In = Index > 0 ? (Points[Index] - Points[Index - 1]) : FVector::ZeroVector;
            const FVector Out = Index + 1 < Points.Num() ? (Points[Index + 1] - Points[Index]) : FVector::ZeroVector;
            return Across((In.GetSafeNormal() + Out.GetSafeNormal()).GetSafeNormal());
        };
        for(int32 Index = 1; Index < Points.Num() && Along[Index - 1] < BodyEnd; ++Index)
        {
            const double Middle = (Along[Index - 1] + FMath::Min(Along[Index], BodyEnd)) * 0.5;
            if(bDashed && FMath::Fmod(Middle, DashLength * 2.0) >= DashLength)
            {
                continue;
            }
            FVector End = Points[Index];
            FVector EndSide = SideAt(Index);
            if(Along[Index] > BodyEnd)
            {
                const double Share = (BodyEnd - Along[Index - 1]) / FMath::Max(Along[Index] - Along[Index - 1], UE_KINDA_SMALL_NUMBER);
                End = FMath::Lerp(Points[Index - 1], End, Share);
                EndSide = Across(Points[Index] - Points[Index - 1]);
            }
            const double EndAlong = FMath::Min(Along[Index], BodyEnd);
            AddQuad(Builder, Points[Index - 1], End, SideAt(Index - 1), EndSide, BodyWidth * 0.5, BodyWidth * 0.5, Along[Index - 1] / 100.0, EndAlong / 100.0);
        }

        // The head: one flat triangle from its base, across the walk, to the last point.
        int32 BaseIndex = Points.Num() - 1;
        while(BaseIndex > 0 && Along[BaseIndex - 1] > BodyEnd)
        {
            --BaseIndex;
        }
        const double BaseShare = BaseIndex > 0 ? (BodyEnd - Along[BaseIndex - 1]) / FMath::Max(Along[BaseIndex] - Along[BaseIndex - 1], UE_KINDA_SMALL_NUMBER) : 0.0;
        const FVector Base = BaseIndex > 0 ? FMath::Lerp(Points[BaseIndex - 1], Points[BaseIndex], BaseShare) : Points[0];
        const FVector Tip = Points.Last();
        const FVector Side = Across(Tip - Base);
        AddQuad(Builder, Base, Tip, Side, Side, HeadWidth * 0.5, 0.0, BodyEnd / 100.0, Total / 100.0);
    }

    TArray<FVector> Points;
    FColor Colour;
    bool bDashed = false;
    bool bTintLook = false;
    const FMaterialRenderProxy* LookProxy = nullptr;
    FMaterialRelevance LookRelevance;
};
}

UTheNotePathSpline::UTheNotePathSpline(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
    bIsEditorOnly = true;
    SetHiddenInGame(true);
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetGenerateOverlapEvents(false);
    CastShadow = false;
}

TArray<FVector> UTheNotePathSpline::SampleWorld() const
{
    TArray<FVector> Points;
    const double Length = GetSplineLength();
    if(GetNumberOfSplinePoints() < 2 || Length <= UE_KINDA_SMALL_NUMBER)
    {
        return Points;
    }

    const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / TheNotePathLocal::SampleStep));
    Points.Reserve(Steps + 1);
    for(int32 Step = 0; Step <= Steps; ++Step)
    {
        Points.Add(GetLocationAtDistanceAlongSpline(Length * Step / Steps, ESplineCoordinateSpace::World));
    }
    return Points;
}

void UTheNotePathSpline::GetUsedMaterials(TArray<UMaterialInterface*>& OutMaterials, bool bGetDebugMaterials) const
{
    Super::GetUsedMaterials(OutMaterials, bGetDebugMaterials);
    if(Look)
    {
        OutMaterials.Add(Look);
    }
}

FPrimitiveSceneProxy* UTheNotePathSpline::CreateSceneProxy()
{
    return new TheNotePathLocal::FTheNotePathSceneProxy(this);
}

FBoxSphereBounds UTheNotePathSpline::CalcBounds(const FTransform& LocalToWorld) const
{
    // Widened by the arrow head, which reaches past the last corner's own point.
    return Super::CalcBounds(LocalToWorld).ExpandBy(TheNotePathLocal::HeadLength);
}

void UTheNotePathSpline::UpdateSpline()
{
    // A path is straight from corner to corner, as it was drawn (owner, 2026-12-02): the record keeps only corners, so
    // a curve would come back from every write anyway. A corner Alt-dragged out or set to Curve is made straight here.
    for(int32 Index = 0; Index < GetNumberOfSplinePoints(); ++Index)
    {
        if(GetSplinePointType(Index) != ESplinePointType::Linear)
        {
            SetSplinePointType(Index, ESplinePointType::Linear, false);
        }
    }
    Super::UpdateSpline();

    // The arrow is baked into the proxy from the spline's points; a corner moved, added or removed has to rebuild it.
    MarkRenderStateDirty();
    UpdateBounds();

    // A corner moved on the spline itself moves its handle too.
    if(ATheNotePath* Path = Cast<ATheNotePath>(GetOwner()))
    {
        Path->SyncCornersFromSpline();
    }
}

ATheNotePath::ATheNotePath()
{
    Spline = CreateDefaultSubobject<UTheNotePathSpline>(TEXT("Path"));
    Spline->SetupAttachment(RootComponent);
    Spline->ClearSplinePoints(true);
}

TArray<FVector> ATheNotePath::CornerLocations() const
{
    TArray<FVector> InWorld;
    const int32 Count = Spline->GetNumberOfSplinePoints();
    InWorld.Reserve(Count);
    for(int32 Index = 0; Index < Count; ++Index)
    {
        InWorld.Add(Spline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World));
    }
    return InWorld;
}

FTheNoteRecord ATheNotePath::ToRecord() const
{
    FTheNoteRecord Out = Super::ToRecord();
    const TArray<FVector> InWorld = CornerLocations();

    // The labels belong to stretches, and the spline knows nothing about them: a corner added or removed in the
    // viewport would shift every label after it by one. Same count keeps them by index; a different count gives
    // each corner the label of the old corner standing where it stands, and a new corner none.
    TArray<FTheNotePathPoint> Path;
    Path.Reserve(InWorld.Num());
    for(int32 Index = 0; Index < InWorld.Num(); ++Index)
    {
        FTheNotePathPoint Point;
        Point.Location = InWorld[Index];
        if(InWorld.Num() == Record.Path.Num())
        {
            Point.Label = Record.Path[Index].Label;
        }
        else if(const FTheNotePathPoint* Old = Record.Path.FindByPredicate([&Point](const FTheNotePathPoint& Each) { return FVector::DistSquared(Each.Location, Point.Location) < 50.0 * 50.0; }))
        {
            Point.Label = Old->Label;
        }
        Path.Add(MoveTemp(Point));
    }
    if(Path.Num() > 0)
    {
        Out.Path = MoveTemp(Path);
    }
    return Out;
}

void ATheNotePath::ApplyRecord(const FTheNoteRecord& InRecord)
{
    Super::ApplyRecord(InRecord);
    ApplyPathToSpline();
    ApplyLook();
}

void ATheNotePath::ApplyPathToSpline()
{
    if(Record.Path.Num() == 0)
    {
        return;
    }

    TArray<FVector> World;
    World.Reserve(Record.Path.Num());
    for(const FTheNotePathPoint& Point : Record.Path)
    {
        World.Add(Point.Location);
    }
    {
        TGuardValue<bool> Syncing(bSyncing, true);
        Spline->SetSplinePoints(World, ESplineCoordinateSpace::World, true);
    }
    SyncCornersFromSpline();
}

void ATheNotePath::ApplyCornersToSpline()
{
    if(Corners.Num() < 2 || bSyncing)
    {
        return;
    }
    TArray<FVector> World;
    World.Reserve(Corners.Num());
    for(const FVector& Corner : Corners)
    {
        World.Add(GetActorTransform().TransformPosition(Corner));
    }
    TGuardValue<bool> Syncing(bSyncing, true);
    Spline->SetSplinePoints(World, ESplineCoordinateSpace::World, true);
}

void ATheNotePath::SyncCornersFromSpline()
{
    if(bSyncing)
    {
        return;
    }
    const FTransform Transform = GetActorTransform();
    Corners.Reset();
    for(const FVector& Corner : CornerLocations())
    {
        Corners.Add(Transform.InverseTransformPosition(Corner));
    }
}

void ATheNotePath::ApplyLook()
{
    const FTheNoteKind* Kind = UTheNotesSettings::FindKind(Record.Kind);
    Spline->Colour = Record.bOverrideIconTint ? Record.IconTint : Kind ? Kind->Tint : FColor(230, 40, 40);
    Spline->bDashed = Record.PathStyle == ETheNotePathStyle::Dashed;
    Spline->Look = UTheNotesSettings::ResolvePathLook(Record.PathLook);
    Spline->bTintLook = Record.bOverrideIconTint;
    Spline->MarkRenderStateDirty();
}

void ATheNotePath::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    ApplyLook();

#if WITH_EDITORONLY_DATA
    // A path is the arrow on the floor and nothing else: a mark at its start would stand in front of what it draws.
    // The band itself is what is clicked and hovered.
    if(UBillboardComponent* Sprite = GetSprite())
    {
        Sprite->SetVisibility(false);
    }
#endif
}

#if WITH_EDITOR
void ATheNotePath::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
    const FName Member = Event.MemberProperty ? Event.MemberProperty->GetFName() : NAME_None;
    const FName Changed = Event.GetPropertyName();

    if(Member == GET_MEMBER_NAME_CHECKED(ATheNotePath, Corners))
    {
        // A handle dragged, or a corner typed in: the spline follows, and the corner stays exactly where it was put.
        ApplyCornersToSpline();
    }
    else if(Changed == GET_MEMBER_NAME_CHECKED(FTheNotePathPoint, Location))
    {
        // A corner's coordinates typed into the record.
        ApplyPathToSpline();
    }
    // Anything else - the title, the text, a label, the style - leaves the corners where the viewport put them: the
    // record's corners are only written at the next save, and applying them here would undo a drag not yet saved.
    Super::PostEditChangeProperty(Event);
}
#endif
