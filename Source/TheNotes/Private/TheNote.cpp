// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNote.h"

#include "Components/BillboardComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Level.h"
#include "Engine/Texture2D.h"

#include "TheNotesModule.h"
#include "TheNotesSettings.h"

#define LOCTEXT_NAMESPACE "TheNote"

ATheNote::ATheNote()
{
    PrimaryActorTick.bCanEverTick = false;

    USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    RootComponent = Root;

#if WITH_EDITORONLY_DATA
    SpriteComponent = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("Sprite"));
    if(SpriteComponent)
    {
        // The category has to exist on the class default object: the editor builds its sprite
        // category list by walking CDOs at engine init, so a category assigned later is not there
        // when the viewport's show-flag menu is built and the notes cannot be hidden by category.
        SpriteComponent->SpriteInfo.Category = TEXT("DEVNotes");
        SpriteComponent->SpriteInfo.DisplayName = NSLOCTEXT("SpriteCategory", "DEVNotes", "DEV Notes");
        SpriteComponent->bIsScreenSizeScaled = true;
        SpriteComponent->SetUsingAbsoluteScale(true);
        // In front of the world, as the path arrows are: from the top view a mark under a tree's crown or a roof is
        // still seen (owner, 2026-12-01).
        SpriteComponent->SetDepthPriorityGroup(SDPG_Foreground);
        SpriteComponent->SetupAttachment(RootComponent);
    }
#endif
}

void ATheNote::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);

#if WITH_EDITORONLY_DATA
    if(SpriteComponent)
    {
        const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>();
        UTexture2D* Sprite = Settings ? Settings->NoteSprite.LoadSynchronous() : nullptr;
        if(!Sprite)
        {
            // Narrowest answer first: this note's own colour, then its kind's, then its collection's, then the
            // project's. Run on every construction rather than once, because retyping either has to move the mark.
            const FTheNoteKind* Kind = UTheNotesSettings::FindKind(Record.Kind);
            const FColor Tint = Record.bOverrideIconTint ? Record.IconTint : Kind ? Kind->Tint : UTheNotesSettings::ResolvedIconTint(Record.Collection);
            const ETheNoteMark Mark = Record.IsPath() ? ETheNoteMark::Arrow : Kind ? Kind->Mark : ETheNoteMark::Disc;
            Sprite = FTheNotesModule::SpriteTinted(Tint, Mark);
        }
        if(Sprite)
        {
            SpriteComponent->SetSprite(Sprite);
        }
    }
#endif
}

#if WITH_EDITOR
void ATheNote::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
    Super::PostEditChangeProperty(Event);
    OnConstruction(GetActorTransform());
}
#endif

FTheNoteRecord ATheNote::ToRecord() const
{
    FTheNoteRecord Out = Record;
    Out.Location = GetActorLocation();
#if WITH_EDITOR
    // The outliner is where a note is filed into a folder, and renaming the folder there carries the note
    // along, so the folder is read back from the actor rather than kept in the record alone - unless the actor
    // stands at the root only because its folder is missing, which must not erase where it belongs.
    const FName Standing = GetFolderPath();
    if(!Standing.IsNone() || Record.Folder.IsNone() || IsFolderPresent(Record.Folder))
    {
        Out.Folder = Standing;
    }
#endif
    return Out;
}

void ATheNote::ApplyRecord(const FTheNoteRecord& InRecord)
{
    Record = InRecord;
    SetActorLocation(InRecord.Location);

#if WITH_EDITOR
    // The outliner is one of the two places the spec asks a note to be findable, and it shows
    // labels rather than titles. Keeping them equal is what makes searching the outliner work.
    const FString Label = InRecord.Title.IsEmpty() ? LOCTEXT("UntitledNote", "DEV Note").ToString() : InRecord.Title;
    if(GetActorLabel() != Label)
    {
        SetActorLabel(Label, false);
    }

    // Only into a folder that is already there: asked for a folder it does not have, the engine makes one, and in
    // a level that keeps its folders as objects that is a new package to save - a note must never leave one behind.
    // A note whose folder has gone keeps the path in its record and stands at the root until the folder is back.
    if(IsFolderPresent(InRecord.Folder) && GetFolderPath() != InRecord.Folder)
    {
        SetFolderPath(InRecord.Folder);
    }
#endif
}

#if WITH_EDITOR
bool ATheNote::IsFolderPresent(const FName Folder) const
{
    const ULevel* Level = GetLevel();
    return !Folder.IsNone() && Level && (!Level->IsUsingActorFolders() || Level->GetActorFolder(Folder) != nullptr);
}
#endif

#undef LOCTEXT_NAMESPACE
