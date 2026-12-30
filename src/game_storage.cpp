#include "game_storage.h"
#include <string.h>
namespace{GameFile city,actors,radar;
GameFile* slot(const char*n){if(!strcmp(n,"city.bin"))return &city;if(!strcmp(n,"actors.bin"))return &actors;if(!strcmp(n,"radar.bin"))return &radar;return nullptr;}}
GameFile* gameOpenFile(const char*n){GameFile*f=slot(n);if(!f)return nullptr;if(f->file)f->file.close();char p[48];snprintf(p,sizeof p,"/Games/SA/%s",n);f->file=SD.open(p,FILE_READ);if(!f->file)Serial.printf("Missing %s\n",p);else Serial.printf("%s %lu bytes\n",p,(unsigned long)f->file.size());return f;}
void gameCloseFile(GameFile*f){if(f&&f->file)f->file.close();}
bool gameReadAt(GameFile*f,uint32_t o,void*d,size_t n){return f&&f->file&&d&&f->file.seek(o)&&f->file.read((uint8_t*)d,n)==n;}
