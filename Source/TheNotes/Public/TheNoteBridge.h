// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "TheNoteRecord.h"

/**
 * The bridge from a scenario's prose to the level: the beats a document names and the notes that stand for them, held to
 * one another both ways. A beat is a line of the document starting (after a list mark and bold) with its code in
 * brackets - `**[G3]** The ambush at the gate`; a note stands for it with Source `<doc>#G3`, the document's path from
 * the project's root. The workshop's `notes.cmd lint` says the same over the files.
 */
struct THENOTES_API FTheNoteBridge
{
    struct FBeat
    {
        FString Code;
        int32 Line = 0;
        FString Text;
    };

    /** The beats a document's text names, in its order. */
    static TArray<FBeat> BeatsOf(const FString& DocText);

    /**
     * Every break of the bridge between the document and the level's notes: a beat with no note or with several, a beat
     * named twice, a note standing for a beat the document does not have, and a note of the level standing for none (a
     * path aside). Notes naming another document are that document's. Empty: the two say the same.
     */
    static TArray<FString> Check(const FString& Doc, const FString& DocText, const TArray<FTheNoteRecord>& Notes, int32& OutBeats);
};
