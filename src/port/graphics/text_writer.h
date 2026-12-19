/* The text formatter's writers, by the type it calls them (text_writer.c). */
#ifndef SDL_PORT_TEXT_WRITER_H
#define SDL_PORT_TEXT_WRITER_H

#ifdef __cplusplus
extern "C" {
#endif

/* FormatTextTokens's writers take an int; DrawTextCharacter and
   AppendTextCharacter take a char, and a call through the cast is undefined. */
void SdlDrawTextCharacter(int character);
void SdlAppendTextCharacter(int character);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_TEXT_WRITER_H */
