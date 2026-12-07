// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotesLevelTools.h"

#include "Editor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "TheNote.h"
#include "TheNoteBridge.h"
#include "TheNoteStore.h"
#include "TheNotesEditorSubsystem.h"
#include "TheNotesModule.h"
#include "TheNotesSettings.h"

#pragma region Local

namespace TheNotesLevelToolsLocal
{
UTheNotesEditorSubsystem* Notes()
{
    return GEditor ? GEditor->GetEditorSubsystem<UTheNotesEditorSubsystem>() : nullptr;
}

bool ParseLocation(const FString& Text, FVector& Out)
{
    TArray<FString> Parts;
    Text.Replace(TEXT(" "), TEXT("")).ParseIntoArray(Parts, TEXT(","));
    if(Parts.Num() != 3 || !Parts[0].IsNumeric() || !Parts[1].IsNumeric() || !Parts[2].IsNumeric())
    {
        return false;
    }
    Out = FVector(FCString::Atod(*Parts[0]), FCString::Atod(*Parts[1]), FCString::Atod(*Parts[2]));
    return true;
}

/** What a note is, in the one vocabulary: a point's type, else the role, else the kind's own name. */
FString WhatIs(const FTheNoteRecord& Record)
{
    const FTheNoteKind* Kind = UTheNotesSettings::FindKind(Record.Kind);
    if(!Kind)
    {
        return Record.Kind.IsNone() ? TEXT("note") : Record.Kind.ToString();
    }
    if(Kind->Role == ETheNoteRole::Point)
    {
        return Kind->Type.IsNone() ? TEXT("point") : Kind->Type.ToString();
    }
    return Kind->Role == ETheNoteRole::None ? Kind->Name.ToString() : StaticEnum<ETheNoteRole>()->GetNameStringByValue(static_cast<int64>(Kind->Role)).ToLower();
}

FString Line(const FTheNoteRecord& Record)
{
    FString Out = FString::Printf(TEXT("%s  %s  \"%s\"  at %.0f,%.0f,%.0f"), Record.Code.IsEmpty() ? TEXT("-") : *Record.Code, *WhatIs(Record), *Record.Title, Record.Location.X, Record.Location.Y, Record.Location.Z);
    if(Record.IsPath())
    {
        Out += FString::Printf(TEXT("  path of %d corners"), Record.Path.Num());
    }
    if(Record.Radius > 0.0f)
    {
        Out += FString::Printf(TEXT("  r%.0f"), Record.Radius);
    }
    if(!Record.When.IsEmpty())
    {
        Out += FString::Printf(TEXT("  when: %s"), *Record.When);
    }
    if(!Record.Source.IsEmpty())
    {
        Out += FString::Printf(TEXT("  source: %s"), *Record.Source);
    }
    return Out + FString::Printf(TEXT("  id %s"), *Record.Id.ToString(EGuidFormats::DigitsWithHyphens));
}

ATheNote* FindByCodeOrId(UTheNotesEditorSubsystem& Subsystem, const FString& Key)
{
    FGuid Id;
    const bool bIsId = FGuid::Parse(Key, Id);
    for(ATheNote* Note : Subsystem.GetLevelNotes())
    {
        if((bIsId && Note->Record.Id == Id) || (!Key.IsEmpty() && Note->Record.Code == Key))
        {
            return Note;
        }
    }
    return nullptr;
}

/** Changes a note the way the details panel does: undone with Ctrl+Z, its look rebuilt, its file written. */
void Change(ATheNote& Note, TFunctionRef<void(FTheNoteRecord&)> Edit)
{
    Note.Modify();
    FTheNoteRecord Record = Note.ToRecord();
    Edit(Record);
    Note.ApplyRecord(Record);
    Note.PostEditChange();
}
}

#pragma endregion

#pragma region Tools

FString UTheNotesLevelTools::ListLevelNotes(const FString& Level, const FString& Kind)
{
    using namespace TheNotesLevelToolsLocal;
    UTheNotesEditorSubsystem* Subsystem = Notes();
    if(!Subsystem)
    {
        return TEXT("ERROR: The Notes' editor subsystem is not running");
    }
    const FTheNoteKind* Only = Kind.IsEmpty() ? nullptr : UTheNotesSettings::ResolveKind(Kind);
    if(!Kind.IsEmpty() && !Only)
    {
        return FString::Printf(TEXT("ERROR: the project has no kind of note for '%s' (Project Settings, #Notes -> Kinds)"), *Kind);
    }

    TArray<FTheNoteRecord> Records;
    const FString Which = Level.IsEmpty() ? Subsystem->GetTrackedLevel() : Level;
    if(Level.IsEmpty() || Level == Subsystem->GetTrackedLevel())
    {
        for(const ATheNote* Note : Subsystem->GetLevelNotes())
        {
            Records.Add(Note->ToRecord());
        }
    }
    else
    {
        Records = FTheNoteStore::LoadLevel(Level);
    }
    if(Which.IsEmpty())
    {
        return TEXT("ERROR: no level is open; name one with Level");
    }
    Records.RemoveAll([Only](const FTheNoteRecord& Each) { return Only && Each.Kind != Only->Name; });
    Records.Sort([](const FTheNoteRecord& A, const FTheNoteRecord& B)
    {
        if(A.Folder != B.Folder)
        {
            return A.Folder.LexicalLess(B.Folder);
        }
        const int32 OrderA = A.Order > 0 ? A.Order : MAX_int32;
        const int32 OrderB = B.Order > 0 ? B.Order : MAX_int32;
        return OrderA != OrderB ? OrderA < OrderB : A.CreatedAt < B.CreatedAt;
    });

    FString Out = FString::Printf(TEXT("%s: %d note(s)%s"), *Which, Records.Num(), Only ? *FString::Printf(TEXT(" of kind %s"), *Only->Name.ToString()) : TEXT(""));
    FName Folder = NAME_None;
    bool bFirst = true;
    for(const FTheNoteRecord& Record : Records)
    {
        if(bFirst || Record.Folder != Folder)
        {
            Folder = Record.Folder;
            Out += FString::Printf(TEXT("\n== %s"), Folder.IsNone() ? TEXT("(no folder)") : *Folder.ToString());
            bFirst = false;
        }
        Out += TEXT("\n") + Line(Record);
    }
    UE_LOG(LogTheNotes, Verbose, TEXT("ListLevelNotes %s kind=%s: %d"), *Which, *Kind, Records.Num());
    return Out;
}

FString UTheNotesLevelTools::PutNote(const FString& Title, const FString& Kind, const FString& Location, const FString& Code, const FString& Body, const FString& Source, const FString& When, const FString& Folder)
{
    using namespace TheNotesLevelToolsLocal;
    UTheNotesEditorSubsystem* Subsystem = Notes();
    if(!Subsystem)
    {
        return TEXT("ERROR: The Notes' editor subsystem is not running");
    }
    FVector At;
    if(!ParseLocation(Location, At))
    {
        return FString::Printf(TEXT("ERROR: Location '%s' is not 'x,y,z'"), *Location);
    }
    const FTheNoteKind* KindInfo = UTheNotesSettings::ResolveKind(Kind);
    if(!KindInfo)
    {
        TArray<FString> Known;
        for(const FTheNoteKind& Each : GetDefault<UTheNotesSettings>()->Kinds)
        {
            Known.Add(Each.Name.ToString());
        }
        return FString::Printf(TEXT("ERROR: the project has no kind of note for '%s'; it has: %s"), *Kind, Known.IsEmpty() ? TEXT("none (Project Settings, #Notes -> Kinds)") : *FString::Join(Known, TEXT(", ")));
    }

    ATheNote* Note = Code.IsEmpty() ? nullptr : FindByCodeOrId(*Subsystem, Code);
    const bool bNew = Note == nullptr;
    if(bNew)
    {
        const bool bPath = KindInfo->Role == ETheNoteRole::Path || KindInfo->Role == ETheNoteRole::EnemyPath;
        Note = bPath ? Subsystem->CreatePath({At, At + FVector(400.0, 0.0, 0.0)}, KindInfo->Name, FName(*Folder)) : Subsystem->CreateNoteOfKind(At, KindInfo->Name, FName(*Folder));
        if(!Note)
        {
            return TEXT("ERROR: the note could not be made - is a level open?");
        }
    }

    const FVector Delta = At - Note->Record.Location;
    Change(*Note,
        [&](FTheNoteRecord& Record)
        {
            Record.Title = Title;
            Record.Kind = KindInfo->Name;
            for(FTheNotePathPoint& Corner : Record.Path)
            {
                Corner.Location += Delta;
            }
            Record.Location = At;
            if(!Code.IsEmpty())
            {
                Record.Code = Code;
            }
            if(!Body.IsEmpty())
            {
                Record.Body = Body;
            }
            if(!Source.IsEmpty())
            {
                Record.Source = Source;
            }
            if(!When.IsEmpty())
            {
                Record.When = When;
            }
            if(!Folder.IsEmpty())
            {
                Record.Folder = FName(*Folder);
            }
        });
    Subsystem->Flush();
    UE_LOG(LogTheNotes, Verbose, TEXT("PutNote %s %s kind=%s at %s"), bNew ? TEXT("made") : TEXT("changed"), *Note->Record.Code, *KindInfo->Name.ToString(), *At.ToCompactString());
    return FString::Printf(TEXT("OK: %s %s"), bNew ? TEXT("made") : TEXT("changed"), *Line(Note->Record));
}

FString UTheNotesLevelTools::MoveNote(const FString& NoteKey, const FString& Location)
{
    using namespace TheNotesLevelToolsLocal;
    UTheNotesEditorSubsystem* Subsystem = Notes();
    if(!Subsystem)
    {
        return TEXT("ERROR: The Notes' editor subsystem is not running");
    }
    FVector At;
    if(!ParseLocation(Location, At))
    {
        return FString::Printf(TEXT("ERROR: Location '%s' is not 'x,y,z'"), *Location);
    }
    ATheNote* Note = FindByCodeOrId(*Subsystem, NoteKey);
    if(!Note)
    {
        return FString::Printf(TEXT("ERROR: the open level has no note '%s' (a code or an id; ListLevelNotes lists them)"), *NoteKey);
    }
    const FVector Delta = At - Note->Record.Location;
    Change(*Note,
        [&](FTheNoteRecord& Record)
        {
            for(FTheNotePathPoint& Corner : Record.Path)
            {
                Corner.Location += Delta;
            }
            Record.Location = At;
        });
    Subsystem->Flush();
    UE_LOG(LogTheNotes, Verbose, TEXT("MoveNote %s by %s"), *NoteKey, *Delta.ToCompactString());
    return FString::Printf(TEXT("OK: moved %s"), *Line(Note->Record));
}

FString UTheNotesLevelTools::VerifyNotesAgainstSpec(const FString& Doc)
{
    using namespace TheNotesLevelToolsLocal;
    UTheNotesEditorSubsystem* Subsystem = Notes();
    if(!Subsystem || Subsystem->GetTrackedLevel().IsEmpty())
    {
        return TEXT("FAIL - no level is open");
    }
    FString Text;
    if(!FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectDir(), Doc)))
    {
        return FString::Printf(TEXT("FAIL - no document %s under the project's root"), *Doc);
    }
    // The scenario's notes: those of a kind with a role; a developer's passing note is no part of it.
    TArray<FTheNoteRecord> Records;
    for(const ATheNote* Note : Subsystem->GetLevelNotes())
    {
        if(UTheNotesSettings::RoleOf(Note->Record.Kind) != ETheNoteRole::None)
        {
            Records.Add(Note->ToRecord());
        }
    }
    int32 Beats = 0;
    const TArray<FString> Problems = FTheNoteBridge::Check(Doc, Text, Records, Beats);
    UE_LOG(LogTheNotes, Verbose, TEXT("VerifyNotesAgainstSpec %s: %d beats, %d notes, %d problems"), *Doc, Beats, Records.Num(), Problems.Num());
    if(Problems.Num() > 0)
    {
        return FString::Printf(TEXT("FAIL - %s and %s: %d beat(s), %d problem(s)\n%s"), *Doc, *Subsystem->GetTrackedLevel(), Beats, Problems.Num(), *FString::Join(Problems, TEXT("\n")));
    }
    return FString::Printf(TEXT("PASS - %s and %s: %d beat(s), each with one note, and no note without its beat"), *Doc, *Subsystem->GetTrackedLevel(), Beats);
}

#pragma endregion
