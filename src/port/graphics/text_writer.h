/* The text formatter's writers, by the type it calls them (text_writer.c). */
#ifndef SDL_PORT_TEXT_WRITER_H
#define SDL_PORT_TEXT_WRITER_H

#include "platform/win32.h"

#ifdef __cplusplus
extern "C" {
#endif

/* FormatTextTokens's writers take an int; DrawTextCharacter and
   AppendTextCharacter take a char, and a call through the cast is undefined. */
void __stdcall SdlDrawTextCharacter(int character);
void __stdcall SdlAppendTextCharacter(int character);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_TEXT_WRITER_H */
