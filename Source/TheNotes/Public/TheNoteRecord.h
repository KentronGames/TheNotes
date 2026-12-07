// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TheNoteRecord.generated.h"

/**
 * A note pointing at something else in the level: an actor, or another note.
 *
 * Written into the note's text as [[Label]], so a sentence can say "this switch lights that lamp" and a
 * reader - a person, or an agent reading the file - knows exactly which two things are meant.
 */
USTRUCT(BlueprintType)
struct THENOTES_API FTheNoteLink
{
    GENERATED_BODY()

    /** How the link reads inside the text, between double square brackets. Empty takes the target's label. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FString Label;

    /**
     * The actor this link points at. Pick it with the eyedropper. A note picked here becomes a link to that
     * note at the next save, because note actors are rebuilt every time a level opens and their paths with them.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    TSoftObjectPtr<AActor> Actor;

    /** The note this link points at, when it points at a note rather than at an actor. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FGuid Note;

    /** The target actor's editor identity, kept so a reader can find it again after a rename of its path. */
    UPROPERTY()
    FGuid ActorGuid;

    /** Where the target stood at the last save, for a reader of the file who has no editor open. */
    UPROPERTY()
    FVector TargetLocation = FVector::ZeroVector;

    bool PointsAtNote() const { return Note.IsValid(); }

    bool operator==(const FTheNoteLink& Other) const
    {
        return Label == Other.Label && Actor.ToSoftObjectPath() == Other.Actor.ToSoftObjectPath() && Note == Other.Note && ActorGuid == Other.ActorGuid && TargetLocation.Equals(Other.TargetLocation, 0.5);
    }
};

/** One message under a note: a question, an answer, a remark. A note's thread is how two people talk about it in place. */
USTRUCT(BlueprintType)
struct THENOTES_API FTheNoteReply
{
    GENERATED_BODY()

    /** Who wrote this message. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FString Author;

    /** The message. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note", meta = (MultiLine = true))
    FString Text;

    /** When it was written. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FDateTime At = FDateTime(0);

    bool operator==(const FTheNoteReply& Other) const { return Author == Other.Author && Text == Other.Text && At == Other.At; }
};

/** One corner of a path drawn on the ground. */
USTRUCT(BlueprintType)
struct THENOTES_API FTheNotePathPoint
{
    GENERATED_BODY()

    /** Where the corner is, in the world. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FVector Location = FVector::ZeroVector;

    /** What the walk does from this corner to the next one - "sneaks", "runs". Drawn over that stretch. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FString Label;

    bool operator==(const FTheNotePathPoint& Other) const { return Label == Other.Label && Location.Equals(Other.Location, 0.01); }
};

UENUM(BlueprintType)
enum class ETheNotePathStyle : uint8
{
    /** The way the walk is meant to go. */
    Solid,
    /** Another way it may go. */
    Dashed
};

/**
 * One developer note, in the shape it is stored in.
 *
 * While a level is open the actor is the truth and this struct is what the actor is written to;
 * between sessions the file is the truth and this struct is what it is read into. Nothing else
 * holds note state, so there is never a third copy to reconcile.
 */
USTRUCT(BlueprintType)
struct THENOTES_API FTheNoteRecord
{
    GENERATED_BODY()

    /** Identity that survives moving, retitling and rewriting. Assigned once, never reused. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FGuid Id;

    /** The one line shown under the icon in the scene and in the DEV Notes list. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FString Title;

    /** The note itself. Hidden until the cursor is over the note in the editor. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note", meta = (MultiLine = true))
    FString Body;

    /**
     * Who wrote it. Decides which file the note is stored in, and an edit never changes it: a note
     * corrected by somebody else is still the author's note, in the author's file.
     */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FString Author;

    /** Free-form grouping within one author's notes. Empty is normal and means no group. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FString Collection;

    /** Long package name of the level the note stands in, such as /Game/Maps/L_Main. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FString Level;

    /**
     * Long package name of the asset the note is about, such as /Game/Characters/SK_Hero.
     *
     * Filled for a comment left on an asset in the content browser, empty for a note standing in a
     * level — the two are the same record because they are the same thought about a different subject,
     * and exactly one of the two fields is ever set. An asset comment has no actor and no coordinate:
     * its file is its only truth, at every moment rather than only between sessions.
     */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FString Asset;

    /** Where the note stands. Written from the actor's transform, never edited by hand. */
    UPROPERTY()
    FVector Location = FVector::ZeroVector;

    /**
     * Marks a note as intended for players rather than for the team.
     *
     * Reserved, and hidden from the details panel for exactly that reason: the store keeps the flag and
     * nothing reads it at runtime, so a tick box here would be a promise the plugin does not keep.
     */
    UPROPERTY()
    bool bShowInGame = false;

    /** Whether this one note is marked in a colour of its own, whatever its collection says. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note", meta = (InlineEditConditionToggle))
    bool bOverrideIconTint = false;

    /**
     * The colour this note's mark is drawn in.
     *
     * The narrowest of three answers: a note that overrides wins, otherwise the colour its collection is
     * given in the project settings, otherwise the project's general tint. Turning the toggle off is what
     * hands the note back to its collection — clearing the colour would only make it black.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note", meta = (EditCondition = "bOverrideIconTint"))
    FColor IconTint = FColor(253, 151, 31);

    /**
     * What kind of note this is, by a name the project gives in Kinds (Project Settings, #Notes): its mark,
     * its colour, and whether it is the team's rather than its author's. None is an ordinary developer note.
     */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FName Kind;

    /**
     * The outliner folder the note stands in. Move the note in the outliner to change it; renaming the folder
     * there carries the note along.
     */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FName Folder;

    /** Where the note's subject stands - a word the project agrees on, such as idea, agreed, built. Empty is normal. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FString Status;

    /**
     * When it happens or holds - the condition a designer writes for it: «after P3», «if the shadow saw him», «on
     * entering the zone». For a path, when the player takes it. Empty: always, in its order.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FString When;

    /**
     * A short code the note keeps for good - P3 - so a text that names it does not go stale when the order changes. A
     * kind with a Code Prefix gives one by itself; a person may write another, which the note keeps unless an older note
     * already has it.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FString Code;

    /**
     * The beat of the scenario this note stands for: the document and the beat's code in it, `Docs/Levels/Depot.md#G3`.
     * A beat is a line of that document starting with its code in brackets, `**[G3]** The ambush at the gate`; the notes
     * lint holds every beat to one note and every such note to a beat. Empty: a note of no document.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    FString Source;

    /** Its place in an order set by hand, 1 first; 0 leaves it to the automatic order. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note", meta = (ClampMin = "0"))
    int32 Order = 0;

    /** The size of the place it covers, in centimetres: a zone around the note rather than a point. 0 is a point. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note", meta = (ClampMin = "0", Units = "cm"))
    float Radius = 0.0f;

    /** How tense the moment is meant to feel, 0 calm to 3 peak: the encounter's rhythm read along its points. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note", meta = (ClampMin = "0", ClampMax = "3"))
    int32 Tension = 0;

    /** Whether the note's facing means something - where the camera or the player is meant to look - and is drawn. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    bool bFacing = false;

    /** Which way it faces, as a yaw in degrees, when bFacing is set. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note", meta = (EditCondition = "bFacing", Units = "deg"))
    float FacingYaw = 0.0f;

    /** The things the text points at with [[Label]]. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    TArray<FTheNoteLink> Links;

    /** Questions and answers about this note, oldest first. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    TArray<FTheNoteReply> Thread;

    /**
     * The corners of the route a path note draws, from its start. Empty for every other note. A corner stays exactly
     * where it is put, height included: the arrow is drawn straight through the corners and knows nothing of floors.
     * Corners are moved by their handles, added (Alt-drag) and removed on the path in the viewport; here their labels
     * are written.
     */
    UPROPERTY(EditAnywhere, EditFixedSize, BlueprintReadOnly, Category = "Note")
    TArray<FTheNotePathPoint> Path;

    /** Whether the path is the way the walk is meant to go or another way it may go. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note")
    ETheNotePathStyle PathStyle = ETheNotePathStyle::Solid;

    /** What the path's arrow is drawn in - a colour and how alive it is, from #Notes -> Path Looks. Empty: the first. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Note", meta = (GetOptions = "TheNotes.TheNotesSettings.GetPathLookNames"))
    FString PathLook;

    /** When the note was first written. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FDateTime CreatedAt = FDateTime(0);

    /** When it was last changed, in content or in position. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Note")
    FDateTime UpdatedAt = FDateTime(0);

    bool IsValidRecord() const { return Id.IsValid(); }

    /**
     * Equal in everything a human wrote, ignoring when it was written.
     *
     * This is what decides whether UpdatedAt moves. Stamping every note on every save would make
     * one dragged marker produce a diff on every note in the file, which is how a store stops
     * being reviewable in a week.
     *
     * The overridden colour counts only while the override is on. A note that does not use a colour of
     * its own must not restamp itself because the picker sitting behind its disabled toggle differs.
     */
    bool EqualsIgnoringStamps(const FTheNoteRecord& Other) const
    {
        return Id == Other.Id && Title == Other.Title && Body == Other.Body && Author == Other.Author && Collection == Other.Collection && Level == Other.Level && Asset == Other.Asset && bShowInGame == Other.bShowInGame &&
               bOverrideIconTint == Other.bOverrideIconTint && (!bOverrideIconTint || IconTint == Other.IconTint) && Location.Equals(Other.Location, 0.01) && Kind == Other.Kind && Folder == Other.Folder &&
               Status == Other.Status && Links == Other.Links && Thread == Other.Thread && Path == Other.Path && PathStyle == Other.PathStyle && PathLook == Other.PathLook && When == Other.When && Code == Other.Code && Source == Other.Source && Order == Other.Order &&
               FMath::IsNearlyEqual(Radius, Other.Radius) && Tension == Other.Tension && bFacing == Other.bFacing && FMath::IsNearlyEqual(FacingYaw, Other.FacingYaw);
    }

    /** A path note draws a route on the ground instead of standing at one point. */
    bool IsPath() const { return Path.Num() > 0; }
};
