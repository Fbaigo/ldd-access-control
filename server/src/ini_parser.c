#include "ini_parser.h"

int parse_ini_file(const char* ini_filename, void(*ini_token_cb)(const char*, void*), void* obj){
    FILE *inifile;
    char buffer[64];
    char *tokenized;

    inifile = fopen(ini_filename, "r");

    if(inifile == NULL){
        printf("Could not open configuration file");
        return -1;
    }

    while (fgets(buffer, sizeof(buffer), inifile) != NULL) {
        (void) strtok(buffer, INI_TOKEN);
        tokenized = strtok(NULL, INI_TOKEN);

        if(tokenized != NULL){
            tokenized[strcspn(tokenized, "\n")] = '\0';
            ini_token_cb(tokenized, obj);
        }
    }

    if(fclose(inifile) != 0){
        printf("Could not close configuration file");
        return -1;
    }

    return 0;
}