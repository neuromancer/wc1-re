/* The text formatter's writers, by the type it calls them. */
#include "wc1.h"
#include "text_writer.h"

void SdlDrawTextCharacter(int character)
{
    DrawTextCharacter((char)character);
}

void SdlAppendTextCharacter(int character)
{
    AppendTextCharacter((char)character);
}
