#pragma once
#include <Arduino.h>
#include <FS.h>
#include <SD.h>
struct GameFile{File file;};
GameFile* gameOpenFile(const char* name);
void gameCloseFile(GameFile* file);
bool gameReadAt(GameFile* file,uint32_t offset,void* dst,size_t length);
