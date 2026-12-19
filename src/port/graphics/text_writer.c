/* The text formatter's writers, by the type it calls them. */
#include "wc1.h"
#include "text_writer.h"

void __stdcall SdlDrawTextCharacter(int character)
{
    DrawTextCharacter((char)character);
}

void __stdcall SdlAppendTextCharacter(int character)
{
    AppendTextCharacter((char)character);
}
