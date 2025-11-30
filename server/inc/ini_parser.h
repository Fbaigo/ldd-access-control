#ifndef __INI_PARSER_H__
#define __INI_PARSER_H__

#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#define INI_TOKEN (const char*)"="
int parse_ini_file(const char* ini_filename, void(*ini_token_cb)(const char*, void*), void* obj);

#endif
